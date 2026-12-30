"""Device UI fast-primitives, dirty-band, D-070/D-072/D-073 design drift, WCAG contrast, and mm checks."""

from __future__ import annotations

import ast
import re
from collections.abc import Callable
from pathlib import Path
from typing import Final

from .common import (
    RAW_IT_DRAW_RE,
    ROOT,
    collect_yaml_include_chain,
    extract_substitutions,
    parse_latter_core_flags,
    strip_cpp_comments,
    strip_cpp_comments_cached,
    strip_cpp_strings_and_comments,
    strip_cpp_strings_and_comments_cached,
    strip_yaml_comments,
)

CARD_BOX_RAD_ARG_IDX: Final[int] = 7
MIN_CONTRAST_RATIO: Final[float] = 4.5
MIN_SMALL_FONT_MM: Final[float] = 1.95
MIN_MICRO_FONT_MM: Final[float] = 1.64
SRGB_LINEAR_CUTOFF: Final[float] = 0.04045
WEARABLE_DEFAULT_CORNER_R: Final[int] = 116
RECT_DEFAULT_CORNER_R: Final[int] = 0
FONT_SUB_MAP: Final[tuple[tuple[str, str], ...]] = (
    ("font_time_size", "font_time"),
    ("font_chrono_size", "font_chrono_time"),
    ("font_date_size", "font_date"),
    ("font_btn_bold_size", "font_btn_bold"),
    ("font_small_size", "font_small"),
    ("font_micro_size", "font_micro"),
    ("font_games_size", "font_games_title"),
    ("font_ambient_time_size", "font_ambient_time"),
    ("font_ambient_date_size", "font_ambient_date"),
    ("font_home_weather_size", "font_home_weather"),
)

LOW_LEVEL_GFX_FILES: Final[frozenset[str]] = frozenset(
    {
        "ui_surface.h",
        "ui_esphome_display.h",
        "ui_gfx.h",
        "ui_gfx.cpp",
    }
)
MODE_BAR_FAMILIES: Final[frozenset[str]] = frozenset(
    {"area_hub", "weather", "home_hub", "time", "calendar", "music", "cameras", "remote"}
)
CHROME_TOKEN_FAMILIES: Final[frozenset[str]] = frozenset(
    {"cameras", "area_hub", "home_hub", "calendar", "music", "time", "system", "remote", "pinned"}
)
LIST_SLOT5_FAMILIES: Final[frozenset[str]] = frozenset({"music", "cameras", "home_hub"})
RETIRED_UI_TOKENS: Final[tuple[str, ...]] = (
    "MUSIC_HEADER_ENQUEUE_BTN",
    "compute_music_bento_tile_geom",
    "open_music_header_action_sheet",
    "parse_intercom_targets_list",
    "INTERCOM_UNLOCK_BTN",
    "INTERCOM_SEG_CALL",
    "ENTRY_CARD_BASE",
    "resolve_doorbell_quick_unlock_target",
    "kMaxContentColW",
    "SCREEN_R",
    "game_2048_pending_dir",
    "MusicDrilldown::SETTINGS",
    "MUSIC_ROW_MORE_BASE",
    "remote_mode_bar_win_start",
    "LIGHT_ORB_BTN",
    "marble_touch_y",
    "SkyCloudSlice",
    "step_wrap_range",
    "card_row_dirty_band",
    "is_music_playing_for_compositor",
    "QUICK_VOL_SLIDER",
    "GameInputCmd::UP",
    "GameInputCmd::DOWN",
    "kChromeWarmKelvin",
    "kChromeCoolKelvin",
    "kChromeRgbRed",
    "kChromeRgbGreen",
    "kChromeRgbBlue",
    "kChromeCaptionBg",
    "kChromePlayGlyph",
    "step_music_peer_tab",
    "draw_icon_power",
    "mark_music_progress_dirty_band",
    "area_card3_stride",
    "area_card3_h",
    "area_card3_w",
    "area_card3_cy",
    "area_card3_y",
    "area_card_left",
    "area_card_right",
    "tool_card3_stride",
    "light_kelvin_bar_w",
    "compute_area_card_div_offset",
)
UINT32_PTR_ALIAS_RE: Final[re.Pattern[str]] = re.compile(
    r"\breinterpret_cast\s*<\s*[^>\n]*\buint32_t\s*\*"
)
DIRECT_QA_CLOSE_RE: Final[re.Pattern[str]] = re.compile(
    r"(?<!\bbool\s)\bquick_actions_open\s*=\s*false\b"
)
RETIRED_SCALE_CALL_RE: Final[re.Pattern[str]] = re.compile(
    r"(?<!\.)\bscale_(?:x|y|s|w|min|min_f)(?:_for)?\s*\("
)
BTN_WIDGET_PAT: Final[str] = (
    r"\b(ui::(?:action_pill(?:_centered|_row)?|setting_cycle_row|slider_card_row|"
    r"list_row|grid_tile|toggle_card_row|segmented_toggle|keypad_button))"
)


def _srgb_rel_luminance(hex_rgb: str) -> float:
    r = int(hex_rgb[0:2], 16) / 255.0
    g = int(hex_rgb[2:4], 16) / 255.0
    b = int(hex_rgb[4:6], 16) / 255.0

    def _lin(c: float) -> float:
        return c / 12.92 if c <= SRGB_LINEAR_CUTOFF else ((c + 0.055) / 1.055) ** 2.4

    return 0.2126 * _lin(r) + 0.7152 * _lin(g) + 0.0722 * _lin(b)


def _wcag_contrast(hex_a: str, hex_b: str) -> float:
    la = _srgb_rel_luminance(hex_a)
    lb = _srgb_rel_luminance(hex_b)
    hi, lo = (la, lb) if la >= lb else (lb, la)
    return (hi + 0.05) / (lo + 0.05)


def _iter_balanced_calls(src: str, fn_pattern: str) -> list[tuple[str, str]]:
    """Return `(matched_fn_name, raw_argument_list)` for each call matching `fn_pattern`."""
    out: list[tuple[str, str]] = []
    for m in re.finditer(fn_pattern + r"\s*\(", src):
        fn_name = m.group(1)
        start = m.end()
        depth = 1
        pos = start
        n = len(src)
        while pos < n and depth > 0:
            ch = src[pos]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            pos += 1
        if depth == 0:
            out.append((fn_name, src[start : pos - 1]))
    return out


