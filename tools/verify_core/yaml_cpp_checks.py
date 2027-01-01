"""YAML C++ namespace symbol resolution, ID cross-checking, and host C++20 lambda syntax harnesses."""

from __future__ import annotations

import difflib
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Final

from .common import (
    ROOT,
    collect_yaml_include_chain,
    extract_substitutions,
    iter_repo_files,
    strip_cpp_strings_and_comments,
    strip_yaml_comments,
    strip_yaml_comments_keep_lines,
)

MAX_ACTION_INDENT: Final[int] = 6

TYPE_MAP: Final[dict[str, str]] = {
    "string": "std::string",
    "int": "int",
    "bool": "bool",
    "float": "float",
    "string[]": "std::vector<std::string>",
}


def collect_namespace_symbols(paths: list[Path] | None = None) -> tuple[dict[str, set[str]], set[str]]:
    """Extract per-namespace C++ identifiers and global identifiers across C++ roots or `paths`."""
    ns_syms: dict[str, set[str]] = {}
    all_syms: set[str] = set()
    ns_open_re = re.compile(r"\bnamespace\s+([A-Za-z_][A-Za-z0-9_:]*)\s*\{")
    ident_re = re.compile(r"\b([A-Za-z_][A-Za-z0-9_]*)\b")

    if paths is None:
        file_list = [
            p
            for base in (ROOT / "include", ROOT / "components", ROOT / "examples" / "bringup")
            for p in iter_repo_files(base)
            if p.suffix.lower() in {".h", ".hpp", ".cpp"}
        ]
    else:
        file_list = [p for p in paths if p.is_file()]

    for path in file_list:
        raw_cpp = path.read_text(encoding="utf-8")
        if path.name == "ui_mdi.cpp":
            marker = "// Runtime LZSS Bucket Decoder"
            idx = raw_cpp.find(marker)
            if idx != -1:
                raw_cpp = "namespace latter_ui {\n" + raw_cpp[idx:]
        clean = strip_cpp_strings_and_comments(raw_cpp)
        all_syms.update(ident_re.findall(clean))
        _scan_namespaces_in_file(clean, ns_open_re, ident_re, ns_syms)
    return ns_syms, all_syms


def _record_ns_tokens(
    seg: str,
    ident_re: re.Pattern[str],
    stack: list[tuple[str | None, int]],
    ns_syms: dict[str, set[str]],
) -> None:
    if not seg or not stack:
        return
    toks = ident_re.findall(seg)
    for active_ns, _d in stack:
        if active_ns:
            ns_syms.setdefault(active_ns, set()).update(toks)


def _scan_namespaces_in_file(
    clean: str,
    ns_open_re: re.Pattern[str],
    ident_re: re.Pattern[str],
    ns_syms: dict[str, set[str]],
) -> None:
    pos = 0
    n = len(clean)
    stack: list[tuple[str | None, int]] = []
    depth = 0
    m_ns = ns_open_re.search(clean, 0)
    while pos < n:
        if m_ns is not None and m_ns.end() - 1 < pos:
            m_ns = ns_open_re.search(clean, pos)
        open_idx = clean.find("{", pos)
        close_idx = clean.find("}", pos)
        if open_idx == -1 and close_idx == -1:
            _record_ns_tokens(clean[pos:], ident_re, stack, ns_syms)
            break
        if open_idx == -1:
            nxt = close_idx
        elif close_idx == -1:
            nxt = open_idx
        else:
            nxt = min(open_idx, close_idx)
        _record_ns_tokens(clean[pos:nxt], ident_re, stack, ns_syms)
        if m_ns is not None and m_ns.end() - 1 == nxt:
            depth += 1
            stack.extend((p, depth) for p in m_ns.group(1).split("::") if p)
            m_ns = ns_open_re.search(clean, nxt + 1)
        elif clean[nxt] == "{":
            depth += 1
        else:
            while stack and stack[-1][1] == depth:
                stack.pop()
            depth = max(0, depth - 1)
        pos = nxt + 1


