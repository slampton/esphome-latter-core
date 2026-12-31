"""UTF-8/JSON/LF/Markdown checks, AGENTS.md budget, terminology, product options, and core rev/version lockstep."""

from __future__ import annotations

import ast
import base64
import json
import re
import shutil
from pathlib import Path
from typing import Final

from .common import (
    BANNED_TERMS_RE,
    CORE_SECTION_FLAG_MAP,
    DEVICE_SLUG_RE,
    ROOT,
    TEXT_EXTS,
    extract_substitutions,
    iter_repo_files,
    read_text_cached,
    run_trusted_cmd,
    strip_cpp_comments_cached,
    strip_yaml_comments,
)

NOISE_KEY_BYTES: Final[int] = 32
AGENTS_MD_MAX_BYTES: Final[int] = 16384
MIN_CORE_REV: Final[int] = 2026010101
MAX_MAC_SUFFIX_BASE_NAME_LEN: Final[int] = 24
WORKFLOW_JOB_TIMEOUT_MAX_MIN: Final[int] = 60
GENERATED_CPP_HYGIENE_SKIP: Final[frozenset[str]] = frozenset(
    {
        "components/latter_ui/ui_mdi.cpp",
        "components/latter_ui/lunar_albedo_lut.cpp",
        "components/latter_ui/overlay_va_jazzy_data.h",
    }
)
REQUIRED_PRODUCT_OPTIONS: Final[tuple[str, ...]] = (
    "Minimal Digital",
    "Split-Flap",
    "Hybrid Ring",
    "Chronograph",
    "Poster Stack",
    "Nixie Tube",
    "Word Clock",
    "Live Weather",
    "Nebula",
    "Solaris",
    "Reticle",
    "Filament",
    "Mirage",
    "Ridge",
    "Bloom",
    "Rim Aura",
    "Jazzy",
    "Clock Face",
    "Photo Frame",
    "Camera View",
    "Aurora",
    "Starfield",
    "Digital Rain",
    "Fireworks",
    "Bioluminescent Reef",
    "Orbital Orrery",
    "Prism Silk",
    "Rain on Glass",
)


def _check_markdown_links_in_file(path: Path, rel: str, txt: str, failures: list[str]) -> None:
    """Validate relative links inside a Markdown file outside fenced code blocks."""
    no_comments = re.sub(r"<!--.*?-->", "", txt, flags=re.DOTALL)
    in_fence = False
    for line_no, raw_md in enumerate(no_comments.splitlines(), 1):
        if re.match(r"^\s*`{3,}|^\s*~{3,}", raw_md):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        scrubbed = re.sub(r"`[^`]*`", "", raw_md)
        for m_lnk in re.finditer(r"!?\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)", scrubbed):
            href = m_lnk.group(1).strip()
            if not href or href.startswith(("#", "http://", "https://", "mailto:", "file://")):
                continue
            rel_target = href.split("#", 1)[0].split("?", 1)[0]
            if rel_target and not (path.parent / rel_target).resolve().exists():
                failures.append(f"[MD LINK] {rel}:{line_no} broken relative link '{href}'")


def _check_yaml_noise_keys(rel: str, txt: str, failures: list[str]) -> None:
    """Verify literal Noise encryption keys decode to 32 bytes."""
    in_enc = False
    enc_indent = -1
    for line_no, raw_line in enumerate(txt.splitlines(), 1):
        stripped = raw_line.split("#", 1)[0].rstrip()
        if not stripped.strip():
            continue
        indent = len(stripped) - len(stripped.lstrip(" "))
        m_enc = re.match(r"^(\s*)encryption\s*:\s*$", stripped)
        if m_enc:
            in_enc = True
            enc_indent = len(m_enc.group(1))
            continue
        if not in_enc:
            continue
        if indent <= enc_indent:
            in_enc = False
            continue
        m_key = re.match(r"^\s*key\s*:\s*(.+?)\s*$", stripped)
        if not m_key:
            continue
        val = m_key.group(1).strip().strip('"').strip("'")
        if val.startswith(("${", "!secret")):
            continue
        try:
            decoded_key = base64.b64decode(val, validate=True)
        except ValueError as exc:
            failures.append(f"[API KEY] {rel}:{line_no} encryption key is not valid base64: {exc}")
        else:
            if len(decoded_key) != NOISE_KEY_BYTES:
                failures.append(
                    f"[API KEY] {rel}:{line_no} encryption key decodes to {len(decoded_key)} bytes (must be 32)"
                )