def _split_top_level_args(arg_str: str) -> list[str]:
    parts: list[str] = []
    cur: list[str] = []
    depth = 0
    for ch in arg_str:
        if ch == "," and depth == 0:
            parts.append("".join(cur).strip())
            cur = []
        else:
            if ch in "([{":
                depth += 1
            elif ch in ")]}":
                depth -= 1
            cur.append(ch)
    if cur:
        parts.append("".join(cur).strip())
    return parts


def _page_family(filename: str) -> str:
    return filename.removesuffix(".cpp").removeprefix("page_")


def _read_display_pipeline(gui_uncommented: str) -> tuple[str, str]:
    """Return `(disp_bridge_clean, combined_pipeline)` across gui.yaml, ui_esphome_display.h, and ui_compositor.cpp."""
    disp_bridge = strip_cpp_comments(_read_opt(ROOT / "include" / "ui_esphome_display.h"))
    compositor = strip_cpp_comments(_read_opt(ROOT / "components" / "latter_ui" / "ui_compositor.cpp"))
    return disp_bridge, f"{gui_uncommented}\n{disp_bridge}\n{compositor}"


def _check_ui_source_primitives(failures: list[str]) -> None:
    for path in sorted((ROOT / "include" / "state").glob("*.h")):
        rel = path.relative_to(ROOT).as_posix()
        masked = strip_cpp_strings_and_comments_cached(path)
        for retired_tok in RETIRED_UI_TOKENS:
            if re.search(rf"\b{re.escape(retired_tok)}\b", masked):
                failures.append(f"[RETIRED UI TOKEN FW-26] {rel} references retired '{retired_tok}'")

    skip_generated = {"ui_mdi.cpp", "lunar_albedo_lut.cpp"}
    for path in list((ROOT / "include").glob("ui_*.h")) + list((ROOT / "components" / "latter_ui").glob("*.cpp")):
        if path.name in skip_generated:
            continue
        rel = path.relative_to(ROOT).as_posix()
        masked = strip_cpp_strings_and_comments_cached(path)
        if RETIRED_SCALE_CALL_RE.search(masked):
            failures.append(f"[UI SCALING D-087] {rel} calls retired scale_*() helper — use dp_px()/dp_f()/SafeFrame")
        for retired_scale_tok in ("kMaxContentColW", "SCREEN_R"):
            if re.search(rf"\b{retired_scale_tok}\b", masked):
                failures.append(f"[UI SCALING D-087] {rel} references retired '{retired_scale_tok}'")
        for retired_color_tok in (
            "theme_secondary",
            "kChromeCustomSecondary",
            "kChromeBackLabel",
            "apply_custom_rgb_harmony",
            "apply_custom_rgb_harmony_slots",
        ):
            if re.search(rf"\b{retired_color_tok}\b", masked):
                failures.append(f"[UI COLOR TOKENS D-124] {rel} references retired '{retired_color_tok}'")
        for retired_tok in RETIRED_UI_TOKENS:
            if re.search(rf"\b{re.escape(retired_tok)}\b", masked):
                failures.append(f"[RETIRED UI TOKEN FW-26] {rel} references retired '{retired_tok}'")
        if UINT32_PTR_ALIAS_RE.search(masked):
            failures.append(
                f"[STRICT ALIASING FW-14] {rel} uses reinterpret_cast<...uint32_t*> on framebuffer "
                "(use 4-byte std::memcpy)"
            )
        if path.name in LOW_LEVEL_GFX_FILES:
            continue
        clean = strip_cpp_comments_cached(path)
        if RAW_IT_DRAW_RE.search(clean) or re.search(r"(?<![\w.>])it\.draw_pixel_at\s*\(", clean):
            failures.append(f"[FAST PRIMITIVES] {rel} calls raw ESPHome it.* drawing primitive outside ui_gfx.cpp")


def _check_gui_yaml_and_fast_primitives(gui_uncommented: str, failures: list[str]) -> None:
    if not re.search(r"(?m)^\s*auto_clear_enabled:\s*false\b", gui_uncommented):
        failures.append("[FRAME BASE] modules/gui.yaml must set auto_clear_enabled: false")
    if "render_esphome_display_frame(" not in gui_uncommented:
        failures.append("[DISPLAY PIPELINE] modules/gui.yaml must call render_esphome_display_frame(")
    disp_bridge, pipeline = _read_display_pipeline(gui_uncommented)
    if (
        "dirty_band()" not in pipeline
        or ".begin_frame(" not in pipeline
        or "frame_base_begin()" not in pipeline
        or "render_system_takeovers(" not in pipeline
        or "touch_engine()" not in pipeline
        or "mark_dirty_rect(" not in disp_bridge
        or "mark_mipi_dsi_dirty_rect(" not in disp_bridge
    ):
        failures.append(
            "[DIRTY BAND / COMPOSITOR] Display pipeline (gui.yaml + ui_esphome_display.h + ui_compositor.cpp) "
            "must wire dirty_band().begin_frame, frame_base_begin(), render_system_takeovers, touch_engine(), "
            "and DispBufferAccessor::mark_dirty_rect / mark_mipi_dsi_dirty_rect"
        )
    if "Color(8, 8, 8)" in disp_bridge:
        failures.append("[DIRTY BAND] ui_esphome_display.h must not use retired Color(8, 8, 8) pixel-poke latch")
    if not (ROOT / "components" / "latter_ui" / "touch_engine.cpp").is_file():
        failures.append("[TOUCH ENGINE] components/latter_ui/touch_engine.cpp missing")

    _check_ui_source_primitives(failures)
    if RAW_IT_DRAW_RE.search(gui_uncommented):
        failures.append("[FAST PRIMITIVES] modules/gui.yaml calls raw ESPHome it.* primitive")