def _check_balanced_lambda_blocks(rel: str, lines: list[str], failures: list[str]) -> None:
    pairs = {"(": ")", "{": "}", "[": "]"}
    closing = {")": "(", "}": "{", "]": "["}
    idx = 0
    while idx < len(lines):
        if not re.match(r"^(\s*)(?:-\s*)?(?:\w+\s*:\s*!lambda\s*|lambda\s*:\s*)\|-?\s*$", lines[idx]):
            idx += 1
            continue
        base_ind = len(lines[idx]) - len(lines[idx].lstrip(" "))
        start_ln = idx + 1
        body_lines: list[str] = []
        idx += 1
        while idx < len(lines):
            ln = lines[idx]
            if ln.strip() and not ln.lstrip().startswith("#") and (len(ln) - len(ln.lstrip(" "))) <= base_ind:
                break
            body_lines.append(ln)
            idx += 1
        clean_body = strip_cpp_strings_and_comments("\n".join(body_lines))
        bstack: list[str] = []
        unbalanced = False
        for ch in clean_body:
            if ch in pairs:
                bstack.append(ch)
            elif ch in closing:
                if not bstack or bstack[-1] != closing[ch]:
                    unbalanced = True
                    break
                bstack.pop()
        if unbalanced or bstack:
            failures.append(f"[YAML LAMBDA SYNTAX] {rel}:{start_ln} has unbalanced C++ delimiters (), {{}}, or []")


def verify_yaml_cpp_and_ids(failures: list[str]) -> None:
    """Statically verify C++ namespace symbols, hal_* calls, delimiter balance, and id()/script refs in YAML."""
    ns_syms, all_syms = collect_namespace_symbols()
    qual_re = re.compile(r"\b(latter(?:_[a-z0-9_]+)?)::([A-Za-z_][A-Za-z0-9_]*)")
    hal_re = re.compile(r"\b(hal_[A-Za-z0-9_]+)\s*\(")

    for folder in ("modules", "boards", "devices", "examples"):
        for yf in iter_repo_files(ROOT / folder):
            if yf.suffix.lower() not in {".yaml", ".yml"}:
                continue
            rel = yf.relative_to(ROOT).as_posix()
            raw_txt = yf.read_text(encoding="utf-8")
            masked = strip_cpp_strings_and_comments(strip_yaml_comments_keep_lines(raw_txt))
            for line_no, line in enumerate(masked.splitlines(), 1):
                for m_q in qual_re.finditer(line):
                    ns, sym = m_q.group(1), m_q.group(2)
                    known = ns_syms.get(ns, set())
                    if sym not in known:
                        hint_list = difflib.get_close_matches(sym, sorted(known), n=1, cutoff=0.6)
                        hint = f" (did you mean '{ns}::{hint_list[0]}'?)" if hint_list else ""
                        failures.append(f"[YAML CPP SYMBOL] {rel}:{line_no} undeclared '{ns}::{sym}'{hint}")
                failures.extend(
                    f"[YAML CPP SYMBOL] {rel}:{line_no} undeclared HAL helper '{m_h.group(1)}'"
                    for m_h in hal_re.finditer(line)
                    if m_h.group(1) not in all_syms
                )
            _check_balanced_lambda_blocks(rel, raw_txt.splitlines(), failures)

    _verify_dangling_yaml_ids(failures)
    _verify_package_substitutions(failures)


def _verify_package_substitutions(failures: list[str]) -> None:
    """Ensure later packages never clobber board HAL substitutions and every ${var} resolves."""
    targets = (
        sorted((ROOT / "devices").glob("*.yaml"))
        + sorted((ROOT / "examples").glob("*.yaml"))
        + sorted((ROOT / "examples" / "bringup").glob("*.yaml"))
    )
    sub_ref_re = re.compile(r"\$\{([A-Za-z_][A-Za-z0-9_]*)\}")
    boards_dir = (ROOT / "boards").resolve()
    reported_clobber: set[tuple[str, str]] = set()
    reported_missing: set[tuple[str, str, str]] = set()

    for target in targets:
        chain = collect_yaml_include_chain(target)
        merged_subs: dict[str, str] = {}
        board_subs: dict[str, str] = {}
        for yf in chain:
            file_subs = extract_substitutions([yf])
            if yf.parent.resolve() == boards_dir:
                board_subs.update(file_subs)
            elif board_subs and yf != target.resolve():
                overlap = sorted(set(board_subs) & set(file_subs))
                if overlap:
                    yrel = yf.relative_to(ROOT).as_posix()
                    key = (yrel, ",".join(overlap))
                    if key not in reported_clobber:
                        reported_clobber.add(key)
                        failures.append(
                            f"[SUB CLOBBER] {yrel} (loaded after boards/*.yaml in {target.name}) "
                            f"overwrites board substitution(s): {overlap}"
                        )
            merged_subs.update(file_subs)

        for yf in chain:
            yrel = yf.relative_to(ROOT).as_posix()
            yclean = strip_yaml_comments(yf.read_text(encoding="utf-8"))
            for var in sub_ref_re.findall(yclean):
                if var not in merged_subs:
                    mkey = (target.name, yrel, var)
                    if mkey not in reported_missing:
                        reported_missing.add(mkey)
                        failures.append(
                            f"[UNRESOLVED SUB] {yrel} (in {target.name}) references undefined substitution '${{{var}}}'"
                        )