def _verify_git_executable_modes(failures: list[str]) -> None:
    """Enforce git index 100755 on shebang scripts and 100644 on non-shebang Python modules."""
    git_bin = shutil.which("git")
    if not git_bin or not (ROOT / ".git").exists():
        return
    res = run_trusted_cmd([git_bin, "ls-files", "-s"], cwd=ROOT)
    if res.returncode != 0:
        return
    for line in res.stdout.splitlines():
        meta, sep, rel = line.partition("\t")
        if not sep:
            continue
        mode = meta.split(" ", 1)[0]
        if not rel.endswith((".py", ".sh")):
            continue
        fpath = ROOT / rel
        if not fpath.is_file():
            continue
        has_shebang = fpath.read_bytes().startswith(b"#!")
        if has_shebang and mode != "100755":
            failures.append(
                f"[EXEC BIT] {rel} has shebang '#!' but git index mode is {mode} "
                f"(run `git update-index --chmod=+x {rel}`)"
            )
        elif rel.endswith(".py") and not has_shebang and mode == "100755":
            failures.append(
                f"[EXEC BIT] {rel} has git index mode 100755 without a '#!' shebang "
                f"(run `git update-index --chmod=-x {rel}`)"
            )


def verify_encoding_and_hygiene(failures: list[str]) -> None:
    """Enforce UTF-8 no-BOM, JSON syntax, LF shell endings, Markdown links, Noise keys, and git exec modes."""
    for path in iter_repo_files(ROOT):
        suffix = path.suffix.lower()
        if suffix not in TEXT_EXTS:
            continue
        raw = path.read_bytes()
        rel = path.relative_to(ROOT).as_posix()
        if raw.startswith(b"\xef\xbb\xbf"):
            failures.append(f"[UTF8 NO-BOM] {rel} starts with a UTF-8 BOM")
        try:
            txt = raw.decode("utf-8")
        except UnicodeDecodeError as exc:
            failures.append(f"[UTF8] {rel} is not valid UTF-8: {exc}")
            continue
        if suffix == ".sh" and b"\r" in raw:
            failures.append(f"[SHELL LF] {rel} contains CRLF line endings (must be LF)")
        if suffix == ".json":
            try:
                json.loads(txt)
            except ValueError as exc:
                failures.append(f"[JSON] {rel} failed JSON parse: {exc}")
        elif suffix == ".md":
            _check_markdown_links_in_file(path, rel, txt, failures)
        elif suffix in {".yaml", ".yml"}:
            _check_yaml_noise_keys(rel, txt, failures)
    _verify_git_executable_modes(failures)


def verify_agents_md(failures: list[str]) -> None:
    """Validate AGENTS.md presence, frontmatter prohibition, and byte budget."""
    agents_md = ROOT / "AGENTS.md"
    if not agents_md.is_file():
        failures.append("[AGENTS MD] AGENTS.md is missing")
        return
    atxt = agents_md.read_text(encoding="utf-8")
    if atxt.startswith("---"):
        failures.append("[AGENTS MD] Standalone AGENTS.md must not start with YAML frontmatter")
    size_bytes = agents_md.stat().st_size
    if size_bytes >= AGENTS_MD_MAX_BYTES:
        failures.append(f"[AGENTS MD] AGENTS.md ({size_bytes} B) exceeds {AGENTS_MD_MAX_BYTES} B cap")


def _split_top_level_args(expr: str) -> list[str]:
    out: list[str] = []
    cur: list[str] = []
    depth = 0
    for ch in expr:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == "," and depth == 0:
            out.append("".join(cur).strip())
            cur = []
        else:
            cur.append(ch)
    if cur:
        out.append("".join(cur).strip())
    return out


def _arg_has_unwrapped_i32(arg: str, vpat: re.Pattern[str] | None) -> bool:
    if "static_cast<int32_t>" in arg:
        return True
    if vpat is None:
        return False
    stripped = re.sub(r"static_cast<[^>]+>\s*\([^()]*\)", "", arg)
    stripped = re.sub(r"[A-Za-z_]\w*\s*\([^()]*\)", "", stripped)
    return bool(vpat.search(stripped))


def _find_esp32_int32_deduction_mismatch(clean_cpp: str) -> str | None:
    for block in re.split(r"(?m)^}\s*$", clean_cpp):
        if "std::" not in block or "int32_t" not in block:
            continue
        i32_vars = set(re.findall(r"\bint32_t\s+(?:const\s+)?([A-Za-z_]\w*)\s*(?:=|\{|;|,)", block))
        vpat = re.compile(r"\b(?:" + "|".join(sorted(i32_vars)) + r")\b") if i32_vars else None
        for m in re.finditer(r"std::(?:min|max|clamp)\s*\(", block):
            pos, depth = m.end(), 1
            while pos < len(block) and depth > 0:
                if block[pos] == "(":
                    depth += 1
                elif block[pos] == ")":
                    depth -= 1
                pos += 1
            if depth != 0:
                continue
            args = _split_top_level_args(block[m.end() : pos - 1])
            if not any(re.fullmatch(r"-?\d+", a) for a in args):
                continue
            if any(_arg_has_unwrapped_i32(a, vpat) for a in args):
                return block[m.start() : pos].strip()
    return None