def _check_takeover_and_touch_tokens(gui_uncommented: str, failures: list[str]) -> None:
    takeover_cpp = ROOT / "components" / "latter_ui" / "overlay_takeover.cpp"
    if not takeover_cpp.is_file():
        failures.append("[TAKEOVER ORDER] components/latter_ui/overlay_takeover.cpp missing")
    else:
        tclean = strip_cpp_comments(takeover_cpp.read_text(encoding="utf-8"))
        fn_idx = tclean.find("render_system_takeovers")
        fn_body = tclean[fn_idx:] if fn_idx >= 0 else tclean
        m_alarm = re.search(r"alarm_ringing|render_alert_ringing_overlay", fn_body)
        m_va = re.search(r"va_active|should_va_takeover_preempt|render_voice_assistant_overlay", fn_body)
        if fn_idx < 0 or not m_alarm or not m_va or m_alarm.start() >= m_va.start():
            failures.append(
                "[TAKEOVER ORDER] overlay_takeover.cpp must evaluate/render alarm/timer/find_my "
                "takeover strictly before voice assistant takeover"
            )
        tmasked = strip_cpp_strings_and_comments(takeover_cpp.read_text(encoding="utf-8"))
        _check_header_standard("components/latter_ui/overlay_takeover.cpp", tmasked, failures)

    metrics_h = _read_opt(ROOT / "include" / "ui_panel_metrics.h")
    hit_h = _read_opt(ROOT / "include" / "ui_hit_table.h")
    types_h = _read_opt(ROOT / "include" / "ui_types.h")
    layout_h = _read_opt(ROOT / "include" / "ui_layout.h")
    color_h = _read_opt(ROOT / "include" / "ui_color.h")
    touch_h = _read_opt(ROOT / "include" / "ui_touch_engine.h")
    touch_cpps = "\n".join(p.read_text(encoding="utf-8") for p in sorted((ROOT / "components" / "latter_ui").glob("touch_*.cpp")))

    if "mm_to_px_for(" not in (metrics_h + hit_h) or "mm_to_px(" not in (types_h + layout_h):
        failures.append("[TOUCH MM] Millimetre conversion helpers (mm_to_px_for / mm_to_px) missing in UI headers")
    if "allow_tap(" not in (hit_h + touch_h + touch_cpps) or "TOUCH_DEBOUNCE_" not in (hit_h + touch_h + touch_cpps):
        failures.append("[TOUCH DEBOUNCE] touch_router().allow_tap(..., TOUCH_DEBOUNCE_*) missing in touch engine")
    _, render_pipeline = _read_display_pipeline(gui_uncommented)
    if "can_go_home(" not in render_pipeline or "can_go_home(" not in (layout_h + touch_cpps):
        failures.append("[HOME PREDICATE] Shared can_go_home() predicate must gate both display pipeline and touch_*.cpp")
    failures.extend(
        f"[UI COLOR TOKENS] {tok} missing from include/ui_color.h"
        for tok in ("kChromeShadow", "kChromeHomePill", "kChromeTrack", "kChromeCardBorder", "kPalSilver", "kPalSlate", "kChromeGlassTint")
        if tok not in (color_h + types_h)
    )


def _read_opt(path: Path) -> str:
    return path.read_text(encoding="utf-8") if path.is_file() else ""


def _check_header_standard(rel: str, pclean: str, failures: list[str]) -> None:
    for _fn, arg_str in _iter_balanced_calls(pclean, r"\b(render_page_header)"):
        if "font_small" not in arg_str:
            failures.append(f"[UI HEADER STANDARD] {rel} calls render_page_header() without font_small (D-070)")


def _check_single_page_file(page_cpp: Path, family: str, failures: list[str]) -> str:
    rel = page_cpp.relative_to(ROOT).as_posix()
    raw = page_cpp.read_text(encoding="utf-8")
    nocomment = strip_cpp_comments(raw)
    failures.extend(
        f"[BACK BUTTON Y] {rel} calls render_back_button without back_y"
        for m_back in re.finditer(r"render_back_button\s*\(([^;]+)\)", nocomment)
        if "back_y" not in m_back.group(1) and "kBackLabelY" not in m_back.group(1)
    )

    pclean = strip_cpp_strings_and_comments(raw)
    if "render_in_app_mode_bar_track(" in pclean:
        failures.append(f"[UI MODE BAR] {rel} calls render_in_app_mode_bar_track() directly — use ui::mode_bar()")
    _check_header_standard(rel, pclean, failures)
    if re.search(r"\bmix_color_q8\s*\(\s*kChromeGlassTint\b", pclean):
        failures.append(f"[UI GLASS DISCIPLINE] {rel} hand-mixes kChromeGlassTint — use ui::chrome_card_bg_on()/off()")
    if re.search(r"\bui::pill_button\s*\(|\brender_modern_card\s*\(", pclean):
        failures.append(f"[UI GLASS DISCIPLINE] {rel} calls retired ui::pill_button() or render_modern_card()")

    for _fn, arg_str in _iter_balanced_calls(pclean, r"\b(render_card_box)"):
        parts = _split_top_level_args(arg_str)
        if len(parts) > CARD_BOX_RAD_ARG_IDX and re.fullmatch(
            r"(?:dp_px\s*\(\s*)?(?:10|12|14|15|16)\s*\)?", parts[CARD_BOX_RAD_ARG_IDX]
        ):
            failures.append(
                f"[UI RADIUS TOKENS] {rel} passes magic radius '{parts[CARD_BOX_RAD_ARG_IDX]}' to render_card_box()"
            )
    for fn_name, arg_str in _iter_balanced_calls(pclean, BTN_WIDGET_PAT):
        if "font_micro" in arg_str:
            failures.append(f"[UI NO MICRO BUTTONS] {rel} passes font_micro to interactive {fn_name}()")
    if family in CHROME_TOKEN_FAMILIES and re.search(r"\b(?:Ui)?Color\s*\(\s*\d+\s*,", pclean):
        failures.append(f"[UI CHROME TOKENS] {rel} contains raw Color(r, g, b) chrome literal (D-070)")
    return pclean


def _check_pages_d070_d072(failures: list[str]) -> None:
    family_blobs: dict[str, list[str]] = {}
    ui_dir = ROOT / "components" / "latter_ui"
    for page_cpp in sorted(ui_dir.glob("page_*.cpp")):
        if page_cpp.name == "page_router.cpp":
            continue
        fam = _page_family(page_cpp.name)
        pclean = _check_single_page_file(page_cpp, fam, failures)
        family_blobs.setdefault(fam, []).append(pclean)

    for fam in sorted(MODE_BAR_FAMILIES):
        combined = "\n".join(family_blobs.get(fam, ()))
        if "ui::mode_bar(" not in combined:
            failures.append(f"[UI MODE BAR] page_{fam} family must render bottom mode bar via ui::mode_bar() (D-070)")
    for fam in sorted(LIST_SLOT5_FAMILIES):
        combined = "\n".join(family_blobs.get(fam, ()))
        if "list_card_w" not in combined or "slot5_h" not in combined:
            failures.append(f"[UI LIST STANDARD] page_{fam} family must size 1-line lists via list_card_w & slot5_h")