def _verify_dangling_yaml_ids(failures: list[str]) -> None:
    targets = (
        sorted((ROOT / "devices").glob("*.yaml"))
        + sorted((ROOT / "examples").glob("*.yaml"))
        + sorted((ROOT / "examples" / "bringup").glob("*.yaml"))
    )
    reported_ids: set[tuple[str, str, str]] = set()
    for target in targets:
        chain = collect_yaml_include_chain(target)
        merged = "\n".join(strip_yaml_comments(p.read_text(encoding="utf-8")) for p in chain)
        defined_ids = set(
            re.findall(r"(?m)^\s*-?\s*id\s*:\s*(?:!extend\s+|!remove\s+)?([A-Za-z_][A-Za-z0-9_]*)\b", merged)
        )
        for p in chain:
            prel = p.relative_to(ROOT).as_posix()
            pclean = strip_cpp_strings_and_comments(strip_yaml_comments_keep_lines(p.read_text(encoding="utf-8")))
            for m_id in re.finditer(r"\bid\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)", pclean):
                ident = m_id.group(1)
                key = (target.name, prel, ident)
                if ident not in defined_ids and key not in reported_ids:
                    reported_ids.add(key)
                    failures.append(f"[DANGLING YAML ID] {prel} (in {target.name}) references undefined id({ident})")
            for m_sc in re.finditer(
                r"(?m)^\s*-?\s*script\.(?:execute|stop|wait)\s*:\s*([A-Za-z_][A-Za-z0-9_]*)\s*$", pclean
            ):
                s_id = m_sc.group(1)
                key = (target.name, prel, s_id)
                if s_id not in defined_ids and key not in reported_ids:
                    reported_ids.add(key)
                    failures.append(f"[DANGLING SCRIPT ID] {prel} (in {target.name}) calls undefined script '{s_id}'")


def _sanitize_full_lambda_cpp(code: str) -> str:
    str_ids = {
        "track_title",
        "track_artist",
        "track_album",
        "latter_ip_address",
        "batt_charge_state",
    }
    flt_ids = {
        "latter_wifi_signal",
        "accel_x",
        "accel_y",
        "accel_z",
        "imu_roll",
        "imu_pitch",
        "imu_temp",
        "motion_mag",
        "batt_level",
        "batt_voltage",
    }
    typed_singletons = {
        "ble_ctrl": "beacon_id_singleton()",
        "bus_internal": "i2c_bus_singleton()",
        "wifi_ctrl": "wifi_comp_singleton()",
        "va": "va_comp_singleton()",
        "mww": "mww_comp_singleton()",
    }
    ptr_ids = {
        "remote_album_art",
        "home_wallpaper_art",
        "screensaver_photo_art",
        "camera_snapshot_art",
        "album_art",
        "touch_screen",
        "screensaver_anim_tick",
        "ui_anim_tick",
        "ble_ctrl",
        "wifi_ctrl",
        "bus_internal",
        "va",
        "mww",
        "announcement_mixing_input",
        "sound_mixing_input",
        "media_mixing_input",
        "physical_speaker",
        "disp1",
    }
    code = re.sub(r"\$\{[A-Za-z0-9_]+\}", "0", code)
    code = re.sub(
        r"(?<!&)&(?!&)\s*id\(\s*(theme_primary)\s*\)",
        "(&any_color_singleton())",
        code,
    )
    code = re.sub(
        r"(?<!&)&(?!&)\s*id\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)",
        lambda m: f"(&{typed_singletons.get(m.group(1), 'any_id_singleton()')})",
        code,
    )

    def repl_dot(m: re.Match[str]) -> str:
        nm = m.group(1)
        if nm in typed_singletons:
            return f"{typed_singletons[nm]}."
        if nm in str_ids:
            return "any_str_id_singleton()."
        if nm in flt_ids:
            return "any_flt_id_singleton()."
        return "any_id_singleton()."

    code = re.sub(r"\bid\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)\s*\.", repl_dot, code)

    def repl_bare(m: re.Match[str]) -> str:
        nm = m.group(1)
        if nm == "theme_primary":
            return "any_color_singleton()"
        if nm in typed_singletons:
            return f"(&{typed_singletons[nm]})"
        if nm in ptr_ids:
            return "(&any_id_singleton())"
        return "any_id_singleton()"

    return re.sub(r"\bid\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)", repl_bare, code)