def _check_cpp_hygiene_file(path: Path, rel: str, failures: list[str]) -> None:
    if rel in GENERATED_CPP_HYGIENE_SKIP:
        return
    clean_cpp = strip_cpp_comments_cached(path)
    low_cpp = clean_cpp.lower()
    if "assist" in low_cpp:
        m_slug = DEVICE_SLUG_RE.search(clean_cpp)
        if m_slug:
            failures.append(
                f"[TRAITS NOT NAMES] {rel} hardcodes product slug {m_slug.group(0)!r} (use LATTER_* traits)"
            )
    if re.search(
        r"(?:__attribute__\s*\(\([^)]*\)\)|IRAM_ATTR|DRAM_ATTR|RTC_NOINIT_ATTR)\s*\[\[",
        clean_cpp,
    ):
        failures.append(
            f"[GCC ATTR ORDER] {rel} places C++ [[...]] attribute after GNU __attribute__/IRAM_ATTR "
            "(put [[...]] before __attribute__)"
        )
    if not rel.startswith("components/latter_beacon/") and not re.search(r"\bnamespace\s+esphome\b", clean_cpp):
        m_unqual_hal = re.search(r"(?<![:\w.>])(?:millis|micros)\s*\(", clean_cpp)
        if m_unqual_hal:
            failures.append(
                f"[ESPHOME NAMESPACE] {rel} calls unqualified {m_unqual_hal.group(0).strip()!r} "
                "outside namespace esphome (use esphome::millis() / esphome::micros())"
            )
    m_u32_minmax = re.search(r"std::(?:min|max|clamp)\s*\([^;()]*?\b\d+[Uu]\b", clean_cpp)
    if m_u32_minmax:
        failures.append(
            f"[ESP32 UINT32 DEDUCTION] {rel} passes unsigned int literal to untyped {m_u32_minmax.group(0).strip()!r} "
            "(fails on 32-bit ESP-IDF where uint32_t is unsigned long; use std::min<uint32_t>/std::max<uint32_t>/std::clamp<uint32_t>)"
        )
    i32_mismatch = _find_esp32_int32_deduction_mismatch(clean_cpp)
    if i32_mismatch:
        failures.append(
            f"[ESP32 INT32 DEDUCTION] {rel} passes int32_t with plain int literal to untyped {i32_mismatch!r} "
            "(fails on 32-bit ESP-IDF Newlib where int32_t is long int; use std::min<int>/std::max<int>/std::clamp<int> or static_cast<int>)"
        )
    if re.search(r"\bis_always_lock_free\b", clean_cpp):
        failures.append(
            f"[ESP32 ATOMIC LOCK-FREE] {rel} uses is_always_lock_free "
            "(false on ESP32-S3 + PSRAM under ESP-IDF -mdisable-hardware-atomics; "
            "assert sizeof(...) <= 4 instead)"
        )
    m_retired_db = re.search(r'"(listen_start|listen_stop|talk_message|doorbell_intercom)"', clean_cpp)
    if m_retired_db:
        failures.append(
            f"[PHANTOM RPC] {rel} references retired doorbell action {m_retired_db.group(1)!r} "
            "(use canonical intercom_call actions)"
        )
    if rel in ("include/ui_gfx.h", "components/latter_ui/latter_ui_bridge.cpp") and re.search(
        r"#\s*if\s+!?\s*LATTER_CHIP_P4\b", clean_cpp
    ):
        failures.append(
            f"[CAPABILITY TRAIT] {rel} branches PSRAM budgeting on LATTER_CHIP_P4 (use LATTER_PSRAM_MB < 16)"
        )
    m_ts_minmax = re.search(
        r"std::(?:min|max)\s*(?:<[^>]+>)?\s*\([^;()]*\b(?:last_[a-z0-9_]*_ms|touch_last_tap_ms|last_user_touch_ms|last_screen_wake_ms)\b",
        clean_cpp,
    )
    if m_ts_minmax:
        failures.append(
            f"[ROLLOVER UNSAFE MINMAX] {rel} uses {m_ts_minmax.group(0).strip()!r} on monotonic uint32_t timestamps "
            "(fails across 49.7-day wrap; use latest_monotonic_ts(a, b, now_ms))"
        )
    if re.search(r"\bapply_if_newer\s*\(", clean_cpp):
        failures.append(
            f"[PREMATURE REV GUARD] {rel} uses retired apply_if_newer() "
            "(use is_newer_epoch_rev() before parse and commit_epoch_rev() after parse succeeds)"
        )