def _check_contrast_fonts_and_ui_doc(gui_uncommented: str, failures: list[str]) -> None:
    yaml_palette = {
        m.group(1): m.group(2)
        for m in re.finditer(r'-\s*id:\s*([A-Za-z0-9_]+)\s*\n\s*hex:\s*"([0-9A-Fa-f]{6})"', gui_uncommented)
    }
    extra_yaml_colors = sorted(cid for cid in yaml_palette if cid != "theme_primary")
    if extra_yaml_colors:
        failures.append(
            f"[UI COLOR TOKENS D-124] modules/gui.yaml must declare only 'theme_primary' under color: (found {extra_yaml_colors})"
        )
    color_h = _read_opt(ROOT / "include" / "ui_color.h")
    cpp_palette = {
        m.group(1): m.group(2)
        for m in re.finditer(
            r"inline\s+constexpr\s+UiColor\s+(kPal[A-Za-z0-9_]+)\s*\{\s*0x([0-9A-Fa-f]{6})U?\s*\}",
            color_h,
        )
    }
    bg_hex = cpp_palette.get("kPalBg", "000000")
    theme_pri_hex = yaml_palette.get("theme_primary")
    if not theme_pri_hex:
        failures.append("[TEXT CONTRAST] Missing palette color 'theme_primary' in modules/gui.yaml")
    else:
        ratio = _wcag_contrast(theme_pri_hex, bg_hex)
        if ratio < MIN_CONTRAST_RATIO:
            failures.append(f"[TEXT CONTRAST] theme_primary (#{theme_pri_hex}) on #{bg_hex} has contrast {ratio:.2f}:1 (< 4.5:1)")
    for cid in ("kPalWhite", "kPalSilver", "kPalSlate", "kPalGold", "kPalWarmGold", "kPalOrange", "kPalRed", "kPalGreen"):
        chex = cpp_palette.get(cid)
        if not chex:
            failures.append(f"[TEXT CONTRAST] Missing static palette token '{cid}' in include/ui_color.h")
            continue
        ratio = _wcag_contrast(chex, bg_hex)
        if ratio < MIN_CONTRAST_RATIO:
            failures.append(f"[TEXT CONTRAST] {cid} (#{chex}) on #{bg_hex} has contrast {ratio:.2f}:1 (< 4.5:1)")

    board_metrics = _collect_board_font_metrics(failures)
    _verify_ui_design_doc_table(board_metrics, failures)


def _device_yaml_for_board(board_stem: str) -> Path | None:
    needle = f"boards/{board_stem}.yaml"
    for dev in sorted((ROOT / "devices").glob("*.yaml")):
        if needle in dev.read_text(encoding="utf-8"):
            return dev
    return None


