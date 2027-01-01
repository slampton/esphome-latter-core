"""Component dependency, header order, single-pass C++/YAML HAL & RPC hygiene, codegen, and OTA security checks."""

from __future__ import annotations

import ast
import asyncio
import importlib.util
import re
import sys
import tempfile
import threading
import types
from pathlib import Path
from typing import Any, Final

from check_boards import verify_all_boards

from .common import (
    LOSSY_UI_RE,
    ROOT,
    SKIP_DIRS,
    iter_repo_files,
    parse_latter_core_dict,
    read_text_cached,
    strip_cpp_comments,
    strip_cpp_comments_cached,
    strip_yaml_comments_cached,
)

EXPECTED_OTA_HOOK_CALLS: Final[int] = 2
PROF_WINDOW_CHARS: Final[int] = 260
ALLOWED_PM_APPLY_CPP_OWNERS: Final[frozenset[str]] = frozenset(
    {"components/latter_core/pm_light_sleep.cpp"}
)
ALLOWED_HAL_POWER_APPLY_OWNERS: Final[frozenset[str]] = frozenset(
    {"components/latter_core/latter_runtime_power.cpp"}
)
_DEFINES_CACHE: dict[Path, bool] = {}
_DEFINES_CACHE_LOCK = threading.Lock()
_GENERATED_HEADER_ORDER_SKIP: Final[frozenset[str]] = frozenset(
    {"ui_mdi.cpp", "lunar_albedo_lut.cpp"}
)
_HAL_FORBIDDEN_RE: Final[re.Pattern[str]] = re.compile(
    r"\blatter_ui::|\bgui_page\b|\bcoin_state\b|\bdice_state\b|"
    r"\bid\(\s*(?:disp1|speaker_enable|latter_media_player|va|mww)\s*\)"
)


def _extract_init_deps_and_autoloads(tree: ast.Module) -> tuple[set[str], set[str]]:
    deps: set[str] = set()
    autoloads: set[str] = set()
    for node in tree.body:
        if isinstance(node, (ast.Assign, ast.AnnAssign)):
            targets = node.targets if isinstance(node, ast.Assign) else [node.target]
            names = {t.id for t in targets if isinstance(t, ast.Name)}
            if "DEPENDENCIES" in names and node.value is not None:
                deps.update(
                    s.value
                    for s in ast.walk(node.value)
                    if isinstance(s, ast.Constant) and isinstance(s.value, str)
                )
            if "AUTO_LOAD" in names and node.value is not None:
                autoloads.update(
                    s.value
                    for s in ast.walk(node.value)
                    if isinstance(s, ast.Constant) and isinstance(s.value, str)
                )
        elif isinstance(node, ast.FunctionDef) and node.name == "AUTO_LOAD":
            for sub in ast.walk(node):
                if isinstance(sub, ast.Return) and sub.value is not None:
                    autoloads.update(
                        lit.value
                        for lit in ast.walk(sub.value)
                        if isinstance(lit, ast.Constant) and isinstance(lit.value, str)
                    )
    return deps, autoloads


def verify_component_deps(failures: list[str]) -> None:
    """Validate ESPHome component manifests (`DEPENDENCIES` vs `AUTO_LOAD`)."""
    comp_root = ROOT / "components"
    if not comp_root.is_dir():
        failures.append("[COMPONENTS] components/ directory missing")
        return
    comp_dirs = sorted(p.name for p in comp_root.iterdir() if p.is_dir() and p.name not in SKIP_DIRS)
    failures.extend(
        f"[COMPONENTS] Required component '{req_comp}' missing (found {comp_dirs})"
        for req_comp in ("latter_beacon", "latter_core", "latter_ui")
        if req_comp not in comp_dirs
    )
    for init_py in sorted(comp_root.glob("*/__init__.py")):
        rel = init_py.relative_to(ROOT).as_posix()
        try:
            tree = ast.parse(read_text_cached(init_py), filename=rel)
        except SyntaxError as exc:
            failures.append(f"[COMPONENT DEPS] {rel} failed Python AST parse: {exc}")
            continue
        deps, autoloads = _extract_init_deps_and_autoloads(tree)
        if overlap := sorted(deps & autoloads):
            failures.append(
                f"[COMPONENT DEPS] {rel}: DEPENDENCIES {sorted(deps)} overlaps AUTO_LOAD {sorted(autoloads)} on {overlap}"
            )
        if init_py.parent.name == "latter_core" and "latter_ui" not in autoloads:
            failures.append(f"[COMPONENT DEPS] {rel}: AUTO_LOAD must wire latter_ui (found {sorted(autoloads)})")