def _check_yaml_hygiene_file(rel: str, txt: str, failures: list[str]) -> None:
    yclean = strip_yaml_comments(txt)
    if re.search(r"(?m)^globals\s*:", yclean):
        failures.append(f"[ZERO YAML GLOBALS] {rel} declares forbidden YAML globals: block")
    m_dead = re.search(
        r"(?m)^\s+(screen_w|screen_h|art_shape|default_clock_face|default_start_app|"
        r"default_art_mode|default_screensaver_style|default_album_sort|"
        r"default_artist_album_sort|default_podcast_sort)\s*:",
        yclean,
    )
    if m_dead:
        failures.append(f"[DEAD SUBSTITUTION] {rel} declares retired '{m_dead.group(1)}' substitution")
    if rel.startswith("devices/"):
        m_dup = re.search(
            r"(?m)^\s+(device_model|font_[a-z_]+_size|art_resize|sendspin_art_resize|sendspin_buffer_size|"
            r"announcement_buffer_size|mww_internal_ram|audio_[a-z_]+|api_reboot_timeout|"
            r"api_outgoing_delay|api_keepalive)\s*:",
            yclean,
        )
        if m_dup:
            failures.append(
                f"[DEVICE SUBS] {rel} duplicates board-owned substitution '{m_dup.group(1)}' (keep in boards/*.yaml)"
            )
    for sec in ("sensor", "text_sensor", "binary_sensor"):
        m_sec = re.search(rf"(?m)^{sec}\s*:\s*\n((?:[ \t]+.*\n?)*)", yclean)
        if m_sec and re.search(r"(?m)^\s*-\s*platform:\s*homeassistant\b", m_sec.group(1)):
            failures.append(
                f"[DANGLING HA SENSOR] {rel} subscribes {sec} via platform: homeassistant (use Protocol v1)"
            )


def verify_terminology_and_yaml_globals(failures: list[str]) -> None:
    """Enforce terminology, trait-based C++ branching, zero YAML globals, and descriptive product options."""
    for folder in ("components", "include", "modules", "boards", "devices", "examples"):
        for path in iter_repo_files(ROOT / folder):
            suffix = path.suffix.lower()
            if suffix not in TEXT_EXTS:
                continue
            rel = path.relative_to(ROOT).as_posix()
            txt = read_text_cached(path)
            if folder != "examples" and rel not in GENERATED_CPP_HYGIENE_SKIP:
                m_term = BANNED_TERMS_RE.search(txt)
                if m_term:
                    failures.append(f"[TERMINOLOGY] {rel} contains banned term {m_term.group(0)!r}")
            if folder in ("include", "components") and suffix in {".h", ".hpp", ".cpp"}:
                _check_cpp_hygiene_file(path, rel, failures)
            if suffix in {".yaml", ".yml"}:
                _check_yaml_hygiene_file(rel, txt, failures)

    option_headers = (
        sorted((ROOT / "include" / "state").glob("*.h"))
        + sorted((ROOT / "include").glob("hal_*.h"))
        + [ROOT / "include" / "latter_protocol.h"]
    )
    combined_opts = "\n".join(p.read_text(encoding="utf-8") for p in option_headers if p.is_file())
    failures.extend(
        f"[PRODUCT OPTIONS] include/state/*.h + include/hal_*.h + include/latter_protocol.h missing option {req_opt!r}"
        for req_opt in REQUIRED_PRODUCT_OPTIONS
        if f'"{req_opt}"' not in combined_opts
    )