def _collect_board_font_metrics(failures: list[str]) -> dict[str, dict[str, int]]:
    board_metrics: dict[str, dict[str, int]] = {}
    auto_font_fn = _load_python_auto_font_fn(failures)
    if auto_font_fn is None:
        return board_metrics
    for bf in sorted((ROOT / "boards").glob("*.yaml")):
        btxt = bf.read_text(encoding="utf-8")
        bflags = parse_latter_core_flags(btxt)
        if not all(k in bflags for k in ("LATTER_PANEL_PPI", "LATTER_SCREEN_W", "LATTER_SCREEN_H")):
            continue
        w_px = int(bflags["LATTER_SCREEN_W"])
        h_px = int(bflags["LATTER_SCREEN_H"])
        ppi = int(bflags["LATTER_PANEL_PPI"])
        is_rnd = int(bflags.get("LATTER_ROUND_DISPLAY", "0")) != 0
        is_wear = int(bflags.get("LATTER_IS_WEARABLE", "0")) != 0
        default_rect_cr = WEARABLE_DEFAULT_CORNER_R if is_wear else RECT_DEFAULT_CORNER_R
        eff_cr = int(bflags["LATTER_CORNER_R"]) if "LATTER_CORNER_R" in bflags else (w_px // 2 if is_rnd else default_rect_cr)
        sizes = auto_font_fn(
            w_px,
            h_px,
            ppi,
            view_scale_pct=int(bflags.get("LATTER_VIEW_SCALE_PCT", "0")),
            is_stationary=int(bflags.get("LATTER_IS_STATIONARY", "0")) != 0,
            is_round=is_rnd,
        )
        f_small = int(sizes["font_small"])
        f_micro = int(sizes["font_micro"])
        if f_small * 25.4 / ppi < MIN_SMALL_FONT_MM:
            failures.append(f"[FONT MM] {bf.name}: font_small={f_small}px at {ppi} PPI < 2.0 mm")
        if f_micro * 25.4 / ppi < MIN_MICRO_FONT_MM:
            failures.append(f"[FONT MM] {bf.name}: font_micro={f_micro}px at {ppi} PPI < 1.65 mm")
        board_metrics[bf.stem] = {"w": w_px, "h": h_px, "ppi": ppi, "cr": eff_cr, "small": f_small, "micro": f_micro}
    return board_metrics


def _verify_ui_design_doc_table(board_metrics: dict[str, dict[str, int]], failures: list[str]) -> None:
    ui_doc = ROOT / "docs" / "device-ui-design.md"
    if not ui_doc.is_file():
        return
    doc_txt = ui_doc.read_text(encoding="utf-8")
    m_boards = re.search(r"(?m)^\|\s*Board file\s*\|(.+)$", doc_txt)
    m_res = re.search(r"(?m)^\|\s*Resolution\s*\|(.+)$", doc_txt)
    m_ppis = re.search(r"(?m)^\|\s*`LATTER_PANEL_PPI`\s*\|(.+)$", doc_txt)
    m_crs = re.search(r"(?m)^\|\s*`LATTER_CORNER_R`\s*\|(.+)$", doc_txt)
    m_fonts = re.search(r"(?m)^\|\s*`font_small`\s*/\s*`font_micro`\s*\|(.+)$", doc_txt)
    if not (m_boards and m_res and m_ppis and m_crs and m_fonts):
        failures.append("[DEVICE UI DOC] docs/device-ui-design.md missing Section 6 Per-board adaptation table rows")
        return
    b_cols = [c.strip().strip("`") for c in m_boards.group(1).strip().rstrip("|").split("|")]
    r_cols = [c.strip() for c in m_res.group(1).strip().rstrip("|").split("|")]
    p_cols = [c.strip() for c in m_ppis.group(1).strip().rstrip("|").split("|")]
    cr_cols = [c.strip() for c in m_crs.group(1).strip().rstrip("|").split("|")]
    f_cols = [c.strip() for c in m_fonts.group(1).strip().rstrip("|").split("|")]
    for idx, bname in enumerate(b_cols):
        bm = board_metrics.get(bname)
        if not bm or idx >= min(len(r_cols), len(p_cols), len(cr_cols), len(f_cols)):
            failures.append(f"[DEVICE UI DOC] Table column mismatch for board '{bname}'")
            continue
        m_doc_cr = re.match(r"^(\d+)\b", cr_cols[idx])
        doc_cr = m_doc_cr.group(1) if m_doc_cr else cr_cols[idx]
        want = (f"{bm['w']} \u00d7 {bm['h']}", str(bm["ppi"]), str(bm["cr"]), f"{bm['small']} / {bm['micro']}")
        got = (r_cols[idx], p_cols[idx], doc_cr, f_cols[idx])
        if got != want:
            failures.append(f"[DEVICE UI DOC] docs/device-ui-design.md out of sync with {bname}: {got} != {want}")


def _load_python_auto_font_fn(failures: list[str]) -> Callable[..., dict[str, int]] | None:
    init_py = ROOT / "components" / "latter_core" / "__init__.py"
    if not init_py.is_file():
        failures.append("[FONT PARITY] components/latter_core/__init__.py missing")
        return None
    tree = ast.parse(init_py.read_text(encoding="utf-8"), filename="components/latter_core/__init__.py")
    fn_node = next(
        (n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "compute_auto_font_sizes"),
        None,
    )
    if fn_node is None:
        failures.append("[FONT PARITY] compute_auto_font_sizes() missing in components/latter_core/__init__.py")
        return None
    mod = ast.Module(body=[fn_node], type_ignores=[])
    ast.fix_missing_locations(mod)
    ns: dict[str, object] = {}
    exec(compile(mod, str(init_py), "exec"), ns)  # noqa: S102, RUF100
    fn = ns.get("compute_auto_font_sizes")
    if not callable(fn):
        failures.append("[FONT PARITY] extracted compute_auto_font_sizes is not callable")
        return None
    return fn


def _check_single_source_auto_fonts(failures: list[str]) -> None:
    init_py = ROOT / "components" / "latter_core" / "__init__.py"
    scale_h = ROOT / "include" / "ui_scale.h"
    init_txt = _read_opt(init_py)
    scale_txt = strip_cpp_comments(_read_opt(scale_h))
    if "latter_board_config.h" not in init_txt or "LATTER_FONT_HOME_WEATHER" not in init_txt:
        failures.append(
            "[FONT PARITY] components/latter_core/__init__.py must emit latter_board_config.h with LATTER_FONT_* macros"
        )
    if "latter_board_config.h" not in scale_txt or "LATTER_FONT_HOME_WEATHER" not in scale_txt:
        failures.append(
            "[FONT PARITY] include/ui_scale.h must consume single-source LATTER_FONT_* macros from latter_board_config.h"
        )
    if "kComputedAutoFontsCheck" not in scale_txt or "static_assert" not in scale_txt:
        failures.append(
            "[FONT PARITY] include/ui_scale.h must static_assert single-source LATTER_FONT_* macros against compute_auto_font_sizes()"
        )


def _check_board_auto_font_parity(
    auto_font_fn: Callable[..., dict[str, int]],
    failures: list[str],
) -> None:
    gui_yaml_path = ROOT / "modules" / "gui.yaml"
    gui_uncommented = strip_yaml_comments(gui_yaml_path.read_text(encoding="utf-8")) if gui_yaml_path.is_file() else ""
    for sub_key, fn_key in FONT_SUB_MAP:
        if f"${{{sub_key}}}" in gui_uncommented:
            failures.append(f"[FONT PARITY] modules/gui.yaml still references legacy '${{{sub_key}}}'")
        m_font = re.search(rf"-\s+file:[^\n]*\n\s+id:\s*{re.escape(fn_key)}\s*\n\s+size:\s*(\S+)", gui_uncommented)
        if not m_font:
            failures.append(f"[FONT PARITY] modules/gui.yaml missing font block or size for '{fn_key}'")
        elif m_font.group(1) != "1":
            failures.append(f"[FONT PARITY] modules/gui.yaml font '{fn_key}' must use size: 1 (got '{m_font.group(1)}')")
    for bf in sorted((ROOT / "boards").glob("*.yaml")):
        bflags = parse_latter_core_flags(bf.read_text(encoding="utf-8"))
        if not all(k in bflags for k in ("LATTER_PANEL_PPI", "LATTER_SCREEN_W", "LATTER_SCREEN_H")):
            continue
        dev = _device_yaml_for_board(bf.stem)
        bsubs = extract_substitutions(collect_yaml_include_chain(dev) if dev else [bf])
        for sub_key, _fn_key in FONT_SUB_MAP:
            if sub_key in bsubs:
                failures.append(f"[FONT PARITY] {bf.name}: remove manual '{sub_key}' substitution (use size: 1 auto-fonts)")
        want = auto_font_fn(
            int(bflags["LATTER_SCREEN_W"]),
            int(bflags["LATTER_SCREEN_H"]),
            int(bflags["LATTER_PANEL_PPI"]),
            view_scale_pct=int(bflags.get("LATTER_VIEW_SCALE_PCT", "0")),
            is_stationary=int(bflags.get("LATTER_IS_STATIONARY", "0")) != 0,
            is_round=int(bflags.get("LATTER_ROUND_DISPLAY", "0")) != 0,
        )
        for _sub_key, fn_key in FONT_SUB_MAP:
            if fn_key not in want or want[fn_key] <= 0:
                failures.append(f"[FONT PARITY] {bf.name}: compute_auto_font_sizes() invalid '{fn_key}'")


def _check_auto_font_python_parity(failures: list[str]) -> None:
    auto_font_fn = _load_python_auto_font_fn(failures)
    if auto_font_fn is None:
        return
    _check_board_auto_font_parity(auto_font_fn, failures)
    _check_single_source_auto_fonts(failures)


RAW_NUMERIC_PAGE_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:gui_page|current_gui_page|start_screen_page)\s*[!=]=\s*\d+\b"
)