FULL_HOOK_RE: Final[re.Pattern[str]] = re.compile(
    r"^\s*(on_progress|on_begin|on_end|on_error|on_abort|"
    r"on_client_connected|on_client_synced|on_client_disconnected|"
    r"on_wake_word_detected|on_wake_word_rejected|on_listening|on_stt_vad_start|on_stt_vad_end|"
    r"on_stt_end|on_intent_progress|on_tts_start|on_tts_end|"
    r"on_timer_started|on_timer_updated|on_timer_cancelled|on_timer_finished|"
    r"on_value|on_state|on_play|on_pause|on_idle|on_announcement|on_press|on_release)\s*:\s*$"
)

HOOK_FIXED_PARAMS: Final[dict[str, list[tuple[str, str]]]] = {
    "on_progress": [("x", "float")],
    "on_wake_word_detected": [("wake_word", "std::string")],
    "on_stt_end": [("x", "std::string")],
    "on_intent_progress": [("x", "std::string")],
    "on_tts_start": [("x", "std::string")],
    "on_tts_end": [("x", "std::string")],
    "on_timer_started": [("timer", "VaTimerStub")],
    "on_timer_updated": [("timer", "VaTimerStub")],
    "on_timer_cancelled": [("timer", "VaTimerStub")],
    "on_timer_finished": [("timer", "VaTimerStub")],
}