def verify_core_rev_and_version_lockstep(failures: list[str]) -> None:
    """Verify LATTER_CORE_REV == LATTER_YAML_REV, ESPHome version pins, and version lockstep."""
    core_revs: list[int] = []
    yaml_revs: list[int] = []
    scan_files = (
        iter_repo_files(ROOT / "include")
        + iter_repo_files(ROOT / "components")
        + iter_repo_files(ROOT / "modules")
    )
    for path in scan_files:
        if path.suffix.lower() not in {".h", ".hpp", ".cpp", ".yaml"}:
            continue
        txt = read_text_cached(path)
        core_revs.extend(int(m.group(1)) for m in re.finditer(r"(?m)^\s*#\s*define\s+LATTER_CORE_REV\s+(\d+)[ULul]*\b", txt))
        yaml_revs.extend(
            int(m.group(1))
            for m in re.finditer(
                r"constexpr\s+(?:long|uint32_t|unsigned(?:\s+long)?)\s+LATTER_YAML_REV\s*=\s*(\d+)[ULul]*\s*;", txt
            )
        )
    if not core_revs or not yaml_revs or set(core_revs) != set(yaml_revs):
        failures.append(
            f"[CORE REV LOCKSTEP] LATTER_CORE_REV ({core_revs}) and LATTER_YAML_REV ({yaml_revs}) must exist and match"
        )
    elif min(core_revs) < MIN_CORE_REV:
        failures.append(f"[CORE REV LOCKSTEP] LATTER_CORE_REV ({core_revs[0]}) must be >= {MIN_CORE_REV}")

    dev_mins: set[str] = set()
    for dev_file in sorted((ROOT / "devices").glob("*.yaml")):
        dtxt = dev_file.read_text(encoding="utf-8")
        mm = re.search(r"min_version:\s*(\S+)", dtxt)
        dev_mins.add(mm.group(1) if mm else f"<missing:{dev_file.name}>")
    expected_esphome_ver = next(iter(dev_mins)) if len(dev_mins) == 1 else None
    expected_ver_code: str | None = None
    if expected_esphome_ver and re.fullmatch(r"\d+\.\d+\.\d+", expected_esphome_ver):
        parts = expected_esphome_ver.split(".")
        expected_ver_code = f"VERSION_CODE({parts[0]}, {parts[1]}, {parts[2]})"

    if expected_ver_code is None:
        failures.append(
            f"[ESPHOME PIN LOCKSTEP] devices/*.yaml min_version must share one X.Y.Z pin (got {sorted(dev_mins)})"
        )
    else:
        for code_rel in (
            "include/esphome_bridge.h",
            "components/latter_core/esphome_bridge.cpp",
            "tools/verify_core/host_stubs_esphome.py",
        ):
            code_p = ROOT / code_rel
            if not code_p.is_file() or expected_ver_code not in code_p.read_text(encoding="utf-8"):
                failures.append(f"[ESPHOME PIN LOCKSTEP] {code_rel} must reference {expected_ver_code}")
        nb_p = ROOT / "tools" / "new_board.py"
        if not nb_p.is_file() or f"min_version: {expected_esphome_ver}" not in nb_p.read_text(encoding="utf-8"):
            failures.append(
                f"[ESPHOME PIN LOCKSTEP] tools/new_board.py must scaffold min_version: {expected_esphome_ver}"
            )

    sys_core_txt = (ROOT / "modules" / "system_core.yaml").read_text(encoding="utf-8")
    if not re.search(r'(?m)^\s*latter_ref:\s*"main"\s*$', sys_core_txt):
        failures.append('[ASSET REF LOCKSTEP] modules/system_core.yaml must define `latter_ref: "main"`')
    for mod_rel in ("modules/audio_pipeline.yaml", "modules/voice_assistant.yaml"):
        mod_txt = (ROOT / mod_rel).read_text(encoding="utf-8")
        if "/esphome-latter-core/main/" in mod_txt or "${latter_asset_ref}" in mod_txt:
            failures.append(
                f"[ASSET REF LOCKSTEP] {mod_rel} must reference ${{latter_ref}} (not /main/ or retired ${{latter_asset_ref}})"
            )
    m_ver = re.search(r'(?m)^\s*version:\s*"([^"]+)"', sys_core_txt)
    if not m_ver:
        failures.append("[VERSION LOCKSTEP] modules/system_core.yaml missing version substitution")
    else:
        core_ver = m_ver.group(1)
        for path in sorted((ROOT / "devices").glob("*.yaml")) + sorted((ROOT / "examples").glob("*.yaml")):
            psubs = extract_substitutions([path])
            if "version" in psubs:
                failures.append(
                    f"[VERSION LOCKSTEP] {path.relative_to(ROOT).as_posix()} duplicates version "
                    f"substitution ({psubs['version']!r}); single-source in modules/system_core.yaml"
                )
        idx_txt = (ROOT / "index.html").read_text(encoding="utf-8")
        if f">v{core_ver}<" not in idx_txt:
            failures.append(f"[VERSION LOCKSTEP] index.html nav-badge does not match v{core_ver}")

    _verify_ci_and_device_pins(failures)


def _yaml_top_block(clean_yaml: str, key: str) -> str:
    """Return indented body lines belonging to a top-level YAML mapping key."""
    lines: list[str] = []
    in_block = False
    for raw in clean_yaml.splitlines():
        if not raw.strip():
            continue
        if not raw[0].isspace():
            in_block = bool(re.match(rf"^{re.escape(key)}\s*:\s*$", raw.rstrip()))
            continue
        if in_block:
            lines.append(raw)
    return "\n".join(lines)


def _verify_device_mac_suffix(dev_file: Path, dtxt: str, failures: list[str]) -> None:
    """Verify per-Device MAC-suffix substitution, esphome wiring, and 24-char base name cap."""
    dclean = strip_yaml_comments(dtxt)
    subs_block = _yaml_top_block(dclean, "substitutions")
    esphome_block = _yaml_top_block(dclean, "esphome")
    if not re.search(r'(?m)^[ \t]+name_add_mac_suffix:\s*"false"\s*$', subs_block):
        failures.append(
            f'[MAC SUFFIX] {dev_file.name} must define substitutions.name_add_mac_suffix: "false"'
        )
    if not re.search(r"(?m)^[ \t]+name_add_mac_suffix:\s*\$\{name_add_mac_suffix\}\s*$", esphome_block):
        failures.append(
            f"[MAC SUFFIX] {dev_file.name} must set esphome.name_add_mac_suffix: ${{name_add_mac_suffix}}"
        )
    base_name = extract_substitutions([dev_file]).get("name", "")
    if not base_name or len(base_name) > MAX_MAC_SUFFIX_BASE_NAME_LEN:
        failures.append(
            f"[MAC SUFFIX] {dev_file.name} base name {base_name!r} ({len(base_name)} chars) "
            f"must be 1..{MAX_MAC_SUFFIX_BASE_NAME_LEN} chars (ESPHome 31 - 7 MAC suffix limit)"
        )