def _check_app_registry_entries(failures: list[str]) -> None:
    common_h = ROOT / "include" / "state" / "state_common.h"
    mod_h = ROOT / "include" / "ui_app_module.h"
    router_cpp = ROOT / "components" / "latter_ui" / "page_router.cpp"
    if not mod_h.is_file():
        failures.append("[APP REGISTRY D-101] include/ui_app_module.h missing")
        return
    if not router_cpp.is_file():
        failures.append("[APP REGISTRY D-101] components/latter_ui/page_router.cpp missing")
        return
    common_clean = strip_cpp_comments(_read_opt(common_h))
    m_ns = re.search(r"\bnamespace\s+PageId\s*\{([^}]+)\}", common_clean)
    page_names = re.findall(r"\bstatic\s+constexpr\s+int\s+([A-Z0-9_]+)\s*=\s*\d+\s*;", m_ns.group(1)) if m_ns else []
    mod_clean = strip_cpp_comments(mod_h.read_text(encoding="utf-8"))
    router_clean = strip_cpp_comments(router_cpp.read_text(encoding="utf-8"))
    if "class IApp" not in mod_clean:
        failures.append("[APP REGISTRY D-101] include/ui_app_module.h missing class IApp")
        return
    if "kAppModules" not in router_clean:
        failures.append("[APP REGISTRY D-101] components/latter_ui/page_router.cpp missing kAppModules")
        return
    failures.extend(
        f"[APP REGISTRY D-101] components/latter_ui/page_router.cpp missing module entry for PageId::{pname}"
        for pname in page_names
        if f"PageId::{pname}" not in router_clean
    )


def _check_app_registry_and_page_ids(failures: list[str]) -> None:
    _check_app_registry_entries(failures)
    scan_paths = (
        sorted((ROOT / "include" / "state").glob("*.h"))
        + sorted((ROOT / "include").glob("ui_*.h"))
        + sorted((ROOT / "components" / "latter_core").glob("*.cpp"))
        + sorted((ROOT / "components" / "latter_ui").glob("*.cpp"))
    )
    for path in scan_paths:
        rel = path.relative_to(ROOT).as_posix()
        masked = strip_cpp_strings_and_comments(path.read_text(encoding="utf-8"))
        m_num = RAW_NUMERIC_PAGE_RE.search(masked)
        if m_num:
            failures.append(
                f"[PAGE ID LITERAL D-101] {rel} uses raw numeric page check {m_num.group(0)!r} (use PageId::*)"
            )
    tile_grid_cpp = ROOT / "components" / "latter_ui" / "ui_tile_grid.cpp"
    if tile_grid_cpp.is_file():
        tg_clean = strip_cpp_strings_and_comments(tile_grid_cpp.read_text(encoding="utf-8"))
        if "render_home_indicator_bar(" in tg_clean:
            failures.append(
                "[HOME PILL OWNER D-101] components/latter_ui/ui_tile_grid.cpp must not call "
                "render_home_indicator_bar() (owned solely by ui_compositor.cpp)"
            )


PCT_VSTACK_RE = re.compile(
    r"\b(?:SCREEN_H|avail_h|hero_h|scrim_h)\s*\*\s*\d+\s*\)\s*/\s*100\b"
)
COMPACT_FONT_RE = re.compile(r"SizeClass::Compact[^\n;]*\bfont_")
_PCT_VSTACK_EXEMPT = frozenset({
    "clock_faces.cpp",
    "page_music.cpp",
})


def _check_layout_and_font_discipline(failures: list[str]) -> None:
    ui_dir = ROOT / "components" / "latter_ui"
    scan_paths = (
        sorted(ui_dir.glob("page_*.cpp"))
        + sorted(ui_dir.glob("overlay_*.cpp"))
        + [ui_dir / "clock_faces.cpp", ui_dir / "ui_widgets.cpp"]
    )
    matched_exempt: set[str] = set()
    for path in scan_paths:
        if not path.is_file():
            continue
        name = path.name
        rel = path.relative_to(ROOT).as_posix()
        masked = strip_cpp_strings_and_comments(path.read_text(encoding="utf-8"))
        m_font = COMPACT_FONT_RE.search(masked)
        if m_font:
            failures.append(
                f"[UI FONT AUTO-FIT D-132] {rel} downgrades a font via SizeClass::Compact "
                f"({m_font.group(0)!r}); use ui::pick_fitting_font() or measured width"
            )
        m_pct = PCT_VSTACK_RE.search(masked)
        if name in _PCT_VSTACK_EXEMPT:
            if m_pct:
                matched_exempt.add(name)
            continue
        if name.startswith("overlay_va_"):
            continue
        if m_pct:
            failures.append(
                f"[UI NO PCT VSTACK D-132] {rel} uses raw percentage vertical split "
                f"({m_pct.group(0)!r}); use ContentBand + solve_vstack()"
            )
    stale_exempt = sorted(_PCT_VSTACK_EXEMPT - matched_exempt)
    if stale_exempt:
        failures.append(
            f"[UI NO PCT VSTACK PC-18] _PCT_VSTACK_EXEMPT contains stale entries with 0 matches: {stale_exempt}"
        )


_SUBSET_FONT_HOST_MAP: Final[tuple[tuple[str, str], ...]] = (
    ("font_time", "kHostSubsetFontTime"),
    ("font_chrono_time", "kHostSubsetFontChronoTime"),
    ("font_games_title", "kHostSubsetFontGamesTitle"),
    ("font_ambient_time", "kHostSubsetFontAmbientTime"),
    ("font_ambient_date", "kHostSubsetFontAmbientDate"),
    ("font_home_weather", "kHostSubsetFontHomeWeather"),
)
_DIRECT_DISP_UPDATE_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:disp\s*->\s*update|id\s*\(\s*disp1\s*\)\s*\.\s*update)\s*\("
)
_DIRECT_DISP_UPDATE_ALLOW: Final[frozenset[str]] = frozenset(
    {"include/ui_esphome_display.h", "include/esphome_bridge.h"}
)
_GUI_PAGE_ASSIGN_RE: Final[re.Pattern[str]] = re.compile(r"\bgui_page\s*=(?!=)")