@dataclass
class _FullYamlState:
    rel: str
    active_vars: list[tuple[str, str]] = field(default_factory=list)
    in_vars: bool = False
    vars_indent: int = -1
    section: str = ""
    hook: str = ""
    on_touch: str = ""
    in_write_action: bool = False

    def reset_item(self) -> None:
        self.active_vars = []
        self.in_vars = False
        self.hook = ""
        self.on_touch = ""
        self.in_write_action = False

    def step_line(self, stripped: str) -> bool:
        if not stripped.strip():
            return False
        ind = len(stripped) - len(stripped.lstrip(" "))
        m_sec = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s*:\s*$", stripped)
        if m_sec and ind == 0:
            self.section = m_sec.group(1)
            self.reset_item()
        elif re.match(r"^\s*-\s*(?:id|action|platform|interval)\s*:", stripped) and ind <= MAX_ACTION_INDENT:
            self.reset_item()
        if re.match(r"^\s*write_action\s*:\s*$", stripped):
            self.in_write_action = True
        m_hk = FULL_HOOK_RE.match(stripped)
        if m_hk:
            self.hook = m_hk.group(1)
            if self.hook in ("on_client_connected", "on_client_synced", "on_client_disconnected"):
                self.active_vars, self.in_vars = [], False
        m_ot = re.match(r"^\s*(on_touch|on_update|on_release)\s*:\s*$", stripped)
        if m_ot and self.rel.endswith("gui.yaml"):
            self.on_touch = m_ot.group(1)
        return self._step_vars(stripped, ind)

    def _step_vars(self, stripped: str, ind: int) -> bool:
        m_vh = re.match(r"^(\s*)(parameters|variables)\s*:\s*$", stripped)
        if m_vh:
            self.in_vars, self.vars_indent, self.active_vars = True, len(m_vh.group(1)), []
            return True
        if self.in_vars:
            if ind <= self.vars_indent:
                self.in_vars = False
            else:
                m_kv = re.match(r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*:\s*([A-Za-z0-9_\[\]]+)\s*$", stripped)
                if m_kv and m_kv.group(2) in TYPE_MAP:
                    ctype = (
                        "HostApiStringRef"
                        if (self.section == "api" and m_kv.group(2) == "string")
                        else TYPE_MAP[m_kv.group(2)]
                    )
                    self.active_vars.append((m_kv.group(1), ctype))
        return False

    def resolve_params(self) -> list[tuple[str, str]]:
        if self.rel.endswith("gui.yaml"):
            gui_map: dict[str, list[tuple[str, str]]] = {
                "on_touch": [("touch", "TouchPointStub"), ("touches", "std::vector<TouchPointStub>")],
                "on_update": [("touches", "std::vector<TouchPointStub>")],
                "": [("it", "esphome::display::Display &")],
            }
            if self.on_touch in gui_map:
                return gui_map[self.on_touch]
        if self.in_write_action:
            return [("state", "float")]
        if self.hook in ("on_client_connected", "on_client_synced", "on_client_disconnected") and self.section == "api":
            return [("client_info", "HostApiStringRef"), ("client_address", "HostApiStringRef")]
        if self.hook == "on_error" and self.section == "voice_assistant":
            return [("code", "std::string"), ("message", "std::string")]
        if self.hook == "on_value" and self.section in {"text_sensor", "sensor"}:
            return [("x", "std::string" if self.section == "text_sensor" else "float")]
        return HOOK_FIXED_PARAMS.get(self.hook, list(self.active_vars))


def write_yaml_full_lambdas_syntax_harness(out_cpp: Path, *, include_hal_boards: bool = False) -> int:
    """Generate a host C++20 TU compiling all block & inline YAML lambdas against checked-in host stubs."""
    yaml_files = sorted((ROOT / "modules").glob("*.yaml"))
    if include_hal_boards:
        yaml_files.extend(sorted((ROOT / "modules" / "hal").glob("*.yaml")))
        yaml_files.extend(sorted((ROOT / "boards").glob("*.yaml")))

    chunks = ['#include "yaml_lambda_harness.h"']
    fn_idx = 0
    for yf in yaml_files:
        if yf.is_file():
            fn_idx = _append_full_lambdas_from_yaml(yf, chunks, fn_idx)
    chunks.append("int main() { instantiate_runtime_and_ui_bindings_(); return 0; }")
    out_cpp.write_text("\n".join(chunks) + "\n", encoding="utf-8")
    return fn_idx


def _append_full_lambdas_from_yaml(yf: Path, chunks: list[str], fn_idx: int) -> int:
    rel = yf.relative_to(ROOT).as_posix()
    lines = yf.read_text(encoding="utf-8").splitlines()
    st = _FullYamlState(rel=rel)
    idx = 0
    while idx < len(lines):
        raw_ln = lines[idx]
        stripped = raw_ln.split("#", 1)[0].rstrip()
        if st.step_line(stripped):
            idx += 1
            continue

        m_block = re.match(
            r"^(\s*)(?:(-\s*)?lambda\s*:\s*[|>]-?|[A-Za-z0-9_]+\s*:\s*!lambda\s*[|>]-?)\s*$", raw_ln
        )
        if m_block:
            is_cond = ("!lambda" in raw_ln) or (not raw_ln.lstrip().startswith("-"))
            base_ind = len(raw_ln) - len(raw_ln.lstrip(" "))
            body_start = idx + 2
            body: list[str] = []
            idx += 1
            while idx < len(lines):
                ln = lines[idx]
                if ln.strip() and (len(ln) - len(ln.lstrip(" "))) <= base_ind:
                    break
                body.append(ln)
                idx += 1
            sig = ", ".join(f"[[maybe_unused]] {ct} {cn}" for cn, ct in st.resolve_params())
            fn_idx += 1
            chunks.extend(
                [
                    f"[[maybe_unused]] static {'auto' if is_cond else 'void'} yaml_full_fn_{fn_idx}({sig}) {{",
                    f'#line {body_start} "{rel}"',
                    _sanitize_full_lambda_cpp("\n".join(body)),
                    "}",
                ]
            )
            continue

        m_inline = re.match(
            r"""^(\s*)(?:-\s*)?(?:lambda\s*:\s*|[A-Za-z0-9_]+\s*:\s*!lambda\s+)(['"])(.*)\2\s*$""",
            stripped,
        )
        if m_inline:
            sig = ", ".join(f"[[maybe_unused]] {ct} {cn}" for cn, ct in st.resolve_params())
            ret = "auto" if "return " in m_inline.group(3) else "void"
            fn_idx += 1
            chunks.extend(
                [
                    f"[[maybe_unused]] static {ret} yaml_full_fn_{fn_idx}({sig}) {{",
                    f'#line {idx + 1} "{rel}"',
                    _sanitize_full_lambda_cpp(m_inline.group(3)),
                    "}",
                ]
            )
        idx += 1
    return fn_idx