def _verify_workflow_mac_suffix_matrix(wf_rel: str, wf_txt: str, failures: list[str]) -> None:
    """Verify every matrix `slug:` entry passes `-s name_add_mac_suffix true` in `subs:` with exact parity."""
    clean = strip_yaml_comments(wf_txt)
    items: list[tuple[str, list[str]]] = []
    cur_slug: str | None = None
    cur_indent = -1
    cur_lines: list[str] = []

    for raw in clean.splitlines():
        if not raw.strip():
            continue
        indent = len(raw) - len(raw.lstrip(" "))
        m_slug = re.match(r"^(\s*)-\s+slug:\s*(\S+)\s*$", raw)
        if m_slug:
            if cur_slug is not None:
                items.append((cur_slug, cur_lines))
            cur_indent = len(m_slug.group(1))
            cur_slug = m_slug.group(2)
            cur_lines = []
            continue
        if cur_slug is not None:
            if indent <= cur_indent:
                items.append((cur_slug, cur_lines))
                cur_slug = None
                cur_lines = []
            else:
                cur_lines.append(raw)
    if cur_slug is not None:
        items.append((cur_slug, cur_lines))

    if not items:
        failures.append(f"[MAC SUFFIX] {wf_rel} has no matrix slug entries")
        return

    matched = 0
    for item_slug, body_lines in items:
        body = "\n".join(body_lines)
        if re.search(r"(?m)^\s+subs:\s*.*-s\s+name_add_mac_suffix\s+true\b", body):
            matched += 1
        else:
            failures.append(
                f"[MAC SUFFIX] {wf_rel} matrix entry {item_slug!r} must pass `-s name_add_mac_suffix true` in subs"
            )
    subs_flag_count = len(re.findall(r"(?m)^\s+subs:\s*.*-s\s+name_add_mac_suffix\s+true\b", clean))
    if matched != len(items) or subs_flag_count != len(items):
        failures.append(
            f"[MAC SUFFIX] {wf_rel} MAC-suffix subs count ({subs_flag_count}) != matrix slug count ({len(items)})"
        )


def _verify_workflow_job_timeouts(wf_rel: str, wf_txt: str, failures: list[str]) -> None:
    in_jobs = False
    cur_job: str | None = None
    cur_timeout: int | None = None
    for line in strip_yaml_comments(wf_txt).splitlines():
        if not line.strip():
            continue
        indent = len(line) - len(line.lstrip(" "))
        if indent == 0:
            if cur_job is not None and cur_timeout is None:
                failures.append(
                    f"[CI TIMEOUT] {wf_rel} job {cur_job!r} must declare timeout-minutes (1..{WORKFLOW_JOB_TIMEOUT_MAX_MIN})"
                )
            cur_job = None
            cur_timeout = None
            in_jobs = line.strip() == "jobs:"
            continue
        if not in_jobs:
            continue
        if indent == 2:
            m_job = re.match(r"^  ([A-Za-z0-9_-]+):\s*$", line)
            if m_job:
                if cur_job is not None and cur_timeout is None:
                    failures.append(
                        f"[CI TIMEOUT] {wf_rel} job {cur_job!r} must declare timeout-minutes (1..{WORKFLOW_JOB_TIMEOUT_MAX_MIN})"
                    )
                cur_job = m_job.group(1)
                cur_timeout = None
        elif indent == 4 and cur_job is not None:
            m_to = re.match(r"^    timeout-minutes:\s*([1-9]\d*)\s*$", line)
            if m_to and 1 <= int(m_to.group(1)) <= WORKFLOW_JOB_TIMEOUT_MAX_MIN:
                cur_timeout = int(m_to.group(1))
    if cur_job is not None and cur_timeout is None:
        failures.append(
            f"[CI TIMEOUT] {wf_rel} job {cur_job!r} must declare timeout-minutes (1..{WORKFLOW_JOB_TIMEOUT_MAX_MIN})"
        )