def _decode_cpp_utf8_literals(expr: str) -> str:
    raw_bytes = bytearray()
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', expr):
        s = m.group(1)
        i = 0
        while i < len(s):
            if s[i] == "\\" and i + 3 < len(s) and s[i + 1] == "x":
                raw_bytes.append(int(s[i + 2 : i + 4], 16))
                i += 4
            elif s[i] == "\\" and i + 1 < len(s):
                raw_bytes.extend(s[i + 1].encode("utf-8"))
                i += 2
            else:
                raw_bytes.extend(s[i].encode("utf-8"))
                i += 1
    return raw_bytes.decode("utf-8")


def _check_subset_font_host_parity(gui_uncommented: str, failures: list[str]) -> None:
    harness_h = ROOT / "tests" / "host" / "test_harness.h"
    if not harness_h.is_file():
        failures.append("[SUBSET FONT HOST PARITY] tests/host/test_harness.h missing")
        return
    harness_txt = strip_cpp_comments(harness_h.read_text(encoding="utf-8"))
    for font_id, const_name in _SUBSET_FONT_HOST_MAP:
        m_yaml = re.search(
            rf"id:\s*{re.escape(font_id)}\s*\n(?:\s+\w+:\s*[^\n]+\n)*?\s+glyphs:\s*\n\s*-\s*'((?:[^']|'')*)'",
            gui_uncommented,
        )
        m_cpp = re.search(rf"\b{re.escape(const_name)}\s*=\s*([^;]+);", harness_txt)
        if not m_yaml:
            failures.append(f"[SUBSET FONT HOST PARITY] modules/gui.yaml missing glyphs list for '{font_id}'")
            continue
        if not m_cpp:
            failures.append(f"[SUBSET FONT HOST PARITY] tests/host/test_harness.h missing '{const_name}'")
            continue
        yaml_glyphs = m_yaml.group(1).replace("''", "'")
        cpp_glyphs = _decode_cpp_utf8_literals(m_cpp.group(1))
        if yaml_glyphs != cpp_glyphs:
            failures.append(
                f"[SUBSET FONT HOST PARITY] {font_id} glyphs mismatch between modules/gui.yaml and {const_name}"
            )


def _check_leave_active_app_guard(failures: list[str]) -> None:
    ui_dir = ROOT / "components" / "latter_ui"
    for path in sorted(ui_dir.glob("touch_dispatch_*.cpp")):
        if path.name == "touch_dispatch_nav.cpp":
            continue
        rel = path.relative_to(ROOT).as_posix()
        lines = strip_cpp_strings_and_comments(path.read_text(encoding="utf-8")).splitlines()
        for idx, line in enumerate(lines):
            if _GUI_PAGE_ASSIGN_RE.search(line):
                window = "\n".join(lines[max(0, idx - 6) : idx + 1])
                if "leave_active_app(" not in window:
                    failures.append(
                        f"[LEAVE ACTIVE APP GUARD] {rel}:{idx + 1} mutates gui_page without preceding leave_active_app()"
                    )


def _check_no_direct_disp_update(failures: list[str]) -> None:
    cpp_paths = (
        sorted((ROOT / "include").glob("*.h"))
        + sorted((ROOT / "include" / "state").glob("*.h"))
        + sorted((ROOT / "components" / "latter_core").glob("*.cpp"))
        + sorted((ROOT / "components" / "latter_ui").glob("*.cpp"))
    )
    for path in cpp_paths:
        rel = path.relative_to(ROOT).as_posix()
        if rel in _DIRECT_DISP_UPDATE_ALLOW:
            continue
        clean = strip_cpp_strings_and_comments(path.read_text(encoding="utf-8"))
        if _DIRECT_DISP_UPDATE_RE.search(clean):
            failures.append(
                f"[NO DIRECT DISP UPDATE] {rel} calls disp->update() / id(disp1).update() directly "
                "(use request_display_update() / DisplayUpdateScheduler)"
            )
    for yml in sorted((ROOT / "modules").glob("*.yaml")):
        rel = yml.relative_to(ROOT).as_posix()
        clean_y = strip_yaml_comments(yml.read_text(encoding="utf-8"))
        if _DIRECT_DISP_UPDATE_RE.search(clean_y):
            failures.append(
                f"[NO DIRECT DISP UPDATE] {rel} calls disp->update() / id(disp1).update() directly "
                "(use request_display_update() / DisplayUpdateScheduler)"
            )


_EVICTABLE_CACHE_ACQUIRE_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:acquire_particle_engine|acquire_lyrics_wrap_cache|"
    r"acquire_ss_field_buf|acquire_ss_aurora_cols|acquire_ss_bilinear_rows)\s*\("
)
_EVICTING_BACKDROP_CALL_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:blit_or_bake_sky_base|render_weather_motion_wallpaper|"
    r"render_static_day_night_sky_base|render_neutral_day_night_sky_base|"
    r"render_album_art_canvas(?:_view)?|render_lyrics_art_backdrop(?:_view)?|"
    r"render_page_wallpaper_base(?:_view)?)\s*\("
)
_WEATHER_PRE_SKY_ACQUIRE_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:acquire_particle_engine|ensure_cumulus_sprite|ensure_cirrus_sprite)\s*\("
)