def _header_provides_esphome_defines(hdr_path: Path, visiting: set[Path] | None = None) -> bool:
    resolved = hdr_path.resolve()
    with _DEFINES_CACHE_LOCK:
        cached = _DEFINES_CACHE.get(resolved)
    if cached is not None:
        return cached
    if visiting is None:
        visiting = set()
    if resolved in visiting or not resolved.is_file():
        return False
    visiting.add(resolved)
    result = False
    for line in strip_cpp_comments_cached(resolved).splitlines():
        if re.match(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b.*\bUSE_[A-Z0-9_]+\b", line):
            break
        m_inc = re.match(r'^\s*#\s*include\s*"([^"]+)"', line)
        if not m_inc:
            continue
        inc_target = m_inc.group(1)
        if inc_target == "esphome/core/defines.h" or any(
            cand.is_file() and _header_provides_esphome_defines(cand, visiting)
            for cand in (resolved.parent / inc_target, ROOT / "include" / inc_target)
        ):
            result = True
            break
    visiting.discard(resolved)
    with _DEFINES_CACHE_LOCK:
        _DEFINES_CACHE[resolved] = result
    return result


def _verify_cpp_headers_prof_and_pm(failures: list[str]) -> None:
    """Single-pass scan over `include/` and `components/` for header order, `[PROF:*]` gates, lossy UI, and PM owners."""
    cpp_pm_callers: list[str] = []
    hal_apply_callers: list[str] = []

    for folder in ("include", "components"):
        for path in iter_repo_files(ROOT / folder):
            ext = path.suffix.lower()
            if ext not in {".h", ".hpp", ".cpp"} or path.name in _GENERATED_HEADER_ORDER_SKIP:
                continue
            rel = path.relative_to(ROOT).as_posix()
            raw = read_text_cached(path)
            clean = strip_cpp_comments_cached(path)

            if ext in {".h", ".hpp"}:
                if re.search(r'#\s*include\s*[<"]esphome\.h[>"]|__has_include\s*\(\s*[<"]esphome\.h[>"]\s*\)', clean):
                    failures.append(f"[HEADER ORDER] {rel} must not reference esphome.h")
                if re.search(r"(?m)^\s*using\s+namespace\s+(?:latter_ui|latter_core|latter_actions)\s*;", clean):
                    failures.append(f"[CORE DOCS] {rel} must not declare global `using namespace latter_*;`")

            for idx, line in enumerate(clean.splitlines()):
                if re.match(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b.*\bUSE_[A-Z0-9_]+\b", line):
                    failures.append(f"[HEADER ORDER] {rel}:{idx + 1} checks USE_* before including esphome/core/defines.h")
                    break
                if (m_inc := re.match(r'^\s*#\s*include\s*"([^"]+)"', line)) and (
                    m_inc.group(1) == "esphome/core/defines.h"
                    or any(
                        cand.is_file() and _header_provides_esphome_defines(cand)
                        for cand in (path.parent / m_inc.group(1), ROOT / "include" / m_inc.group(1))
                    )
                ):
                    break

            if "[PROF:" in raw:
                for m_prof in re.finditer(r'ESP_LOGI\s*\([^;]*?"\[PROF:([A-Z0-9_]+)\]', clean):
                    window = clean[max(0, m_prof.start() - PROF_WINDOW_CHARS) : m_prof.start()]
                    if not any(tok in window for tok in ("prof_enabled", "profiler", "profile_logging_")):
                        failures.append(
                            f"[PROF GATE] {rel} logs [PROF:{m_prof.group(1)}] at INFO without profiler_enabled() gate"
                        )

            if LOSSY_UI_RE.search(raw) and LOSSY_UI_RE.search(clean):
                failures.append(f"[UI INVARIANT] {rel} uses forbidden it.image/draw_pixels_at or lossy mask")

            if folder == "components" and ext == ".cpp":
                if "pm_apply" in raw and re.search(r"(?<![A-Za-z0-9_])pm_apply\s*\(", clean):
                    cpp_pm_callers.append(rel)
                if "hal_power_sleep" in raw and re.search(r"\bhal_power_sleep\s*\(\s*\)\s*\.\s*apply\s*\(", clean):
                    hal_apply_callers.append(rel)

    if set(cpp_pm_callers) != ALLOWED_PM_APPLY_CPP_OWNERS:
        failures.append(
            f"[AWAKE LOCK OWNER] pm_apply() must live strictly in {sorted(ALLOWED_PM_APPLY_CPP_OWNERS)} "
            f"(found: {cpp_pm_callers})"
        )
    if set(hal_apply_callers) != ALLOWED_HAL_POWER_APPLY_OWNERS:
        failures.append(
            f"[AWAKE LOCK OWNER] hal_power_sleep().apply() must have one owner {sorted(ALLOWED_HAL_POWER_APPLY_OWNERS)} "
            f"(found: {hal_apply_callers})"
        )


def _verify_yaml_ota_rpc_and_hal(failures: list[str]) -> None:
    """Single-pass scan over YAML files for legacy OTA password, RPC isolation, HAL purity, and awake-lock ownership."""
    yaml_pm_callers: list[str] = []
    for ypath in iter_repo_files(ROOT):
        if ypath.suffix.lower() not in {".yaml", ".yml"}:
            continue
        rel = ypath.relative_to(ROOT).as_posix()
        raw = read_text_cached(ypath)

        in_ota, ota_indent = False, -1
        for line_no, raw_line in enumerate(raw.splitlines(), 1):
            stripped = raw_line.split("#", 1)[0].rstrip()
            if not stripped.strip():
                continue
            indent = len(stripped) - len(stripped.lstrip(" "))
            if m_ota := re.match(r"^(\s*)ota\s*:\s*$", stripped):
                in_ota, ota_indent = True, len(m_ota.group(1))
            elif in_ota:
                if indent <= ota_indent:
                    in_ota = False
                elif re.match(r"^\s*(?:-\s*)?password\s*:", stripped):
                    failures.append(f"[OTA SECURITY] {rel}:{line_no} sets legacy password: under ota:")

        top_dir = rel.split("/", 1)[0]
        if top_dir not in {"modules", "boards", "devices", "examples"}:
            continue
        yclean = strip_yaml_comments_cached(ypath)
        if "homeassistant.action" in raw and re.search(r"(?m)^\s*-?\s*homeassistant\.action\s*:", yclean):
            failures.append(f"[ZERO PRIVILEGE RPC] {rel} uses forbidden homeassistant.action")
        if rel == "modules/gui.yaml" and LOSSY_UI_RE.search(yclean):
            failures.append(f"[UI INVARIANT] {rel} uses forbidden it.image/draw_pixels_at or lossy mask")
        if rel.startswith("modules/hal/") and (m_bad := _HAL_FORBIDDEN_RE.search(strip_cpp_comments(yclean))):
            failures.append(f"[HAL ISOLATION] {rel} must not reference GUI/audio symbol '{m_bad.group(0)}'")
        if top_dir in {"modules", "boards"} and "pm_apply" in raw and re.search(
            r"\bpm_apply\s*\(", strip_cpp_comments(yclean)
        ):
            yaml_pm_callers.append(rel)

    if yaml_pm_callers:
        failures.append(f"[AWAKE LOCK OWNER] YAML modules must never call pm_apply() directly (found: {yaml_pm_callers})")

    sys_uncommented = "\n".join(
        strip_yaml_comments_cached(p) for p in sorted((ROOT / "modules").glob("system_*.yaml"))
    )
    if not re.search(r"(?m)^\s*-\s*platform:\s*http_request\b", sys_uncommented) or not re.search(
        r"(?m)^\s*-\s*platform:\s*esphome\s*\n\s*id:\s*ota_esphome\b", sys_uncommented
    ):
        failures.append(
            "[OTA SECURITY] modules/system_*.yaml must define both ota http_request and esphome (id: ota_esphome)"
        )
    ota_owners = "\n".join(
        read_text_cached(p)
        for p in (
            ROOT / "components" / "latter_core" / "latter_runtime.h",
            *sorted((ROOT / "components" / "latter_core").glob("latter_runtime*.cpp")),
            ROOT / "components" / "latter_core" / "esphome_bridge.cpp",
        )
        if p.is_file()
    )
    if (
        len(re.findall(r"\bon_ota_begin\s*\(\s*\)", sys_uncommented)) != EXPECTED_OTA_HOOK_CALLS
        or len(re.findall(r"\bon_ota_progress\s*\(\s*x\s*\)", sys_uncommented)) != EXPECTED_OTA_HOOK_CALLS
        or "handle_ota_begin" not in ota_owners
        or "handle_ota_progress" not in ota_owners
    ):
        failures.append(
            "[OTA SECURITY] modules/system_*.yaml must wire on_ota_begin()/on_ota_progress(x) "
            "on both OTA platforms delegating to handle_ota_begin/handle_ota_progress"
        )
    val_txt = read_text_cached(ROOT / ".github" / "workflows" / "validate.yml")
    if not re.search(r"(?m)^\s*ota:\s*\n\s*-\s*id:\s*!extend\s+ota_esphome\s*\n\s*encryption:\s*$", val_txt):
        failures.append(
            "[OTA SECURITY] .github/workflows/validate.yml wrapper must extend ota_esphome with Noise encryption:"
        )
    sys_core = strip_yaml_comments_cached(ROOT / "modules" / "system_core.yaml")
    for pat, msg in (
        (r"(?m)^\s*batch_delay:\s*0ms\b", "set batch_delay: 0ms under api:"),
        (r"(?m)^\s*encryption:\s*$", "declare encryption: under api:"),
        (
            r"(?m)^\s*outgoing_connection:\s*\n\s*delay:\s*\$\{api_outgoing_delay\}",
            "declare outgoing_connection: delay: ${api_outgoing_delay}",
        ),
        (r"id:\s*latter_ping_action\b", "set id: latter_ping_action on latter_ping"),
    ):
        if not re.search(pat, sys_core):
            failures.append(f"[API STANDARDS] modules/system_core.yaml must {msg}")


_UNSET = object()


def _build_mock_esphome_modules(src_root: Path) -> tuple[dict[str, types.ModuleType], dict[str, Any]]:
    """Build lightweight in-process mock `esphome.*` modules for `latter_core` schema + `to_code`."""
    mods: dict[str, types.ModuleType] = {}
    state: dict[str, Any] = {
        "defines": {},
        "http_client_calls": 0,
        "socket_calls": [],
        "included_idf": set(),
        "excluded_idf": set(),
        "idf_components": [],
    }

    def _reg(name: str, **attrs: Any) -> types.ModuleType:
        mod = types.ModuleType(name)
        mod.__dict__.update(attrs)
        mods[name] = mod
        return mod

    class _Invalid(Exception):
        def __init__(self, message: str, path: Any = None) -> None:
            super().__init__(message)
            self.path = path

    class _Key:
        def __init__(self, key: str, default: Any = _UNSET, required: bool = False) -> None:
            self.key, self.default, self.required = key, default, required

    class _Schema:
        def __init__(self, schema: dict[Any, Any]) -> None:
            self._schema = dict(schema)

        def extend(self, other: Any) -> _Schema:
            return _Schema({**self._schema, **(other._schema if isinstance(other, _Schema) else dict(other))})

        def __call__(self, value: Any) -> dict[str, Any]:
            if not isinstance(value, dict):
                raise _Invalid(f"expected dict, got {type(value).__name__}")
            out: dict[str, Any] = {}
            by_name = {k.key if isinstance(k, _Key) else str(k): (k, v) for k, v in self._schema.items()}
            for raw_k in value:
                if raw_k not in by_name:
                    raise _Invalid(f"unknown key: {raw_k}")
            for name, (k_spec, validator) in by_name.items():
                if name in value:
                    out[name] = validator(value[name])
                elif isinstance(k_spec, _Key) and k_spec.required:
                    raise _Invalid(f"missing required key: {name}")
                elif isinstance(k_spec, _Key) and k_spec.default is not _UNSET:
                    dval = (
                        k_spec.default()
                        if callable(k_spec.default)
                        else (dict(k_spec.default) if isinstance(k_spec.default, dict) else k_spec.default)
                    )
                    out[name] = validator(dval)
            return out

    def _num_range(is_float: bool, lo: float | None = None, hi: float | None = None) -> Any:
        def _v(val: Any) -> int | float:
            if isinstance(val, bool) or not isinstance(val, (int, float) if is_float else int):
                raise _Invalid(f"invalid numeric value {val!r}")
            res = float(val) if is_float else val
            if (lo is not None and res < lo) or (hi is not None and res > hi):
                raise _Invalid(f"{res} out of range [{lo}, {hi}]")
            return res

        return _v

    def _one_of(*choices: Any, **kw: bool) -> Any:
        def _v(val: Any) -> Any:
            v = int(val) if kw.get("int") else (val.lower() if (kw.get("lower") and isinstance(val, str)) else val)
            if v not in choices:
                raise _Invalid(f"expected one of {choices}, got {v!r}")
            return v

        return _v

    def _all(*validators: Any) -> Any:
        def _v(val: Any) -> Any:
            for fn in validators:
                val = fn(val)
            return val

        return _v

    def _ensure_list(*validators: Any) -> Any:
        elem_fn = _all(*validators)
        return lambda val: [] if val is None else [elem_fn(x) for x in (val if isinstance(val, list) else [val])]

    def _length(**kw: int | None) -> Any:
        lo, hi = kw.get("min"), kw.get("max")

        def _v(val: Any) -> Any:
            if (lo is not None and len(val) < lo) or (hi is not None and len(val) > hi):
                raise _Invalid(f"length {len(val)} out of range [{lo}, {hi}]")
            return val

        return _v

    class _MockVar:
        def __getattr__(self, _attr: str) -> Any:
            return lambda *_a, **_kw: None

    class _Ns:
        def namespace(self, _name: str) -> _Ns:
            return self

        def class_(self, name: str, *_bases: Any) -> str:
            return name

    async def _noop_async(*_a: Any) -> Any:
        return _MockVar()

    cv_mod = _reg(
        "esphome.config_validation",
        Invalid=_Invalid,
        Schema=_Schema,
        Required=lambda k: _Key(k, required=True),
        Optional=lambda k, default=_UNSET: _Key(k, default=default),
        GenerateID=lambda: _Key("id", default="latter_core_runtime"),
        declare_id=lambda _cls: str,
        string_strict=lambda v: v if isinstance(v, str) else (_ for _ in ()).throw(_Invalid("expected str")),
        boolean=lambda v: v if isinstance(v, bool) else (_ for _ in ()).throw(_Invalid("expected bool")),
        int_range=lambda min=None, max=None: _num_range(False, min, max),
        float_range=lambda min=None, max=None: _num_range(True, min, max),
        one_of=_one_of,
        All=_all,
        ensure_list=_ensure_list,
        Length=_length,
        COMPONENT_SCHEMA=_Schema({}),
        only_on_esp32=lambda v: v,
        only_with_framework=lambda _fw: lambda v: v,
    )
    cg_mod = _reg(
        "esphome.codegen",
        global_ns=_Ns(),
        Component=object,
        RawStatement=lambda s: s,
        RawExpression=lambda s: s,
        add=lambda _stmt: None,
        add_define=lambda name, value=True: state["defines"].__setitem__(name, value),
        add_global=lambda _stmt: None,
        add_build_flag=lambda _flag: None,
        new_Pvariable=lambda _id: _MockVar(),
        register_component=_noop_async,
        get_variable=_noop_async,
    )
    const_mod = _reg(
        "esphome.const",
        CONF_HEIGHT="height",
        CONF_ID="id",
        CONF_PIN="pin",
        CONF_WIDTH="width",
        Framework=types.SimpleNamespace(ESP_IDF="esp-idf"),
    )
    core_obj = types.SimpleNamespace(
        is_esp32=True,
        config={"wifi": {}, "sendspin": {}, "logger": {"level": "INFO"}},
        relative_src_path=lambda rel="": str(src_root / rel) if rel else str(src_root),
        add_job=lambda *_a, **_kw: None,
    )
    core_mod = _reg(
        "esphome.core",
        CORE=core_obj,
        CoroPriority=types.SimpleNamespace(WORKAROUNDS=-999, LATE=-100.0),
        coroutine_with_priority=lambda _prio: lambda fn: fn,
    )
    fv_mod = _reg("esphome.final_validate", full_config=types.SimpleNamespace(get=lambda _d=None: core_obj.config))
    esp32_mod = _reg(
        "esphome.components.esp32",
        add_idf_sdkconfig_option=lambda _k, _v: None,
        RawSdkconfigValue=lambda s: s,
        include_builtin_idf_component=lambda name: state["included_idf"].add(name),
        exclude_builtin_idf_component=lambda name: state["excluded_idf"].add(name),
        request_http_client=lambda: state.__setitem__("http_client_calls", state["http_client_calls"] + 1),
        request_tls=lambda: state["included_idf"].add("esp-tls"),
        require_certificate_bundle=lambda: state["included_idf"].add("crt_bundle"),
        add_idf_component=lambda *, name="", ref="", **_kw: state["idf_components"].append((name, ref)),
        add_src_cmake=lambda _s: None,
    )
    socket_mod = _reg(
        "esphome.components.socket",
        consume_sockets=lambda n, name: lambda cfg: (state["socket_calls"].append((n, name)), cfg)[1],
    )
    wifi_mod = _reg(
        "esphome.components.wifi",
        enable_runtime_power_save_control=lambda: None,
        request_wifi_power_save_listener=lambda: None,
        enable_runtime_roaming_suppression=lambda: None,
    )
    comps_pkg = _reg("esphome.components", esp32=esp32_mod, socket=socket_mod, wifi=wifi_mod)
    _reg(
        "esphome",
        codegen=cg_mod,
        config_validation=cv_mod,
        const=const_mod,
        core=core_mod,
        final_validate=fv_mod,
        components=comps_pkg,
    )
    return mods, state


def _eval_to_code(mod: types.ModuleType, state: dict[str, Any], cfg: dict[str, Any]) -> None:
    state["defines"].clear()
    state["http_client_calls"] = 0
    state["socket_calls"].clear()
    state["included_idf"].clear()
    state["excluded_idf"].clear()
    state["idf_components"].clear()
    asyncio.run(mod.to_code(mod.CONFIG_SCHEMA(cfg)))


def _run_to_code_edge_cases(
    mod: types.ModuleType,
    state: dict[str, Any],
    invalid_exc: type[Exception],
    base_cfg: dict[str, Any],
    failures: list[str],
) -> None:
    no_aec_audio = {k: v for k, v in base_cfg.get("audio", {}).items() if k != "aec"}
    for msg, cfg, ok_fn in (
        (
            "video_stream: False (aec: False) must skip request_http_client/video-socket/esp_driver_jpeg on P4",
            {
                **base_cfg,
                "chip": "esp32p4",
                "audio": {**base_cfg.get("audio", {}), "aec": False},
                "capabilities": {**base_cfg.get("capabilities", {}), "video_stream": False},
            },
            lambda: (
                state["http_client_calls"] == 0
                and state["socket_calls"] == [(1, "latter_intercom")]
                and state["defines"].get("LATTER_HAS_VIDEO_STREAM") == 0
                and state["defines"].get("LATTER_HAS_AEC") == 0
                and "esp_driver_jpeg" not in state["included_idf"]
                and {"esp_driver_ppa", "tcp_transport", "esp-tls", "crt_bundle"} <= state["included_idf"]
            ),
        ),
        (
            "esp32p4 must default audio.aec=True with espressif/esp-sr ^3.0.0 + spiffs",
            {**base_cfg, "chip": "esp32p4", "audio": no_aec_audio},
            lambda: (
                state["defines"].get("LATTER_HAS_AEC") == 1
                and ("espressif/esp-sr", "^3.0.0") in state["idf_components"]
                and "spiffs" in state["included_idf"]
            ),
        ),
        (
            "esp32s3 must default audio.aec=False without espressif/esp-sr",
            {**base_cfg, "chip": "esp32s3", "audio": no_aec_audio},
            lambda: state["defines"].get("LATTER_HAS_AEC") == 0 and not state["idf_components"],
        ),
        (
            "esp32s3 with audio.aec=True must set LATTER_HAS_AEC=1 without P4-only esp_driver_jpeg/ppa",
            {**base_cfg, "chip": "esp32s3", "audio": {**base_cfg.get("audio", {}), "aec": True}},
            lambda: (
                state["defines"].get("LATTER_HAS_AEC") == 1
                and not (state["included_idf"] & {"esp_driver_jpeg", "esp_driver_ppa"})
            ),
        ),
        (
            "capabilities.video_max_dim: 1280 failed to emit LATTER_VIDEO_MAX_VIEWPORT_DIM=1280",
            {**base_cfg, "capabilities": {**base_cfg.get("capabilities", {}), "video_max_dim": 1280}},
            lambda: state["defines"].get("LATTER_VIDEO_MAX_VIEWPORT_DIM") == 1280,
        ),
    ):
        _eval_to_code(mod, state, cfg)
        if not ok_fn():
            failures.append(f"[CODEGEN] {msg}")

    core_cfg = mod.CORE.config
    orig_sensors = core_cfg.get("sensor")
    try:
        core_cfg["sensor"] = [{"platform": "internal_temperature"}]
        _eval_to_code(mod, state, base_cfg)
        if "esp_driver_tsens" in state["excluded_idf"]:
            failures.append("[CODEGEN] internal_temperature sensor must prevent esp_driver_tsens exclusion")
    finally:
        if orig_sensors is None:
            core_cfg.pop("sensor", None)
        else:
            core_cfg["sensor"] = orig_sensors

    for label, bad_cfg in (
        ("non-multiple-of-16 video_max_dim", {**base_cfg, "capabilities": {**base_cfg.get("capabilities", {}), "video_max_dim": 770}}),
        ("P4 non-LP pwr_key_deep_sleep_wake", {**base_cfg, "chip": "esp32p4", "power": {"pwr_key_pin": 49, "pwr_key_deep_sleep_wake": True}}),
        ("S3 non-RTC pwr_key_deep_sleep_wake", {**base_cfg, "chip": "esp32s3", "power": {"pwr_key_pin": 22, "pwr_key_deep_sleep_wake": True}}),
        ("missing pwr_key_pin with deep_sleep_wake", {**base_cfg, "chip": "esp32s3", "power": {"pwr_key_deep_sleep_wake": True}}),
    ):
        try:
            mod.CONFIG_SCHEMA(bad_cfg)
        except invalid_exc:
            continue
        failures.append(f"[CODEGEN] CONFIG_SCHEMA failed to reject invalid case: {label}")


def _verify_latter_core_to_code(board_files: list[Path], failures: list[str]) -> None:
    """Execute components/latter_core/__init__.py CONFIG_SCHEMA + to_code() against every board YAML."""
    init_path = ROOT / "components" / "latter_core" / "__init__.py"
    with tempfile.TemporaryDirectory(prefix="latter_codegen_") as tmpdir:
        mock_mods, state = _build_mock_esphome_modules(Path(tmpdir))
        saved_mods = {name: sys.modules.get(name) for name in mock_mods}
        try:
            sys.modules.update(mock_mods)
            spec = importlib.util.spec_from_file_location("_latter_core_codegen_check", init_path)
            if spec is None or spec.loader is None:
                failures.append("[CODEGEN] Failed to load components/latter_core/__init__.py")
                return
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            invalid_exc = mock_mods["esphome.config_validation"].Invalid

            sample_cfg: dict[str, Any] | None = None
            for bf in board_files:
                raw_cfg = parse_latter_core_dict(read_text_cached(bf))
                sample_cfg = sample_cfg or raw_cfg
                try:
                    _eval_to_code(mod, state, raw_cfg)
                except (invalid_exc, KeyError, TypeError, ValueError, AttributeError, RuntimeError) as exc:
                    failures.append(f"[CODEGEN] {bf.name} failed CONFIG_SCHEMA/to_code: {type(exc).__name__}: {exc}")
                    continue
                if state["http_client_calls"] != 1:
                    failures.append(
                        f"[CODEGEN] {bf.name} to_code() expected 1 esp32.request_http_client() call "
                        f"(got {state['http_client_calls']})"
                    )
                if state["defines"].get("LATTER_HAS_VIDEO_STREAM") != 1:
                    failures.append(f"[CODEGEN] {bf.name} did not emit LATTER_HAS_VIDEO_STREAM=1")
                if raw_cfg.get("chip") == "esp32p4":
                    for req_comp in ("esp_driver_jpeg", "esp_driver_ppa"):
                        if req_comp not in state["included_idf"]:
                            failures.append(f"[CODEGEN] {bf.name} (P4) must include built-in IDF component {req_comp}")
                elif state["included_idf"] & {"esp_driver_jpeg", "esp_driver_ppa"}:
                    failures.append(f"[CODEGEN] {bf.name} (non-P4) must not include P4-only jpeg/ppa IDF components")
                if not {"esp_driver_isp", "esp_driver_tsens"} <= state["excluded_idf"]:
                    failures.append(f"[CODEGEN] {bf.name} must exclude unused IDF drivers (esp_driver_isp/tsens)")
                bcfg_hdr = Path(tmpdir) / "latter_board_config.h"
                if not bcfg_hdr.is_file() or "LATTER_FONT_HOME_WEATHER" not in bcfg_hdr.read_text(encoding="utf-8"):
                    failures.append(f"[CODEGEN] {bf.name} to_code() must emit latter_board_config.h with auto-font macros")
            if sample_cfg is not None:
                _run_to_code_edge_cases(mod, state, invalid_exc, sample_cfg, failures)
        finally:
            for name, prev in saved_mods.items():
                if prev is None:
                    sys.modules.pop(name, None)
                else:
                    sys.modules[name] = prev


def verify_board_hal_and_security(failures: list[str]) -> None:
    """Run board facts/strapping, component, header-order, DMA/audio/sleep HAL, RPC, and OTA security checks."""
    board_errors: list[str] = []
    verify_all_boards(board_errors, check_docs=True)
    failures.extend(f"[BOARD FACTS] {err}" for err in board_errors)

    panel_hdr = ROOT / "include" / "hal_panel_power.h"
    if not panel_hdr.is_file() or "ledc_channel_inited" not in read_text_cached(panel_hdr):
        failures.append("[OTA SAFETY] hal_panel_power.h must provide ledc_channel_inited guard")

    bridge_combined = (
        read_text_cached(ROOT / "include" / "esphome_bridge.h")
        + "\n"
        + read_text_cached(ROOT / "components" / "latter_core" / "esphome_bridge.cpp")
    )
    if "stop_poller()" not in bridge_combined or "ota_progress_min_step_ms(" not in bridge_combined:
        failures.append("[OTA SAFETY] esphome_bridge must call stop_poller() and throttle OTA redraws")
    if "continue_conversation_" in strip_cpp_comments(bridge_combined):
        failures.append("[VOICE LIFECYCLE] esphome_bridge must never mutate continue_conversation_")

    rt_cpp_txt = "\n".join(
        read_text_cached(p) for p in sorted((ROOT / "components" / "latter_core").glob("latter_runtime*.cpp"))
    )
    if "play_alarm_sound" not in rt_cpp_txt or "resume_music_after_va" not in rt_cpp_txt:
        failures.append(
            "[VOICE LIFECYCLE] components/latter_core/latter_runtime*.cpp missing play_alarm_sound or resume_music_after_va"
        )

    _verify_cpp_headers_prof_and_pm(failures)
    _verify_yaml_ota_rpc_and_hal(failures)
    verify_component_deps(failures)
    _verify_latter_core_to_code(sorted((ROOT / "boards").glob("*.yaml")), failures)