def _verify_ci_and_device_pins(failures: list[str]) -> None:
    val_txt = (ROOT / ".github" / "workflows" / "validate.yml").read_text(encoding="utf-8")
    rel_txt = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
    canary_path = ROOT / ".github" / "workflows" / "esphome-canary.yml"
    if not canary_path.is_file():
        failures.append("[CI CANARY] .github/workflows/esphome-canary.yml is missing")
    for wf_path in sorted((ROOT / ".github" / "workflows").glob("*.yml")):
        wf_rel = wf_path.relative_to(ROOT).as_posix()
        wf_txt = wf_path.read_text(encoding="utf-8")
        if not re.search(r"(?m)^permissions:\s*\n\s+contents:\s*read\b", wf_txt):
            failures.append(f"[CI PERMISSIONS] {wf_rel} must set workflow-level `permissions: contents: read`")
        _verify_workflow_job_timeouts(wf_rel, wf_txt, failures)
        for line_no, raw_ln in enumerate(wf_txt.splitlines(), 1):
            m_uses = re.match(r"^\s*(?:-\s*)?uses:\s*([^\s#]+)", raw_ln)
            if not m_uses:
                continue
            ref = m_uses.group(1)
            if ref.startswith("docker://"):
                if not re.search(r"@sha256:[0-9a-f]{64}$", ref):
                    failures.append(f"[CI SHA PIN] {wf_rel}:{line_no} unpinned docker image {ref!r}")
            elif not re.search(r"@[0-9a-f]{40}$", ref):
                failures.append(f"[CI SHA PIN] {wf_rel}:{line_no} unpinned GitHub Action {ref!r}")

    ci_pins = re.findall(r"esphome==(\S+)", val_txt) + re.findall(
        r"ghcr\.io/esphome/esphome:([^@\s]+)", rel_txt
    )
    dev_mins: set[str] = set()
    for dev_file in sorted((ROOT / "devices").glob("*.yaml")):
        dtxt = dev_file.read_text(encoding="utf-8")
        mm = re.search(r"min_version:\s*(\S+)", dtxt)
        dev_mins.add(mm.group(1) if mm else f"<missing:{dev_file.name}>")
        if not re.search(r"(?m)^improv_serial:\s*$", dtxt) or "improv_ble" in dtxt:
            failures.append(f"[PROVISIONING] {dev_file.name} must declare improv_serial: and never improv_ble")
        if not re.search(r"(?m)^latter_beacon:\s*\n\s+id:\s*ble_ctrl\b", dtxt) or re.search(
            r"(?m)^(esp32_ble|esp32_ble_beacon):", dtxt
        ):
            failures.append(f"[ONE BEACON] {dev_file.name} must declare latter_beacon (id: ble_ctrl) only")
        if "latter_hal" in dtxt:
            failures.append(f"[COMPONENTS] {dev_file.name} still references retired latter_hal")
        _verify_device_mac_suffix(dev_file, dtxt, failures)
    if len(dev_mins) != 1 or not ci_pins or any(p != next(iter(dev_mins)) for p in ci_pins):
        failures.append(f"[ESPHOME PIN LOCKSTEP] device min_version {sorted(dev_mins)} != CI pins {ci_pins}")
    if "compile devices/" not in val_txt or "\n  promote:" not in val_txt or "refs/heads/main" not in val_txt:
        failures.append("[DEV GATE] validate.yml must compile devices and fast-forward main in promote job")
    if "desk-assistant-rev1" not in val_txt:
        failures.append("[DEV GATE] validate.yml must compile desk-assistant-rev1 silicon variant")
    if re.search(r"(?m)^\s*push:\s*\n\s+tags:", rel_txt):
        failures.append("[RELEASE GATE] release.yml must not duplicate triggers with `push: tags:`")
    if "test_latter_state" in val_txt or "test_all.cpp" in val_txt:
        failures.append("[DEV GATE] validate.yml still references retired single-file host test")
    _verify_workflow_mac_suffix_matrix(".github/workflows/release.yml", rel_txt, failures)
    _verify_workflow_mac_suffix_matrix(".github/workflows/validate.yml", val_txt, failures)
    idx_txt = (ROOT / "index.html").read_text(encoding="utf-8")
    for rel_slug in re.findall(r"(?m)^\s*-\s+slug:\s*(\S+)\s*$", strip_yaml_comments(rel_txt)):
        manifest_ref = f"manifests/{rel_slug}.json"
        if manifest_ref not in idx_txt:
            failures.append(
                f"[WEB INSTALLER PARITY] index.html missing {manifest_ref!r} published by release.yml"
            )
    if not re.search(r"-s\s+name_add_mac_suffix\s+true\s+config\b", strip_yaml_comments(val_txt)):
        failures.append(
            "[MAC SUFFIX] validate.yml must validate devices/*.yaml with `-s name_add_mac_suffix true config`"
        )
    if canary_path.is_file():
        canary_txt = canary_path.read_text(encoding="utf-8")
        _verify_workflow_mac_suffix_matrix(".github/workflows/esphome-canary.yml", canary_txt, failures)
        canary_clean = strip_yaml_comments(canary_txt)
        if not re.search(r"-s\s+name_add_mac_suffix\s+true\s+config\b", canary_clean):
            failures.append(
                "[MAC SUFFIX] esphome-canary.yml must validate devices/*.yaml with `-s name_add_mac_suffix true config`"
            )
        if "desk-assistant-rev1" not in canary_clean or "desk-assistant-rev3" not in canary_clean:
            failures.append(
                "[CI CANARY] esphome-canary.yml must compile both desk-assistant-rev1 and desk-assistant-rev3"
            )

    # Guardrail: ruff.toml target-version must not exceed the lowest Python version in validate.yml,
    # and Python 3.14+ stdlib features like `map(..., strict=...)` are forbidden while CI runs 3.13.
    ruff_toml = ROOT / "ruff.toml"
    ci_py_versions = [
        (int(m.group(1)), int(m.group(2)))
        for m in re.finditer(r'python-version:\s*["\']?(\d+)\.(\d+)["\']?', strip_yaml_comments(val_txt))
    ]
    if ruff_toml.is_file() and ci_py_versions:
        min_ci_py = min(ci_py_versions)
        m_tv = re.search(r'target-version\s*=\s*"py(\d)(\d+)"', ruff_toml.read_text(encoding="utf-8"))
        if m_tv:
            ruff_py = (int(m_tv.group(1)), int(m_tv.group(2)))
            if ruff_py > min_ci_py:
                failures.append(
                    f"[PYTHON CI PARITY] ruff.toml target-version py{ruff_py[0]}{ruff_py[1]} exceeds "
                    f"lowest validate.yml python-version {min_ci_py[0]}.{min_ci_py[1]}"
                )
        if min_ci_py < (3, 14):
            for py_dir in (ROOT / "tools", ROOT / "components"):
                for py_file in sorted(py_dir.rglob("*.py")):
                    ptree = ast.parse(py_file.read_text(encoding="utf-8"), filename=str(py_file))
                    for node in ast.walk(ptree):
                        if (
                            isinstance(node, ast.Call)
                            and isinstance(node.func, ast.Name)
                            and node.func.id == "map"
                            and any(kw.arg == "strict" for kw in node.keywords)
                        ):
                            rel_py = py_file.relative_to(ROOT).as_posix()
                            failures.append(
                                f"[PYTHON CI PARITY] {rel_py}:{node.lineno} uses Python 3.14+ map(..., strict=...) "
                                f"incompatible with validate.yml Python {min_ci_py[0]}.{min_ci_py[1]}"
                            )