def _check_psram_eviction_order(failures: list[str]) -> None:
    ui_dir = ROOT / "components" / "latter_ui"
    wx_path = ui_dir / "weather_sky_fx.cpp"
    if wx_path.is_file():
        wx_clean = strip_cpp_strings_and_comments_cached(wx_path)
        if re.search(r"\bLATTER_CHIP_P4\b", wx_clean):
            failures.append(
                "[CAPABILITY TRAIT] components/latter_ui/weather_sky_fx.cpp branches PSRAM budgeting "
                "on LATTER_CHIP_P4 (use LATTER_PSRAM_MB < 16)"
            )
        m_fn = re.search(r"\bvoid\s+render_weather_motion_wallpaper\s*\(", wx_clean)
        if m_fn:
            body_tail = wx_clean[m_fn.start() :]
            end_m = re.search(r"(?m)^}\s*$", body_tail)
            fn_body = body_tail[: end_m.start()] if end_m else body_tail
            m_sky = re.search(r"\bblit_or_bake_sky_base\s*\(", fn_body)
            m_acq = _WEATHER_PRE_SKY_ACQUIRE_RE.search(fn_body)
            if m_sky and m_acq and m_acq.start() < m_sky.start():
                failures.append(
                    "[PSRAM EVICT ORDER] components/latter_ui/weather_sky_fx.cpp acquires an evictable "
                    "PSRAM cache pointer before blit_or_bake_sky_base() inside render_weather_motion_wallpaper()"
                )

    skip = {"ui_gfx.cpp", "ui_gfx_text_art.cpp", "ui_mdi.cpp", "lunar_albedo_lut.cpp"}
    for path in sorted(ui_dir.glob("*.cpp")):
        if path.name in skip:
            continue
        clean = strip_cpp_strings_and_comments_cached(path)
        rel = path.relative_to(ROOT).as_posix()
        for block in re.split(r"(?m)^}\s*$", clean):
            m_acq = _EVICTABLE_CACHE_ACQUIRE_RE.search(block)
            if not m_acq:
                continue
            backdrop_matches = list(_EVICTING_BACKDROP_CALL_RE.finditer(block))
            if backdrop_matches and backdrop_matches[-1].start() > m_acq.start():
                failures.append(
                    f"[PSRAM EVICT ORDER] {rel} acquires an evictable PSRAM cache pointer "
                    f"({m_acq.group(0).rstrip('(')}) before eviction-capable backdrop call "
                    f"({backdrop_matches[-1].group(0).rstrip('(')})"
                )


def _check_post_wave8_invariants(failures: list[str]) -> None:
    prod_cpp_paths = (
        sorted((ROOT / "include").glob("*.h"))
        + sorted((ROOT / "include" / "state").glob("*.h"))
        + sorted((ROOT / "components" / "latter_core").glob("*.cpp"))
        + sorted((ROOT / "components" / "latter_ui").glob("*.cpp"))
    )
    skip_gen = {"ui_mdi.cpp", "lunar_albedo_lut.cpp"}
    for path in prod_cpp_paths:
        if path.name in skip_gen:
            continue
        rel = path.relative_to(ROOT).as_posix()
        masked = strip_cpp_strings_and_comments_cached(path)
        if path.name != "state_nav.h" and DIRECT_QA_CLOSE_RE.search(masked):
            failures.append(
                f"[QUICK ACTIONS CLEAR FW-13] {rel} assigns quick_actions_open = false directly "
                "(call rs.nav.clear_quick_actions())"
            )
        for fn_name, arg_str in _iter_balanced_calls(masked, r"\b(tile_grid_(?:cols|rows)_for)"):
            if len(_split_top_level_args(arg_str)) < 6:
                failures.append(
                    f"[TILE GRID DIMS FW-12] {rel} calls {fn_name}() with fewer than 6 args "
                    "(use effective_tile_grid_cols()/rows())"
                )
    for yml in sorted((ROOT / "modules").glob("*.yaml")):
        rel = yml.relative_to(ROOT).as_posix()
        clean_y = strip_yaml_comments(yml.read_text(encoding="utf-8"))
        if DIRECT_QA_CLOSE_RE.search(clean_y):
            failures.append(
                f"[QUICK ACTIONS CLEAR FW-13] {rel} assigns quick_actions_open = false directly "
                "(call rs.nav.clear_quick_actions())"
            )

    audio_pipe = strip_yaml_comments(_read_opt(ROOT / "modules" / "audio_pipeline.yaml"))
    runtime_cpp = _read_opt(ROOT / "components" / "latter_core" / "latter_runtime.cpp")
    defined_sfx = sorted({int(m.group(1)) for m in re.finditer(r"\bid:\s*sound_sfx_(\d+)\b", audio_pipe)})
    if not defined_sfx:
        failures.append("[GAME SFX PC-04] No sound_sfx_<N> entries found in modules/audio_pipeline.yaml")
        return
    if '"audio-file://sound_sfx_"' not in runtime_cpp or f"<= {max(defined_sfx)}" not in runtime_cpp:
        failures.append(
            f"[GAME SFX PC-04] components/latter_core/latter_runtime.cpp missing audio-file://sound_sfx_ dispatch or <= {max(defined_sfx)} bound"
        )
    game_src = "\n".join(
        strip_cpp_strings_and_comments_cached(ROOT / "components" / "latter_ui" / fn)
        for fn in ("games_imu.cpp", "games_touch.cpp")
        if (ROOT / "components" / "latter_ui" / fn).is_file()
    )
    used_sfx: set[int] = set()
    for m_rhs in re.finditer(r"\bpending_game_sfx\s*\(\s*\)\s*(?<![=!<>])=(?!=)\s*([^;]+);", game_src):
        rhs = m_rhs.group(1)
        val_expr = rhs.split("?", 1)[1] if "?" in rhs else rhs
        used_sfx.update(int(n) for n in re.findall(r"\b(\d+)\b", val_expr))
    missing_refs = sorted(set(defined_sfx) - used_sfx)
    if missing_refs:
        failures.append(
            f"[GAME SFX PC-04] modules/audio_pipeline.yaml defines unused sound_sfx_* IDs: {missing_refs}"
        )
    undefined_refs = sorted(used_sfx - set(defined_sfx))
    if undefined_refs:
        failures.append(
            f"[GAME SFX PC-04] game code emits undefined sound_sfx_* IDs: {undefined_refs}"
        )


def verify_device_ui_and_accessibility(failures: list[str]) -> None:
    """Enforce Device UI compositing, fast primitives, D-070/D-072/D-073/D-101/D-132 tokens, contrast, and mm sizing."""
    gui_yaml_path = ROOT / "modules" / "gui.yaml"
    if not gui_yaml_path.is_file():
        failures.append("[GUI] modules/gui.yaml missing")
        return
    gui_uncommented = strip_yaml_comments(gui_yaml_path.read_text(encoding="utf-8"))
    _check_gui_yaml_and_fast_primitives(gui_uncommented, failures)
    _check_takeover_and_touch_tokens(gui_uncommented, failures)
    _check_pages_d070_d072(failures)
    _check_app_registry_and_page_ids(failures)
    _check_layout_and_font_discipline(failures)
    _check_contrast_fonts_and_ui_doc(gui_uncommented, failures)
    _check_auto_font_python_parity(failures)
    _check_subset_font_host_parity(gui_uncommented, failures)
    _check_leave_active_app_guard(failures)
    _check_no_direct_disp_update(failures)
    _check_psram_eviction_order(failures)
    _check_post_wave8_invariants(failures)