def _verify_core_schema_macro_parity(failures: list[str]) -> None:
    """Verify components/latter_core/__init__.py schema keys stay 1:1 with CORE_SECTION_FLAG_MAP."""
    init_path = ROOT / "components" / "latter_core" / "__init__.py"
    tree = ast.parse(init_path.read_text(encoding="utf-8"), filename=str(init_path))
    conf_values: dict[str, str] = {
        "CONF_WIDTH": "width",
        "CONF_HEIGHT": "height",
        "CONF_PIN": "pin",
    }
    schema_keys: dict[str, set[str]] = {}
    schema_var_to_section = {
        "_DISPLAY_SCHEMA": "display",
        "_BACKLIGHT_SCHEMA": "backlight",
        "_POWER_SCHEMA": "power",
        "_AUDIO_SCHEMA": "audio",
        "_CAPABILITIES_SCHEMA": "capabilities",
        "_DRIVERS_SCHEMA": "drivers",
        "_DIAGNOSTICS_SCHEMA": "diagnostics",
    }
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            name = node.targets[0].id
            if name.startswith("CONF_") and isinstance(node.value, ast.Constant) and isinstance(node.value.value, str):
                conf_values[name] = node.value.value
            elif name in schema_var_to_section and isinstance(node.value, ast.Call):
                sec = schema_var_to_section[name]
                if node.value.args and isinstance(node.value.args[0], ast.Dict):
                    keys: set[str] = set()
                    for k_node in node.value.args[0].keys:
                        if isinstance(k_node, ast.Call) and k_node.args:
                            arg0 = k_node.args[0]
                            if isinstance(arg0, ast.Name):
                                keys.add(conf_values.get(arg0.id, arg0.id))
                    schema_keys[sec] = keys
    non_macro_keys: dict[str, set[str]] = {"power": {"hibernate_holds"}}
    for sec, expected_keys in schema_keys.items():
        extra_non_macro = non_macro_keys.get(sec, set())
        if not extra_non_macro.issubset(expected_keys):
            failures.append(
                f"[CORE SCHEMA PARITY] components/latter_core/__init__.py {sec!r} missing expected "
                f"non-macro key(s): {sorted(extra_non_macro - expected_keys)}"
            )
        mapped_keys = set(CORE_SECTION_FLAG_MAP.get(sec, ()))
        if mapped_keys != (expected_keys - extra_non_macro):
            failures.append(
                f"[CORE SCHEMA PARITY] CORE_SECTION_FLAG_MAP[{sec!r}] ({sorted(mapped_keys)}) "
                f"!= components/latter_core/__init__.py ({sorted(expected_keys - extra_non_macro)})"
            )


def verify_static_repo_invariants(failures: list[str]) -> None:
    """Run all general static repository hygiene and lockstep checks."""
    verify_encoding_and_hygiene(failures)
    verify_agents_md(failures)
    verify_terminology_and_yaml_globals(failures)
    verify_core_rev_and_version_lockstep(failures)
    _verify_core_schema_macro_parity(failures)
