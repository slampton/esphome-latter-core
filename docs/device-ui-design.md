# Device UI design guide

This guide is the standard for the on-device GUI: the universal GUI shell in [`modules/gui.yaml`](../modules/gui.yaml), the compiled `latter_ui` component in [`components/latter_ui/`](../components/latter_ui/) (`ui_gfx.cpp`, `ui_gfx_text_art.cpp`, `ui_mdi.cpp`, `hit_table.cpp`, `ui_widgets.cpp`, `ui_widgets_icons_chrome.cpp`, `ui_tile_grid.cpp`, `ui_compositor.cpp`, `touch_engine.cpp`, `touch_dispatch_*.cpp`, and the 14 cohesive `page_*.cpp` translation units), and the C++20 UI headers in [`include/`](../include/) (host-compilable `ui_*.h` headers plus the `ui_esphome_display.h` display bridge). Read it before changing the device UI. [Porting hardware](porting-hardware.md) explains how to add a board and defers to this guide for visual, touch and rendering rules. Latter Studio, the admin panel in Home Assistant, has its own guide in the `ha-latter` repository (`docs/studio-design.md`).

Each rule is marked:

- **Enforced: `[TAG]`**: a latter-verify check fails the build when the rule is broken.
- **Documented only**: nothing checks it yet.

The [decision log](#10-decision-log) records the standing decisions behind this guide. Changing one needs a new entry and the project maintainer's approval.

---

## 0. Principles

1. **Traits, not names.** UI code branches on capability flags (`LATTER_ROUND_DISPLAY`, `LATTER_IS_WEARABLE`, `LATTER_HAS_IMU`, `LATTER_PANEL_IPS`, screen size), never on a product or board name (D-001). **Enforced: `[TRAITS NOT NAMES]`**, **`[TERMINOLOGY]`**.
2. **One canonical path.** Every role (a header, a back affordance, a pager, a toggle, a modal, a hit-test, a motion, a debounce) has one implementation, in `ui_types.h`, `ui_gfx.h`, `ui_layout.h`, or `ui_widgets.h` (`components/latter_ui/`). A page that needs something new adds it there and reuses it.
3. **Geometry is single-source.** Interactive widgets register their exact rendered bounds into `FrameHitTable` (`ui_hit_table.h`) as they draw or share `UiLayout` anchors, and touch thresholds are millimetres (D-002, D-011, D-031, D-032).
4. **Isotropic dp grid & SafeFrame.** Layout values derive from isotropic logical `dp_px()`/`dp_f()`, `SafeFrame` (`safe_span(y)` / `band_safe_span()` / `max_content_w()`), `SizeClass` (`Compact` / `Regular` / `Expanded`), and `canvas_px()`/`canvas_f()` for 466 px circular art (D-031, D-087).
5. **Unknown renders as unknown.** A value the device hasn't received shows `—` (`kUnknownGlyph`), never a demo default. **Enforced: `[UNKNOWN GLYPH INVARIANT]`**.
6. **Fast, row-major and scissor-clipped by band.** Every pixel goes through the `fast_*` primitives in row-major order, every frame paints its background once, and localized updates both scissor-clip row loops to the active `[y0, y1]` span and flush `2px`-aligned full-width horizontal bands via `DirtyBandTracker` while keeping `FrameHitTable` registrations full-screen (D-004, D-005, D-031, D-037).

## 1. Tokens

### 1.1 Color palette

Palette colors are single-source `constexpr UiColor` tokens (`kPal*`) in [`include/ui_color.h`](../include/ui_color.h), exposed on `UiFrameContext` as `col_*` fields. Only `theme_primary` is declared as a runtime-mutable ESPHome `color:` ID in [`modules/gui.yaml`](../modules/gui.yaml) (D-124). The palette is a muted "steel and silver" set that doesn't bloom on AMOLED. Contrast is against black (`col_bg` / `kPalBg`).

| ID | Hex | Role | Contrast |
| :--- | :--- | :--- | :--- |
| `theme_primary` | `6B8E9E` | Single user-themable accent: active state, running timers, Music progress bar, mode-bar capsule. Declared in `modules/gui.yaml`. | 6.0:1 |
| `col_silver` (`kPalSilver`) | `C0C0C0` | Bright neutral silver: feedback in the sub-header, switcher captions, active subtitles, horology silver | 11.5:1 |
| `col_bg` (`kPalBg`) | `000000` | Frame base for every page | — |
| `col_black` (`kPalBlack`) | `000000` | Text on light surfaces | — |
| `col_white` (`kPalWhite`) | `FFFFFF` | Primary text and icons | 21:1 |
| `col_slate` (`kPalSlate`) | `9E9E9E` | Secondary text, back labels, empty states | 7.8:1 |
| `col_gray` (`kPalGray`) | `616161` | Disabled text only | 3.4:1 |
| `col_dark_gray` (`kPalDarkGray`) | `212121` | Card fills, tracks, inactive surfaces | 1.3:1 |
| `col_gold` (`kPalGold`) | `C59B27` | Highlights, paused timers, the Offline pill | 8.1:1 |
| `col_warm_gold` (`kPalWarmGold`) | `A88424` | Sun and celestial art on dark/black surfaces; daytime live-sky Sun & Home weather use `kChromeDayGold` (`#FFC63A`) with automatic IPS chroma compensation (`D-091`). | 6.0:1 |
| `col_orange` (`kPalOrange`) | `B85C24` | Urgent small text (a countdown under 10 s) | 4.6:1 |
| `col_red`, `col_green` (`kPalRed`, `kPalGreen`) | `E06A5E`, `529668` | Status and semantic colors calibrated for `>= 4.5:1` contrast on dark/glass | 5.6–6.1:1 |
| `col_cyan`, `col_magenta` (`kPalCyan`, `kPalMagenta`) | `456E8A`, `8E4A7D` | Category colors for large text, fills and icons | 3.0–3.9:1 |
| `col_solaris_gold`, `col_accent_cyan` | `FFDC1E`, `1EC8E6` | Motion-only accents for the voice overlay and kinetic visuals (D-021) | 15.5:1, 10.5:1 |

- **Small text contrast.** Text in `font_small` or `font_micro` is at least 4.5:1 on its background; the colors below that are for large text (`font_date` and up), fills and icons. Disabled controls may use `col_gray`. **Enforced: `[TEXT CONTRAST]`** (D-019, D-124).
- **Accent color presets.** `LatterUiBridge::apply_theme_preset` in [`components/latter_ui/latter_ui_bridge.cpp`](../components/latter_ui/latter_ui_bridge.cpp) writes `theme_primary` (the sole mutable YAML `color:` ID) from the synced `accent_color` preference: Steel Blue (default, `6B8E9E`), Blue (`456E8A`), Green (`427453`), Pink (`A87884`), or Custom (a color-wheel pick via `rgb24_to_ui_color` / `apply_custom_rgb_slot`).
- **Chrome colors** are named constants in `ui_color.h` (re-exported via `ui_types.h`), never literals (D-021, D-032, D-037, D-070, D-124): `kChromeShadow`, `kChromeHomePill`, `kChromeTrack`, `kChromeTrackBorder`, `kChromeBarTrack`, `kChromeCardBorder`, `kChromePipInactive`, `kChromeGlassTint` (`GlassVariant::Clear`), `kChromeModalBg` (`GlassVariant::ReadableDark`), `kChromeGlassSheen`, plus semantic chrome accents (`kChromeLightFill`, `kChromeCoverFill`, `kChromeFanFill`, `kChromeFanAccent`, `kChromeTeleIce`, `kChromeKelvinWarm`/`Neutral`/`Cool`, `kChromeDegSilver`, `kChromeDayGold`, `kChromeNightBlue`, `kChromeNightGlow`, `kChromeGridBg`, `kChromeDwellTrack`, `kChromePauseGlyph`). Non-game/non-sky UI files (`page_cameras.cpp`, `page_area_hub.cpp`, `page_home_hub.cpp`, `page_calendar.cpp`, `page_music.cpp`, `page_time.cpp`, `page_system.cpp`, `page_remote.cpp`, `page_pinned.cpp`) must contain zero raw `Color(r, g, b)` literals. **Enforced: `[UI COLOR TOKENS]`**, **`[UI CHROME TOKENS]`**.

### 1.2 Typography

Every font is a Google font fetched at build time: Roboto, plus Orbitron 700 for game titles. [`modules/gui.yaml`](../modules/gui.yaml) declares `size: 1`, and `components/latter_core/__init__.py` (`compute_auto_font_sizes()`, mirrored 1:1 in `include/ui_scale.h`) derives all 10 font pixel sizes deterministically from `(W, H, PPI, view_scale, stationary)` with zero per-board `font_*_size` substitutions.

| ID | Weight | Glyphs | Pocket (`466R`) | Mobile (`480`) | Wrist (`410×502`) | Remote (`320×480`) | Desk (`720`) | Use |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `font_ambient_time` | 400 | digits, `:-—` | 111 | 132 | 118 | 92 | 198 | Ambient Clock screensaver digits |
| `font_time` | 400 | digits, `:.-°%—` | 76 | 89 | 78 | 80 | 135 | Home & app clock, big numbers |
| `font_chrono_time` | 400 | digits, `sAMP°%—` | 38 | 45 | 44 | 34 | 53 | Secondary clocks, countdowns |
| `font_ambient_date` | 400 | ASCII letters, digits, `, —` | 41 | 48 | 43 | 31 | 61 | Ambient Clock screensaver date |
| `font_home_weather` | 400 | weather ASCII + `°•—…` | 33 | 39 | 38 | 30 | 51 | Home & Live Weather hero readout |
| `font_date` | 400 | Latin-1 + Latin Extended-A subset | 28 | 33 | 32 | 27 | 43 | Titles, large labels |
| `font_btn_bold` | 700 | same as `font_date` | 25 | 29 | 29 | 22 | 35 | Buttons, keypad |
| `font_small` | 400 | same | 21 | 25 | 25 | 19 | 29 | Body text, headers, list rows |
| `font_micro` | 400 | same | 18 | 21 | 21 | 13 | 19 | Captions, top-corner battery readout, compact calendar/camera metadata |
| `font_games_title` | Orbitron 700 | caps, digits, `:.-•!` | 38 | 45 | 44 | 34 | 53 | Game titles |

- **Minimum sizes** (D-019, amended by D-087): `font_small` at least 2.0 mm and `font_micro` at least 1.65 mm at the board's PPI (size in px × 25.4 ÷ PPI). **Enforced: `[FONT MM]`**.
- **Text from Home Assistant passes through the glyph helpers** before drawing: `sanitize_utf8_for_font` (probing `font.find_glyph()` across UTF-8 codepoints with ASCII punctuation fallback when a glyph is absent) and `fit_text_to_width_font` (O(log N) UTF-8 codepoint-boundary binary search by measured pixel width) in `ui_gfx.h`, and `wrap_text_lines` in `ui_widgets.h` (D-082). *Documented only.*
- **Headers** (D-025, D-060, D-070): `render_page_header(it, cx, title, font_small)` draws an UPPERCASE title in `font_small` and `UiColor::WHITE` (`col_white`) at `layout().hdr_y` with a `1 px` `kChromeShadow` drop shadow (the sole documented carve-out is the Orbitron `"GAMES"` arcade title in `page_games.cpp`). `render_sub_header()` draws the line below it at `layout().sub_hdr_y`, always `font_small`: action feedback in `col_silver`, otherwise a context line in `col_slate` or `col_white`. Multi-item selectors (`Cameras -> Single`, `Home Hub` Thermostat/Vacuum) use `ui::header_pager_bar()` (`[‹]` circle + bare shadowed title + `[›]` circle, zero glass behind the title). **Enforced: `[UI HEADER STANDARD]`**.

### 1.3 Spacing and layout anchors

There is no spacing scale. Spacing lives in `UiLayout` ([`ui_layout.h`](../include/ui_layout.h)), backed by `compute_panel_layout()` / `SafeFrame` / `dp_px()` / `SizeClass` (`Compact`, `Regular`, `Expanded`), one struct of named anchors reached through `latter_ui::layout()`. Values below show Pocket (466 × 466 round) / adaptive derivation.

| Anchor | Pocket (466R) | Adaptive derivation | Notes |
| :--- | :--- | :--- | :--- |
| `hdr_y` | 48 | `dp_px()` + top `SafeFrame` bezel clearance | Page header |
| `sub_hdr_y` | 76 | `hdr_y` + `dp_px()` vertical rhythm | Sub-header / feedback line |
| `back_y` | 426 | Bottom-anchored via `SafeFrame` & `dp_px()` | Back label (`kBackLabelY` in `ui_layout.h`) |
| `home_bar_y` | 434 | Bottom-anchored via `SafeFrame` & `dp_px()` | Home pill (`kHomeBarY`) |
| `dock_y` | 359 | Bottom-anchored above `home_bar_y` | Home dock icon centers |
| `app_dock_y` | 369 | Bottom-anchored above `home_bar_y` | In-app mode bar centers |
| `dock_pips_y`, `app_dock_pips_y` | 404, 408 | Below dock / mode bar via `dp_px()` | Scrollbar / pips row |
| `dock_r` | 27 | Dynamic solver across 4–6 slots & `SizeClass` | Dock icon radius |
| `list_card_w` | 276 | `SafeFrame::safe_span()` capped by `max_content_w(460)` | Standard list card width |
| `slot5_y(i)` / `list_row_y(i)` / `peer_list_row_y(i)` | 5-slot & viewport-solved rows | `dp_px()` + `min_row_hit_px()` floor | Standard list rows (hit-tested via `FrameHitTable`) |
| `home_*_y` | date 52, clock 116, weather 174 | Ink-height vertical rhythm via `SafeFrame` & `dp_px()` (`D-092`) | Home screen zones |
| `home_activity_cy_for_rows()`, `home_activity_h_for_rows()` | centered between the weather line and the dock | bottom-anchored at `dock_y − dock_r − home_activity_dock_gap()` (3 mm), 1 or 2 rows based on available `avail_h` | Adaptive Home activity card (D-028, D-045, D-087) |
| `battery_cx/y`, `celestial_x/y/r` | — | Corner-safe battery + 2D bezel/Date/Time celestial orb solver (`D-092`) | Corner-safe indicators |

UiLayout also holds shared page anchors (steppers, mode-bar slot geometry) and the touch constants in [1.6](#16-touch-constants), while interactive widgets register their exact rendered hit bounds directly into `FrameHitTable`. **Rule:** a spacing value used by more than one page, or by both drawing and touch, goes into `UiLayout`. *Documented only.*

### 1.4 Radii

| Radius | Value | Source | Use |
| :--- | :--- | :--- | :--- |
| Panel corner (`LATTER_CORNER_R`) | `W/2` round, 116 wearable, 20 other rectangular (Mobile overrides to 76) | Derived in `ui_types.h` from `LATTER_ROUND_DISPLAY` and `LATTER_IS_WEARABLE`; a board can override it | Bezel / alert border |
| Standard card (`kRadiusCardPx()`) | `dp_px(12)` (`12` on `1.0×` `266 PPI`, `17` on Desk) | `ui_types.h` / `radius_card_for()` | Settings/config rows, list rows, toggles, sliders, 2×3 tiles, vertical action-sheet / quick-reply rows, segmented control outer frame |
| Compact key / tile (`kRadiusKeyPx()`) | `dp_px(10)` (`10` on `1.0×` `266 PPI`, `14` on Desk) | `ui_types.h` / `radius_key_for()` | Calculator keys, PIN keypad keys, dense calendar day capsules & board tiles |
| Full stadium action pill | `h / 2` | `ui::action_pill*` (`ui_widgets.h`) | Standalone or horizontal-row primary/secondary action buttons only (Start, Stop, Play, Answer, Dismiss, Talk, Listen, Unlock, Save) |
| Circle icon button | `r` | `ui::icon_circle_button` / `render_glass_circle` | Round icon triggers (`‹`, `›`, `+`, `-`, Power, Home, Mute, Transport) |
| Mode-bar track | `dock_r + dp_px(3)` | `ui::mode_bar` (`ui_widgets_icons_chrome.cpp`) | Connected 1–9 tab stadium mode bar across all 7 mode-bar apps |

**Enforced: `[UI RADIUS TOKENS]`** (forbids hardcoded magic radii `10/12/14/15/16` in `render_card_box` calls across `page_*.cpp`). **Content column cap (D-060, D-070, D-087):** card stacks, action-pill rows, sliders, and tile grids cap centered content width at `SafeFrame::max_content_w(460)` (`dp_px(460)`, e.g. `460 px` on Pocket / `637 px` on Desk) via `compute_uniform_stack_w_for()` / `action_pill_row()` (exempting wide Calendar Week/Month grids and full-bleed Video/Games).

### 1.5 Motion

One motion system (D-015): every UI transition is time-based and eases out cubic over **`kMotionMs` = 210 ms** (`ease_out_cubic`, `ui_types.h`).

| Motion | Implementation |
| :--- | :--- |
| Home dock page slide, mode-bar capsule glide | `DockSlideAnimator` (`ui_layout.h`): `home_dock_anim()` on page 1 (flushed inside `[dock_dirty_band_y0(), SCREEN_H - 1]`), `mode_bar_anim()` on pages 2, 5, 6, 9, 10, 12, and 13 |
| Clamped boundary rubber-band bounce | `EdgeBounceState` (`ui_touch_recognizer.h`): `edge_bounce()` (`135 ms` `1.35 mm` `kEdgeBouncePeakMm` parabolic pull-and-return on Home Dock page 0 / last page and all clamped vertical menus/lists) |
| List and carousel page transitions (System, Music, Tools, Pinned and Games launchers) | `start_menu_scroll()` starts the tween (`menu_scroll_start_ms`); renderers read `menu_scroll_shift(span)`; `gui.yaml` requests animation frames while `menu_scroll_active` |

Frame pacing:

| Cadence | Value | Source |
| :--- | :--- | :--- |
| Animation frame (`schedule_anim_disp_update`) | 18 ms on the ESP32-P4, 26 ms on the ESP32-S3; 1 Hz `disp1` poller paused while continuous animation owns frame cadence (`sync_disp_poller_for_anim`) | `DisplayUpdateScheduler` & `FrameCadenceController` (`ui_compositor.h` / `ui_compositor.cpp`) |
| Tools and games physics loop | 20 ms tick, at most one frame per 40 ms (`min_gap = 36 ms`, or `54 ms` on S3 while `mww` runs); self-stops after 2 idle ticks and wakes via 250 ms cadence poll | `FrameCadenceController` (`ui_compositor.cpp`), `LatterUiBridge` (`latter_ui_bridge.h`), `min_interactive_frame_gap_ms` |
| Ambient visuals (screensavers, weather, voice) | 20 ms watchdog tick + post-flush timer arming (`DisplayUpdateScheduler`) across weather, Clock Live Weather, and all animated screensavers; fast weather & Clock Live Weather pace at `34 ms` (~29.4 FPS 1:2 locked to 59.2 Hz MIPI-DSI scanout, `54 ms` speaker audio) on ESP32-P4 MIPI-DSI, `42 ms` (~23.8 FPS, `64 ms` speaker audio) on ESP32-P4 SPI, and `42 ms` idle / `52 ms` (~19.2 FPS, `20 ms` post-QSPI quiet window) with passive `micro_wake_word` / `74 ms` speaker audio (`32 ms` post-QSPI quiet window) on ESP32-S3 QSPI; calm upper-sky band (`kCalmSkyFrameGapMs`) and alerts pace at `120 ms` | `ambient_frame_gap_for` (`ui_types.h`), `FrameCadenceController::ambient_step_ready` (`ui_cadence.h`), `DisplayUpdateScheduler` (`ui_esphome_display.h`) |

### 1.6 Touch constants

Every gesture threshold in `TouchGestureEngine` ([`ui_touch_engine.h`](../include/ui_touch_engine.h) / [`ui_touch_recognizer.h`](../include/ui_touch_recognizer.h) / `touch_engine.cpp` & `touch_dispatch_*.cpp` in [`components/latter_ui/`](../components/latter_ui/)) comes from a millimetre constant in `UiLayout` / `ui_panel_metrics.h`, converted with `mm_to_px(mm) = mm × LATTER_PANEL_PPI / 25.4` (D-011, D-031, D-032, D-049, D-139). Exceeding `tap_max()` (`1.65 mm`) latches `tap_cancelled = true` (cancelling hold/repeat and preventing aborted out-and-back swipes from firing taps), while `on_touch_up` permits bounded monotonic same-button thumb-roll capture (`<= 3.80 mm`, `<= 360 ms`, `1.50 mm` empty-space release halo, `!swipe_committed`) on discrete non-slider controls (D-139). **Enforced: `[TOUCH MM]`**.

| `layout().` | mm | Use | Pocket (266) | Mobile (313) | Wrist (315) | Remote (165) | Desk (254) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `drag_start()` | 0.65 | Dedicated inspector horizontal slider drag starts | 7 px | 8 | 8 | 4 | 7 |
| `flick_min()` | 1.55 | Fast-flick minimum distance (`>= 38 mm/s` on release) & Blocks release flick | 16 | 19 | 19 | 10 | 16 |
| `tap_max()` | 1.65 | Strict tap slop ceiling (`> 1.65 mm` permanently latches `tap_cancelled`) | 17 | 20 | 20 | 11 | 17 |
| `axis_lock_px()` | 1.80 | `1.25:1` dominant-axis lock (`Horizontal` vs. `Vertical`) | 19 | 22 | 22 | 12 | 18 |
| `swipe_min()` | 2.35 | Unified live swipe commit (`on_touch_move`, 1 step per stroke) | 25 | 29 | 29 | 15 | 24 |
| `top_edge_zone_y()` | 5.2 | Pull-down Quick Actions starts here (from the top; round: y 54; mirror of `home_zone_y()`) | 54 | 64 | 64 | 34 | 52 |
| `home_zone_y()` | `max(5.2 mm, 52 dp)` capped below `app_dock_y + 4 dp` | Swipe-up home starts here (from the bottom; round: y 411) | 411 | 64 | 64 | 40 | 72 |
| `chin_guard_y()` | 2.7 | The home pill's chin (from the bottom; round: y 411) | 411 | 33 | 33 | 18 | 27 |
| `mode_bar_zone_top()` | `app_dock_y − dock_r − dp_px(14)` | Vertical list boundary above in-app mode bar | | | | | |
| `dock_hit_r()` | max(`dock_r` + 16, 3.6 mm) | Home dock icon hit radius (≥ 7 mm target) | 43 | 44 | 45 | 40 | 56 |

**Debounce** (`ui_hit_table.h` / `ui_touch_engine.h`, D-023, D-049). Taps debounce per widget target (`make_tap_target_key`) through `touch_router().allow_tap(now, TOUCH_DEBOUNCE_*, target_key)` (`15 ms` cross-target bounce guard so alternating buttons never swallow a rapid second tap). **Enforced: `[TOUCH DEBOUNCE]`**.

| Constant | ms | Use |
| :--- | :--- | :--- |
| `TOUCH_DEBOUNCE_RAPID` | 65 | Repeaters (volume, remote D-pad, steppers, calculator/PIN keys, chevrons) |
| `TOUCH_DEBOUNCE_BUTTON` | 110 | Same-target toggles, navigation buttons, and mode-bar slots |
| `TOUCH_DEBOUNCE_WAKE` | 150 | Settling after screen-off wake |
| `TOUCH_DEBOUNCE_DISMISS` | 160 | Dismissing an overlay |
| `TOUCH_DEBOUNCE_SCROLL` | 160 | Page transitions and chevrons |
| `TOUCH_GUARD_DISMISS` | 220 | Minimum delay after wake |
| `TOUCH_POST_SWIPE_LOCKOUT` | 150 | Ignore extra moves right after a committed swipe |

## 2. Components

Each component has one implementation. Use it; don't hand-draw the same role.

**Primitives** (`ui_gfx.h`): `fast_pixel`, `fast_hline`, `fast_vline`, `fill_rect_row_major`, `fast_rect_outline`, `fast_filled_circle`, `fast_circle`, `fast_line`, `fast_filled_triangle`, `fast_print` (supporting rotated `rotation != 0°` displays via `Rgb565Surface::fallback_print_fn`), `draw_glow_line`, `blit_rgb565_scanline`, `render_mdi_icon` (full 7,447-icon Material Design Icons `v7.4.47` 1:1 Bezier vector catalog in `ui_mdi.h` / `ui_mdi.cpp`, D-040). Anti-aliased shapes and dithered gradients (D-027): `fill_round_rect_aa` (rounded rectangle, stadium or circle, flat or vertical gradient), `stroke_round_rect_aa` (its border ring), `fast_filled_circle_aa`, `fast_circle_aa` (ring), `fast_hline_dither`, `fast_pixel_blend`. Adaptive 3-way neutral glass (D-029, D-030, D-037, D-040, D-041, D-082): `fill_round_rect_glass` honors `PersistedDevicePrefs::glass_style` (**`Auto`** default | **`Clear`** | **`Dark`**)—`Clear` blends the airy backdrop-invariant `GlassVariant::Clear` template (`kChromeGlassTint` frost-lifted with `kChromeHomePill`, `kGlassClearAlphaQ8 = 104`, `96..116/256` with zero PSRAM backdrop readback), `Dark` enforces `GlassVariant::ReadableDark` (`kChromeModalBg`, `>= 4.5:1` contrast), and `Auto` samples `sample_glass_backdrop()` to stay crisp `Clear` over dark backdrops while smoothly morphing toward `ReadableDark` (`>= 4.5:1` WCAG AA) over bright daytime skies, wallpapers, or album art—always preserving a permanent `1 px` top-lit `kChromeGlassSheen` specular rim (`110 -> 40` Q8; structural cards cap semantic borders to `15 %` interior wash and `25 %` rim tint, while interactive `ui::action_pill` CTAs use the calibrated 3-tier chromatic glass resolver `resolve_action_pill_glass`, D-127) and `1 px` `kChromeShadow` glyph shadows. Every rounded chrome shape (cards, pill buttons, glass circles and concentric rings via `inner_hole_r`, Home dock orbs, mode bar, scrub track, scrollbar, pips, home pill, Offline pill) draws through them, scissor-clipped to the active `[y0, y1]` dirty band. Frosted glass is reserved strictly for interactive buttons and tappable action cards—never underneath passive status readouts, temperature readings, or static captions, which render directly over the backdrop with a `1 px` `kChromeShadow` drop shadow (D-043, D-048). **Enforced: `[FAST PRIMITIVES]`** in `include/ui_*.h`, `components/latter_ui/*.cpp`, and `modules/gui.yaml` ([section 5](#5-rendering-pipeline)).

### Functional Component Taxonomy (D-070)

Pick the widget from the role — never hand-draw a one-off glass box or custom mode bar in a `page_*.cpp` file:

| UI Function | Canonical Widget (`ui_widgets.h`) | Corner Radius | Glass Surface | Font |
| :--- | :--- | :--- | :--- | :--- |
| Bottom mode switcher (1–9 tabs) | `ui::mode_bar(...)` | Stadium (`dock_r + dp_px(3)`) | Yes (`Clear`) | SDF icons |
| Page title header | `render_page_header(..., font_small)` | — | **No** (bare + shadow) | `font_small` |
| Multi-item header selector | `ui::header_pager_bar(...)` | `[‹]`/`[›]` circles | Circles only (**zero glass on title**) | `font_small` |
| Above-mode-bar context switcher (`Area`, `Music`, `Remote`) | `ui::context_switcher_row(...)` | — | **No** (bare + shadow) | `font_small` + `ui::inline_icon_px()` |
| Primary / secondary action CTA (standalone or horizontal row) | `ui::action_pill(...)` / `action_pill_centered(...)` / `action_pill_row(...)` | Full stadium (`h / 2`) | Yes (`Clear`) | `font_small` / `font_btn_bold` |
| Two-option mode switcher | `ui::segmented_toggle(...)` | `kRadiusCardPx()` outer | Yes (`Clear`) | `font_small` |
| Settings / config cycle row | `ui::setting_cycle_row(...)` | `kRadiusCardPx()` | Yes (`Clear`) | `font_small` |
| Boolean setting row | `ui::toggle_card_row(...)` | `kRadiusCardPx()` | Yes (`Clear`) | `font_small` |
| Horizontal slider row | `ui::slider_card_row(...)` | `kRadiusCardPx()` | Yes (`Clear`) | `font_small` |
| List / menu / quick-reply / action-sheet row | `ui::list_row(...)` | `kRadiusCardPx()` | Yes (`Clear`) (bare text if non-interactive) | `font_small` (`UiPanelLayout::list_card_w × slot5_h`, `slot5_stride` vertical rhythm, D-072) |
| 2×3 launcher grid tile (`Pinned`, `Tools`) | `ui::grid_tile(...)` | `kRadiusCardPx()` | Yes (`Clear`) | `font_small` |
| Round icon trigger (`‹`, `›`, `+`, `-`, Power, Mute) | `ui::icon_circle_button(...)` | Circle (`r`) | Yes (`Clear`) | SDF icon |
| Keypad / calculator / PIN key | `ui::keypad_button(...)` | `kRadiusKeyPx()` | Yes (`Clear`) | `font_btn_bold` / `font_small` |
| Empty state / passive status / System Info / PIN readout | `render_empty_state(...)` / `ui::shadow_print(...)` | — | **No** (bare + `1 px` shadow) | `font_small` / `font_date` |

**Enforced:** `[UI MODE BAR]`, `[UI HEADER STANDARD]`, `[UI GLASS DISCIPLINE]`, `[UI RADIUS TOKENS]`, `[UI NO MICRO BUTTONS]`, `[UI CHROME TOKENS]`, `[UI LIST STANDARD]`.

| Component | API | Geometry from | Use for |
| :--- | :--- | :--- | :--- |
| Page header | `render_page_header(it, cx, title, font_small)` | `UiLayout::hdr_y` | The UPPERCASE `UiColor::WHITE` title of every page with `1 px` `kChromeShadow` (`[UI HEADER STANDARD]`). |
| Header pager bar | `ui::header_pager_bar(it, cx, cy, title, font_small, ...)` | `UiLayout::hdr_y` | Multi-item top selector (`Cameras -> Single`, `Home Hub` Thermostat/Vacuum): `[‹]` circle + bare shadowed title + `[›]` circle (zero glass behind title text). |
| Context switcher row | `ui::context_switcher_row(it, cx, cy, max_span, mdi, label, font, font_em_px, ...)` | `compute_context_switcher_y()` | Single-source inline selector above the bottom mode bar across `Area Control` (`<area_icon>`), `Music` (`mdi:speaker` / `mdi:speaker-wireless`), and `Remote` (`mdi:power`): `ui::inline_icon_px()` leading icon + fitted label + AA shadowed `mdi:chevron-down` caret. |
| Sub-header | `render_sub_header(it, cx, text, font, color)` | `UiLayout::sub_hdr_y` | Action feedback (`col_silver`) or a context line (`col_slate`/`col_white`) |
| Empty state | `render_empty_state(it, cx, cy, text, font, text_c)` | Caller's row | Bare shadowed auto-wrapped status sentence (zero glass box, `D-043`/`D-048`/`D-070`). |
| Card box | `render_card_box(it, x0, y0, w, h, bg, border, r, variant, ref_text)` | Explicit screen-space bounds (`UiLayout` / `compute_uniform_stack_w_for`) | Low-level frosted-glass card primitive used by functional widgets (`kRadiusCardPx()` / `kRadiusKeyPx()`). Legacy `render_modern_card` is forbidden in `page_*.cpp` (`[UI GLASS DISCIPLINE]`). |
| Action pill | `ui::action_pill` / `ui::action_pill_centered` / `ui::action_pill_row` | Exact outer box (`[x0, x0 + w - 1]`) + `compute_action_pill_row` | Standalone or horizontal-row primary/secondary action buttons (`r = h / 2`). Legacy `ui::pill_button` is forbidden in `page_*.cpp` (`[UI GLASS DISCIPLINE]`). |
| Icon circle / ring | `ui::icon_circle_button`, `render_glass_circle`, `render_glass_ring` | Caller | Every round action, transport, zoom, remote D-pad ring (`inner_hole_r > 0`), and header `[‹]`/`[›]` pager button. |
| Glass card | `render_glass_card(it, x0, y0, w, h, r, tint, alpha_q8)` with `resolve_glass_fill()` | Caller, from `UiLayout` | Translucent frosted card over any backdrop (`GlassVariant::Clear`, `kGlassClearAlphaQ8 = 104`, canonical `ui::chrome_card_bg_on()`/`off()`). |
| Back label | `render_back_button(it, cx, font, layout().back_y, label, text = kPalSlate)` | `UiLayout::back_y` | Returning from a sub-page ([3.3](#33-return-paths)). `"Home"` draws the home pill. **Enforced: `[BACK BUTTON Y]`**. |
| Home pill | `render_home_indicator_bar(it, cx, layout().home_bar_y)` | `UiLayout::home_bar_y` | Top-level pages; drawn by `gui.yaml` after the page |
| Home dock | `get_home_dock_window_xs` (`compute_mode_bar_slot_xs`) + Home renderer; `home_dock_anim()` | `UiLayout::dock_y`, `dock_r` | Page 1 only: floating frosted-glass circular app icons, 4 per window, drawn via `ui::draw_route_icon` / `render_mdi_icon` (zero PSRAM readbacks). |
| In-app mode bar | `ui::mode_bar(...)` (wrapping `render_in_app_mode_bar_track`); `mode_bar_anim()` | `UiLayout::app_dock_y`, `dock_r`, `compute_mode_bar_slot_xs` | Single-source bottom mode switcher for all 7 mode-bar apps (`Area`, `Weather`, `Home Hub`, `Time`, `Calendar`, `Music`, `Cameras`). **Enforced: `[UI MODE BAR]`**. |
| Viewport scrollbar | `render_viewport_scrollbar(it, cx, y, total, start_idx, thumb, dim)` | `dock_pips_y` / `app_dock_pips_y` | Under the Home dock and a mode bar when there are more than 4 items (D-016) |
| Page pips | `render_dock_page_pips(it, cx, y, pages, active, c_active, c_inactive)` | Caller | Paged carousels: Games launcher, camera carousel (D-016) |
| Vertical chevrons | `render_vertical_page_pips(it, show_up, show_down, bg, active, bottom_limit_y)` | Right-edge column via `SafeFrame`, centered cleanly above `mode_bar_zone_top()` | Paged vertical lists across all apps (D-016, D-054, D-070) |
| Alert border | `render_bezel_alert_border(it, cx, cy, color)` | `SCREEN_MIN_R` / `LATTER_CORNER_R` | Ringing timer, alarm, Find My, or push notification takeover (D-007) |
| Battery indicator | `render_battery_indicator` (`page_home.cpp`) | `UiLayout::battery_cx/y` | Home (D-042 removes battery chrome from Clock) |
| Time readout | `render_time_readout(it, cx, text, font_time, color, y_pos)` (`ui_widgets.h`) | `dp_px(202)` default (`top_y + (avail_h * 27) / 100` on Timer Detail) | Big readout on timer and stopwatch pages |
| Analog horology | `ui::draw_aa_line`, `ui::draw_aa_tapered_hand`, `ui::render_analog_chapter_ring`, `ui::render_center_arbor_aa` | Caller | Sub-pixel SDF anti-aliased chapter rings, tapered watch hands, and center arbor |
| Home activity card | Home renderer + `resolve_home_activity_view()` | `UiLayout::home_activity_*` (`<= SafeFrame::max_content_w(460)`) | Adaptive Home front-deck card (`kRadiusCardPx()`, D-028, D-045, D-070) |
| Offline pill | `render_offline_pill(it, ctx)` | Top edge | Home Assistant disconnected for 8 s or more (D-026) |
| Settings & list rows | `ui::setting_cycle_row`, `ui::toggle_card_row`, `ui::slider_card_row`, `ui::list_row`, `ui::grid_tile` | `UiLayout` + `FrameHitTable` (`kRadiusCardPx()`) | Standardized settings, toggles, horizontal sliders, selectable list/sheet rows, and 2×3 launcher tiles (D-031, D-042, D-070) |
| Segmented, stepper & keypad | `ui::segmented_toggle`, `ui::stepper_row`, `ui::keypad_button` | `UiLayout` + `FrameHitTable` | 2-option segmented switchers, 4-column time/date steppers, and Calculator/PIN keys (`kRadiusKeyPx()`, D-070) |
| HSV color wheel | `ui::hsv_color_wheel` (`ui_widgets.h`) | `UiLayout` + `FrameHitTable` | Single LUT-backed custom color picker ring and Save action (D-031) |
| Modals & PIN pad | `ui::confirm_modal`, `ui::game_over_sheet`, `ui::pin_pad_modal` (`ui_widgets.h`) | `UiLayout` + `FrameHitTable` | Destructive confirmation sheets, bare-text game-over summaries + pill CTAs, and the 3×4 Security PIN keypad modal (D-031, D-070) |

**Icons** use one universal standard across the entire OS: **Material Design Icons (`@mdi/js v7.4.47`)** rasterized at 4× supersampled AA via `render_mdi_icon()` over the provider-agnostic `has_icon()` / `rasterize_icon()` dispatch seam (`ui_mdi.h` / `ui_mdi.cpp`, D-040, D-071, D-078), matching Latter Studio's `ROUTE_PREVIEW_ICONS` 1:1 with unified **solid silhouette weight** across all 63+ built-in routes, Home Dock, `Pinned`, `Tools`, all 7 in-app stadium mode bars, Home Activity Card, entity controls, Home Hub heroes, and Remote controls. All `ui::draw_icon_*` wrappers, `ui::route_icon_slug()`, and `ui::draw_route_icon()` in `ui_widgets.cpp` / `ui_widgets_icons_chrome.cpp` delegate to `render_mdi_icon()` with explicit container-derived sizes (`ui::dock_icon_r(dock_r)`, `ui::card_icon_r(card_h)`, `ui::hero_icon_r(hero_h)`, and `ui::inline_icon_px(font_em_px)` = `1.25×` paired font em-size with a `16 px` floor and zero fixed-pixel ceiling so MDI `24×24` viewBox padding leaves even wide/short icons like `mdi:garage` at or above Roboto cap height `"G"` across every geometry; zero internal double-scaling, D-051). Live entity states apply automatic **outline <-> solid state feedback** via `resolve_state_mdi_slug()` on Home Dock and `Pinned` entity shortcuts (Off -> `-outline` when a pair exists, On -> solid), `draw_icon_lightbulb(..., is_on)` on Area Control light cards, and `draw_icon_shield_home(..., !is_disarmed)` on the Home Hub Security Alarm hero (keeping in-app mode bars solid). Shortcuts optionally carry per-item `badge_style` (`glass` | `inverted` with luminance-aware dark/light glyph contrast via `inverted_badge_glyph_color()`) and `accent` (`default` | `primary` | `gold` | `green` | `red` | `orange` | custom `#RRGGBB` persisted in `HibernateSnapshot` v1) (`D-078`). `RouteId::APP_AREA` (`app:area`) resolves dynamically via `resolve_area_dock_icon(area_ctx_state())` to the active Home Assistant Area's configured `area_icon` (falling back to `"mdi:sofa"` when unassigned or unset), retiring the redundant floating roaming Area badge beside/below the Home battery readout (D-071).

**States.** Unknown values use `kUnknownGlyph` (`—`). Empty and loading cards use `render_empty_state`; status lines inside a page (for example "No updates available" under Update) stay plain sub-text.

**Adding shared controls.** Interactive multi-page controls live in [`ui_widgets.h`](../include/ui_widgets.h) and `ui_widgets*.cpp` / `ui_tile_grid.cpp` in [`components/latter_ui/`](../components/latter_ui/), registering their hit bounds into `frame_hits()` as they draw. Add any new multi-page widget there before introducing a page-local copy.

## 3. Navigation

### 3.1 Page map

`runtime_state().nav.gui_page` selects the page; `PageId` in `include/state/state_nav.h` names pages 0–13. Each page reads its sub-state from `runtime_state()`.

| Page | `PageId` | User-facing name | Sub-state |
| :--- | :--- | :--- | :--- |
| 0 | `CLOCK` | Clock | — (zero-chrome face from **Display: Clock Face**: Minimal Digital, Split-Flap, Hybrid Ring, Chronograph, Poster Stack, Nixie Tube, Word Clock, Live Weather) |
| 1 | `HOME` | Home | `home_subpage`: 0 dock, 2 Activity overlay |
| 2 | `MUSIC` | Music | `music.view`: 4-slot mode bar (`NOW_PLAYING`, `LIBRARY`, `TRACK`, plus `VOLUME` HUD popover; `SPEAKERS` reached via Now Playing speaker switcher, D-121) plus non-bar full-bleed `LYRICS` (reached via `Track -> Lyrics`, `music:lyrics`, or auto-open, with ambient swipe/tap-to-seek + bottom-right corner circular HUD menu button `MUSIC_LYRICS_HUD_BTN`, and tap-anywhere-outside-controls / 6 s timeout / Back HUD dismissal without an `X` toggle, D-126) + `music.drilldown`: `MusicDrilldown` (`NONE`, `LIB_LIST`, `SPEAKER_ACTIONS`, `TRACK_QUEUE`, `TRACK_ALBUM`, `TRACK_INFO`) + `music.takeover`: `MusicTakeover` (`NONE`, `SCRUB`, `ACTION_SHEET`, `VOLUME`); active mode-bar tab tap-to-dismiss; drawn by `render_music_page` (`page_music.cpp`, D-059, D-060, D-079, D-088, D-089, D-098, D-121, D-126) |
| 3 | `GAMES` | Games | `active_game`: 0 launcher, 1 Marbles (`IMU`, pure 3D tilt), 2 Archery (`IMU`), 3 Bricks (universal: IMU roll-tilt or non-IMU touch slider), 4 Blocks (`NO_IMU`), 5 Drop Four (`NO_IMU`) (D-081, D-136) |
| 4 | `SYSTEM` | Settings | `system_menu_mode`: 0 dashboard + Display, Interface, Audio, Power, Presence, System Info, Software Update menus |
| 5 | `WEATHER` | Sky & Weather | `sky_weather_subpage`: 0–3, switched by the mode bar |
| 6 | `AREA` | Area Control | `area_subpage`: 0 entity cards, 1 Area picker; categories switched by the bottom `ui::mode_bar` (rendered whenever `>= 1` category exists, snapping cleanly to a 1-slot centered capsule on single-category Areas); bottom Area switcher + telemetry bar stays anchored above `mode_bar_zone_top()` even on empty (`0`-category) Areas for zero vertical jump |
| 7 | `REMOTE` | Remote | `remote_subpage`: 0 remote, 1 control list (master power and up to 64 active devices); exempt from idle Return to Home (D-079); active sessions pin their resolved Area Remote Group across screen-off/standby BLE drift until exiting `PageId::REMOTE` or entering another Area with its own Remote Group |
| 8 | `TOOLS` | Tools | `tools_subpage`: `ToolsSubpage` (0 N-page launcher via `active_tools_launcher_page_count()`, 1 stopwatch, 2 dice, 3 flashlight, 4 calculator, 5 level, 6 coin flip) |
| 9 | `HOME_HUB` | Home Hub | `home_hub_tab()`: `HomeHubTab` 0–4 (`alarm` supporting 1–8 configured security alarm partitions with clean single-panel layout or `ui::header_pager_bar` + horizontal swipe + per-panel `caps`/PIN binding for 2–8 panels, `intercom` **Broadcast** with inline STT `Speak` + paginated Quick Phrases, `thermostat`, `entry` via `ui::ControlTileGrid` / action pills, `vacuum`), switched by the 4-slot conveyor mode bar strictly from synced `device_runtime_config.home_categories` (rendering passive empty states with zero placeholder tabs or controls before sync or when unassigned); drawn by `render_home_hub_page` (`page_home_hub.cpp`, D-046, D-048, D-066, D-073) |
| 10 | `TIME` | Time | `time_subpage`: `TimeSubpage` 0–3 (`Clock` + World Clocks, `Timers`, `Alarms`, `Stopwatch`), switched by the mode bar; drawn by `render_time_page` (D-042) |
| 11 | `PINNED` | Pinned | `pinned_menu_page`: `0 .. N-1` (`pinned_total_pages()`, adaptive `2×2`/`2×3`/`3×3`/`4×2`/`4×3` horizontal tile-grid pages, live 15-col `value_text` subtitles across all tile spans, `ShortcutKind::PAGE` subpage jumps with `< Back` return via `pinned_return_page`, read-only `none` sensor/status tiles, and `inspect` / long-press native entity inspector entry via `area_browse(mode="entity")` + `< Back` return, D-086); drawn by `render_pinned_page` (`page_pinned.cpp`, D-054, D-086) |
| 12 | `CALENDAR` | Calendar | `cal.subpage`: `CalendarSubpage` 0–3 (`Overview`, `Day`, `Week`, `Month`) + `cal.drilldown` (`Detail`, `+ Add Event`); drawn by `render_calendar_page` (`page_calendar.cpp`, D-058) |
| 13 | `CAMERAS` | Cameras | `cameras.tab`: `CamerasTab` 0–3 (`Grid` 2×2 live MJPEG honoring `camera_framing`, `Single` uncropped/fill live view + configurable auto-hiding HUD + doorbell intercom, `Carousel` auto-rotating live feed, optional 4th `Pinned` tab locked to a Studio-pinned camera via `kCamCapPinned = 0x40`); mode bar hidden when `cam_count <= 1`; exempt from idle Return to Home (staying active on stationary/docked devices and preserving exact view across mobile screen-off/wake); drawn by `render_cameras_page` (`page_cameras.cpp`, D-066, D-096, D-097) |

### 3.2 Home dock vs in-app mode bar

- **Home dock (Page 1):** floating circular shortcut orbs, four per window, paged by a horizontal swipe, with the viewport scrollbar when there are more than four items. The list comes from Protocol v1 `shortcuts.dock_items` (`collect_effective_dock_items`, up to 24 user items + `Settings` always last); `Pinned` (`app:pinned`) appears only when at least 1 pinned item is configured, `Cameras` (`app:cameras`) appears only when at least 1 camera is configured, and `Remote` (`app:remote` / `remote:devices`) appears only when a remote is configured (D-054, D-066).
- **In-app mode bar (pages 2, 5, 6, 9, 10, 12, 13):** a connected stadium-pill track at `app_dock_y`. Tap a slot or swipe sideways in the lower zone; the capsule glides. More than four modes adds conveyor chevrons and the scrollbar.
- Both use the 210 ms motion and the same slot geometry (D-003).

### 3.3 Return paths

| From | Return | How |
| :--- | :--- | :--- |
| A top-level page | Home (Page 1) | Swipe up from the home zone |
| A sub-page | Its parent (or Home / Pinned when deep-linked via shortcut) | "< Back" at `back_y` (`return_from_shortcut_origin`, D-054) |
| A game | The Games launcher (or Home / Pinned when deep-linked via shortcut) | "Exit" (`return_from_shortcut_origin`, D-054) |
| An edit | The page, without saving | "< Cancel" |

- **One go-home predicate** (D-022, D-043): `latter_ui::can_go_home()` (`ui_layout.h`) decides whether a page is top-level. `gui.yaml` draws the home pill as a visual swipe-up cue when it holds and Music isn't in its art-only view (`music_art_only()`); the down, move and release touch routers accept the swipe-up gesture whenever it holds (tapping the home pill never navigates Home). **Enforced: `[HOME PREDICATE]`**.
- **Back vocabulary** (D-017): "< Back", "Exit", "< Cancel", and "Home" (the pill). **Enforced: `[BACK BUTTON Y]`**.

### 3.4 Takeover priority

`latter_ui::render_system_takeovers(...)` ([`ui_compositor.h`](../include/ui_compositor.h)) owns all global takeovers in strict priority order before `gui.yaml` renders `gui_page` (D-031):

| Priority | Takeover | Condition |
| :--- | :--- | :--- |
| 1 | Firmware update | `ota_in_progress` |
| 2 | Hibernation countdown / shutdown | `is_hibernating` |
| 3 | Panel off (draws nothing, `frame_base_skip()`) | brightness off or `display_power_state == 2` |
| 4 | **Alarm / timer ringing, Find My** | `alarm_ringing`, `timer_ringing`, `find_my_active` |
| 5 | Voice assistant | `va_active` or a status text |
| 6 | Security PIN pad modal | `ui::pin_pad_state().open` |
| 7 | Notification / camera snapshot | `notif_active` (bounded 8-slot priority queue in `AlertBannerState`, deduplicated by `alert_id`, preempting non-critical active banners for `critical` alerts and displaying a compact `1 / N` header badge when `N >= 2`) |
| 8 | Shortcut confirmation modal | `shortcut_confirm_state().open` |
| 9 | **Quick Actions overlay** | `quick_actions_open` |
| 10 | Docked screensaver | `display_power_state == 1` |
| 11 | The page | `gui_page` |

After the page, `modules/gui.yaml` draws the chrome in order: the home pill and the Offline pill. Then, while a dock, mode-bar or list transition runs, it schedules the next animation frame. The alarm/timer takeover ranks above the voice assistant (D-006). *Documented only* (order is enforced inside `ui_compositor.h`).

**Takeover optical balance & OTA progress consistency:** Full-screen takeovers and confirmation modals (`OTA`, `Hibernation`, `Find My`, `Alarm Ringing`, `Timer Expired`, non-camera `Push Notification`, and `ui::confirm_modal`) have no bottom home pill or mode bar and therefore solve their vertical stacks inside `layout().takeover_band(has_header)` (which mirrors top header/bezel clearance symmetrically at the bottom) with `solve_vstack(..., kVStackOpticalTopPct)` (`47%` top / `53%` bottom slack split) so focal blocks sit optically poised slightly above geometric screen center rather than sagging low. Firmware update progress renders uniformly in `theme_primary` over `kChromeTrack` on every panel — 100 radial perimeter dashes on `LATTER_ROUND_DISPLAY` panels and an anti-aliased stadium progress bar solved inside the vertical stack on rectangular panels.

## 4. Gestures and hit-testing

- **Co-located hit registration and `UiLayout` geometry.** Interactive widgets register their exact rendered pixel bounds into `frame_hits()` (`FrameHitTable` in [`ui_hit_table.h`](../include/ui_hit_table.h), up to `kMaxRegions = 128` compact POD `HitRegion` entries tagged with `WidgetId` and `kHitTap` / `kHitHorizSlider` / `kHitVertSlider` / `kHitLongPress` / `kHitCircle`) as they draw, paired with `UiLayout` zone and gesture helpers (`dock_hit_r`, `home_zone_y`, `top_edge_zone_y`, `mode_bar_zone_top`, `swipe_min`, `flick_min`) (D-002, D-031, D-032).
- **Thresholds in millimetres** ([1.6](#16-touch-constants)). **Enforced: `[TOUCH MM]`**, and **`[TOUCH PPI INVARIANT]`** requires `display.ppi` (`LATTER_PANEL_PPI`) in every board file.
- **Home affordances.** Swipe up starting at or below `home_zone_y()`, at least `swipe_min()` and mostly vertical (D-043). The home pill at `home_bar_y` is a purely visual swipe-up cue and never triggers Home on tap; while it shows, the chin below `chin_guard_y()` suppresses in-app list taps.
- **Entity cards vs. swipe zones (Page 6, D-050).** Overview entity cards on `Area Control` (`AreaSubpage::OVERVIEW`) register zero horizontal sliders (`kHitHorizSlider` lives strictly inside dedicated inspectors): the left icon zone (`AREA_CARD_TOGGLE`) toggles On/Off (Open/Close), while the right body (`AREA_CARD_TAP`) on `light`, `cover`, and `fan` opens the generalized Entity Level & Color Inspector (`AreaSubpage::LIGHT_DETAIL`). Horizontal swipes anywhere on the canvas or bottom mode bar step categories (`sync_mode_bar_window`), and vertical swipes above `mode_bar_zone_top()` always page entity cards.
- **Standardized chrome widgets (`FrameHitTable`):** `WidgetId::BACK_BUTTON` (bottom navigation button registered by `render_back_button`) and `WidgetId::CHEVRON_UP` / `WidgetId::CHEVRON_DOWN` / `WidgetId::MODE_BAR_LEFT` / `WidgetId::MODE_BAR_RIGHT` (edge pagination targets).
- **Touch flow.** Capacitive touch bindings live in [`modules/gui.yaml`](../modules/gui.yaml). `TouchRouter` (`ui_hit_table.h`) forwards the first touch point to the compiled `TouchGestureEngine` (`touch_engine()` in [`ui_touch_engine.h`](../include/ui_touch_engine.h) / `touch_engine.cpp` & `touch_dispatch_*.cpp` in [`components/latter_ui/`](../components/latter_ui/), bound via `UiTouchRuntime`), which dispatches registered `FrameHitTable` regions and classifies taps, drags and swipes using `UiLayout` millimetre thresholds (D-031, D-032). A gesture is cancelled if the page context or active takeover changes between press and release.
- **Games** use IMU tilt on `LATTER_HAS_IMU=1` boards (touch-drag as a fallback) and touch steering on `LATTER_HAS_IMU=0` boards (D-009).

## 5. Rendering pipeline

### 5.1 Frame lifecycle (the `display:` lambda in `modules/gui.yaml`)

1. `FrameProfileScope` starts: waits for any P4 between-frame PPA clear and timestamps the frame; `dirty_band().begin_frame(...)` (`DirtyBandTracker` in [`ui_compositor.h`](../include/ui_compositor.h)) decides whether this poll is an unchanged idle skip (`is_idle_skip() == true`, keeping `frame_hits()` intact) or resolves the active `2px`-aligned horizontal scissor & flush band `[y0, y1]` and calls `frame_hits().clear()` (`[0, H − 1]` on page, subpage or takeover changes and active animations; localized even-to-odd row span on partial updates, clipping row loops in `ui_gfx` while `FrameHitTable` still registers full-screen interactive bounds).
2. **Watermark latch** on every panel (D-012, D-031): draw `(0, y0)` and `(W − 1, y1)` with `Color(8, 8, 8)`, then `col_bg`, latching full width `x = 0 .. W − 1` across the `2px`-aligned dirty band (`y0 & ~1` to `min(H − 1, y1 | 1)`). This preserves `MipiSpiBuffer`'s contiguous `stride == SCREEN_W` zero-copy DMA fast path while cutting pixel bus traffic 5–12× on localized updates. These four `it.draw_pixel_at` calls are the only raw primitive calls the GUI makes.
3. `bind_frame_buffer(disp1, it)` binds the software framebuffer for direct scanline writes; `frame_base_begin()` resets the base state.
4. `latter_ui::render_system_takeovers(...)` in priority order ([3.4](#34-takeover-priority)), each starting with `frame_base(it, col_bg)` (or `frame_base_skip()` when the panel is off).
5. The page. Pages other than Home and Music get `frame_base(it, col_bg)` (or `render_page_wallpaper_base` on System Settings, Sky & Weather, Area Control, Remote, Tools, Home Hub, Time, and Pinned) from `modules/gui.yaml`; Home paints its own base (the daytime sky or wallpaper), and Music claims the base with `frame_base_claim()` on full-screen art or falls back to `render_page_wallpaper_base` (configured wallpaper or solid `col_bg`) when **Music: Album Art Style** is `None`.
6. Chrome: home pill, Offline pill.
7. `FrameProfileScope` ends: logs a frame that never painted a base, records timing, and starts the next P4 PPA clear.

### 5.2 Rules

| Rule | Status |
| :--- | :--- |
| `auto_clear_enabled: false`; every frame paints its background exactly once through `frame_base()`, or marks itself with `frame_base_claim()` (full-screen art) or `frame_base_skip()` (panel off) | **Enforced: `[FRAME BASE]`**, and at runtime by `FrameProfileScope`'s warning |
| Draw only with the `fast_*` primitives, never ESPHome's `it.*` primitives (each costs a virtual `draw_pixel_at` per pixel) | **Enforced: `[FAST PRIMITIVES]`** (fallback and probe sites in `ui_gfx.cpp`, the 4 latch calls in `gui.yaml`) |
| Row-major: loop `y` outside and `x` inside | *Documented only* |
| No column-major `it.image()`, no `it.draw_pixels_at()`; images go through `blit_rgb565_scanline` | **Enforced: `[UI INVARIANT]`** |
| Full 16-bit RGB565: no lossy bitmasks (`0xC718`, `0xE79C`), no skipped scanlines | **Enforced: `[UI INVARIANT]`** (masks); skipped scanlines *documented only* |
| Smooth dimming and gradients (D-027): art scrims scale per channel in 1/256 (`compute_art_row_scale_q8`, ramped between levels) through `dim_rgb565_row_dither`; gradient fills interpolate at 8.8 fixed point; both quantize to RGB565 with a 4×4 ordered dither keyed to the screen position. Curved edges blend by coverage against the framebuffer; straight edges stay on pixel boundaries. The dither alternates adjacent RGB565 levels (one step), never lit/black, so the IPS rule below still holds. | *Documented only* |
| IPS panels (`LATTER_PANEL_IPS=1`): no 1-px alternating lit/black row or column patterns | *Documented only* |
| Round and corner clipping uses `circle_half_span(y)`, `safe_span(y)` and `chord_half_span_int`; on rectangular panels never pass `x` into `circle_half_span` to get vertical bounds | *Documented only* |
| No `sinf`, `cosf` or `sqrtf` in per-pixel loops: `fast_sin`/`fast_cos`/`fast_sincos` and the chord table | *Documented only* |
| No global namespace directives for `latter_ui` in headers or docs; game and tool state structs reside in PSRAM via zero-idle-SRAM PSRAM allocations (`GameArena`) | **Enforced: `[CORE DOCS]`**, `verify_core.py` |
| Redraws go through `schedule_disp_update`, `schedule_band_disp_update` or `schedule_anim_disp_update`, never `disp1.update()`. All accept `DispT *` and `DispT *const *`. | *Documented only* |

### 5.3 Redraw scheduling

- `schedule_disp_update`: marks the full panel dirty (`mark_dirty_full()`) and arms a 0 ms one-shot under one scheduler ID. Requests made in the same loop pass collapse into one redraw.
- `schedule_band_disp_update(disp, y0, y1)`: marks a `2px`-aligned horizontal band `[y0, y1]` on `dirty_band()` (`DirtyBandTracker`) and arms the same coalesced 0 ms one-shot; multiple band requests in one loop pass merge into `[min(y0), max(y1)]`, and `ui_gfx` scissor-clips pixel/span/glass/text/image row loops to `[band_y0(), band_y1()]` while `frame_hits()` continues registering every widget across the full screen (D-037). Localized slider drags, stepper taps, and incoming remote volume echoes (Quick Actions Brightness Row 0 / Volume Stepper Deck Row 1 via `quick_actions_row_dirty_band`, Light Inspector White Temp/Brightness via `light_detail_slider_dirty_band`, and Music -> Volume HUD via `music_volume_dirty_band`) update only their single card row or popover band immediately (upgrading automatically to full-frame when sub-header or mute state changes, e.g., `AMBIENT -> AMBIENT_OVERRIDE`). The shared Volume HUD popover (`ui::render_volume_popover`, D-120/D-121) formats half-step `.0`/`.5` percentages (`61.0%` / `61.5%`, auto-fitting via `ui::pick_fitting_font`) strictly when the resolved target advertises half-step capability (`kMediaCapVolumeHalfStep` / `kRemVolHalfStep`), falling back to whole-integer percentages (`61%`) otherwise. On static 1 Hz `disp1` polls (`DirtyBandTracker::begin_frame(..., hhmm_key, idle_state_sig, home_clock_band_y1, live_sec_active)`), a Home (`home_subpage == 0`) `HH:MM` rollover restricts the dirty band to the date+clock zone `[0 .. home_clock_band_y1]` cleanly above `HOME_WEATHER_HERO` (while `home_subpage == 2` Activity Overlay and Quick Actions `overlay_sig == (1U << 11)` promote `HH:MM` rollovers to full-frame), and unchanged idle polls skip both CPU rendering and panel DMA flush (`is_idle_skip() == true`) while keeping `frame_hits()` intact.
- `schedule_anim_disp_update`: the next frame 18 ms (P4) or 26 ms (S3) after the last frame started, under the same ID.
- Interval-driven animation (Tools, games) keeps at least 42 ms between frames; ambient visuals use `should_step_ambient_anim`.
- On ESP32-P4, the hardware 2D PPA accelerates four full-frame PSRAM paths without touching GDMA IRAM-safe channels: between-frames `PPA_OPERATION_FILL` clears (`fb_clear_start`, skipping the next full frame's CPU fill when `col_bg` matches), linear raster-scan `PPA_OPERATION_BLEND` (`A4`, `fg_alpha=0`) 1:1 band blits (`blit_psram_band_fast` for cached sky/art canvases, avoiding `PPA_OPERATION_SRM`'s `16×16` tiled PSRAM row-thrashing against MIPI-DSI scanout, with automatic `PPA_OPERATION_SRM` → `memcpy` fallback), `PPA_OPERATION_SRM` bilinear scaling (`ppa_srm_scale_rgb565`), and `PPA_OPERATION_BLEND` uniform (`A4`) and vertical-scrim (`A8`, `ppa_blend_row_dim_rgb565`) art dimming, frosted-glass card interiors, and fused lightning sheet washes (`blend_psram_vertical_wash_fast` with an `A8` vertical falloff mask). Any alignment miss or unsupported target falls back cleanly to CPU row-major spans (`memcpy` / endian-hoisted 4-pixel-unrolled Bayer blend). ESP32-S3 does not run a between-frames DMA clear; S3 paints `frame_base` directly via CPU row-major spans clipped to the active `[y0, y1]` dirty band.

## 6. Per-board adaptation

| | Pocket | Mobile | Wrist | Remote | Desk |
| :--- | :--- | :--- | :--- | :--- | :--- |
| Board file | `waveshare_s3_175c` | `waveshare_s3_216` | `waveshare_s3_206` | `waveshare_p4_35` | `waveshare_p4_86_panel` |
| Resolution | 466 × 466 | 480 × 480 | 410 × 502 | 320 × 480 | 720 × 720 |
| Shape | Round | Square | Rounded rectangle | Rectangle | Square |
| Panel | AMOLED | AMOLED | AMOLED | IPS | IPS |
| `LATTER_PANEL_PPI` | 266 | 313 | 315 | 165 | 254 |
| `LATTER_CORNER_R` | 233 | 76 | 116 (wearable) | 0 | 0 |
| `view_scale` / `s_ui` | 1.00 / 1.000× | 1.00 / 1.177× | 1.00 / 1.184× | 1.45 / 0.900× | 1.45 / 1.385× |
| `SizeClass` (`W_dp × H_dp`) | Regular (`466 × 466`) | Regular (`408 × 408`) | Compact (`346 × 424`) | Compact (`356 × 533`) | Regular (`520 × 520`) |
| `font_small` / `font_micro` | 21 / 18 | 25 / 21 | 25 / 21 | 19 / 13 | 29 / 19 |
| IMU / battery / wearable | yes / yes / no | yes / yes / no | yes / yes / yes | no / yes / no | no / no / no |

**How a value adapts** (D-087, superseding D-024):

1. **Physical ergonomics (Layer 1)**: touch kinematics (`KinematicMetrics::for_ppi`) and the two-tier hit-target floor (`7.0 mm` primary controls via `min_hit_px()`, `5.5 mm` dense full-width rows via `min_row_hit_px()`) derive directly from `LATTER_PANEL_PPI`.
2. **Isotropic logical dp & auto-typography (Layer 2)**: `ui_scale.h` derives one isotropic UI scale factor `s_ui = max(PPI / 266 × view_scale, s_min)` (`dp_px(v)`) where `266 PPI` handheld (`1.00`) is `1.000×` and couch/desk/wall viewing distances (`view_scale: 1.45`) enlarge comfortably. All 10 font sizes (`font_micro` through `font_time`, D-129) derive deterministically from `(W, H, PPI, view_scale)` in both C++ (`kAutoFonts`) and Python (`latter_core` / `new_board.py`).
3. **Exact radial SDF `SafeFrame` & `SizeClass` (Layer 3)**: `SafeFrame` computes exact bezel-safe chords (`bezel_x_inset_for` / `safe_span`) for round (`corner_r = min(W,H)/2`), rounded-corner (`corner_r = 76/116`), and square-corner (`corner_r = 0`) panels, classifies logical canvas size into `Compact` / `Regular` / `Expanded` (`W_dp >= 800`), sizes the 4-icon Remote-proportioned dock (taking extra icon radius downward without stealing upward content space), switches the Home Activity Card between 1-line and 2-line purely from available vertical clearance (`avail_h >= 2-row height`), and sizes tile grids dynamically (`2×2` Mini Round, `2×3` flagships, `3×3` Desk, `4×2` `800×480`, `4×3` `1024×600`/`1280×800`).
4. **9-geometry host test matrix**: native C++20 host verification renders and checks all 14 pages + takeovers across all 5 flagship panels plus `360×360R`, `800×480`, `1024×600`, and `1280×800` using real per-board `kAutoFonts` metrics.

**PPI** is the diagonal of the panel's active area in pixels divided by that diagonal in inches (for a round panel, the diameter), from the panel drawing or datasheet (D-018). Mobile's 313 comes from Waveshare's outline drawing (38.99 × 38.99 mm for 480 × 480). The board facts checker (`tools/check_boards.py`) cross-checks the `LATTER_*` flags, including the PPI, against `boards/facts/<board>.json`, and latter-verify checks this table against the board files (**`[DEVICE UI DOC]`**).

## 7. Content and terminology

- Use Home Assistant terms: **System**, **Sites**, **Areas**, **Devices**. Never "household", "fleet" or "room". **Enforced: `[TERMINOLOGY]`** (headers, and string literals in the GUI and module YAML).
- No product or board names in UI logic (**`[TRAITS NOT NAMES]`**).
- **Descriptive option names, no third-party names** (D-020, D-081, D-102, D-104, D-105, D-106, D-136): voice-overlay styles are Nebula, Solaris, Reticle, Filament, Mirage, Ridge, Bloom, Rim Aura, and Jazzy; screensavers are Clock Face, Photo Frame, Camera View, Aurora, Starfield, Digital Rain, Fireworks, Bioluminescent Reef, Orbital Orrery, Prism Silk, and Rain on Glass; the games are Marbles, Archery, Bricks, Blocks, and Drop Four. The wake-word models keep their upstream names. **Enforced: `[TERMINOLOGY]`**.
- Unknown values show `—`; no demo defaults (**`[UNKNOWN GLYPH INVARIANT]`**).
- Fixed option labels are part of the product: clock faces (Minimal Digital, Split-Flap, Hybrid Ring, Chronograph, Poster Stack, Nixie Tube, Word Clock, Live Weather), voice-overlay styles, and screensaver styles (`protocol/latter_v1.json` `device_pref_specs`).
- Casing: page headers and overlay titles in UPPERCASE ("HOME SETTINGS", "FIRMWARE UPDATE"); status lines and empty states in sentence case, with an ellipsis for progress ("Preparing flash..."). *Documented only.*

## 8. Performance

- **Measure** with Latter Studio's **Telemetry profiler** toggle (**Device -> System -> Developer & telemetry**): `[PROF:FRAME]` logs render time when the page changes or a frame is slow; `[PROF:FRAME_SUM]` gives frames, fps, average and maximum every 5 s, plus the DMA-clear hit rate; `[PROF:SECT]` splits time by section.
- **Frame budget** (D-010): animated surfaces (dock and mode-bar slides, list transitions, games, ambient visuals) target the chip's animation frame, 26 ms on the ESP32-S3 and 18 ms on the ESP32-P4; everything else targets 42 ms. **`[SLOW_FRAME]`** flags a frame at 65 ms, or 110 ms on panels above 300,000 pixels (`kSlowFrameUs`, `ui_gfx.h`); the flag tightens once profiler walks on each board meet the targets.
- **Costs to avoid:** a second full-screen fill (about 10 ms on the S3), per-pixel virtual calls (`it.*`), partial display buffers (the driver re-runs the lambda per chunk), and floating-point trig in pixel loops.

## 9. Accessibility and legibility

Minimums (D-019, amended by D-087):

- **Touch targets:** two-tier physical hit-target floor enforced across all 9 host test geometries — **`>= 7.0 mm`** (`min_hit_px()`) across primary buttons, dock/mode-bar slots, toggles, pills, and tile-grid cards, and **`>= 5.5 mm`** (`min_row_hit_px()`) on dense full-width rows (`slot5` lists, calendar cells, activity rows).
- **Text:** `font_small` at least 2.0 mm, `font_micro` at least 1.65 mm (**`[FONT MM]`**).
- **Contrast:** small text at least 4.5:1 on its background; large text (`font_date` and up) and status glyphs at least 3:1; disabled text exempt (**`[TEXT CONTRAST]`**).
- **Non-touch devices** keep the focus ring visible permanently.

As built:

| | Pocket | Mobile | Wrist | Remote | Desk |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `font_small` | 2.0 mm | 2.0 mm | 2.0 mm | 2.9 mm | 2.9 mm |
| `font_micro` | 1.7 mm | 1.7 mm | 1.7 mm | 2.0 mm | 1.9 mm |
| Dock icon, drawn (2 × `dock_r`) | 5.9 mm | 5.7 mm | 5.5 mm | 7.7 mm | 9.4 mm |
| Dock icon, hit (2 × `dock_hit_r()`) | 8.2 mm | 7.9 mm | 7.7 mm | 11.1 mm | 12.8 mm |

## 10. Decision log

Standing decisions stay in force until a new entry supersedes them. Changing one requires maintainer approval and a new entry naming what it supersedes and why.

> **ADR format (keep lean):** Only add a `D-xxx` entry for **standing design tradeoffs** that future changes must not accidentally undo (never for routine bug fixes or polish). Cap new entries at ~8–12 lines (*Decision, Why, Rejected alternative*); git history owns file-by-file changelogs.
>
> **Full pre-v0.9.0 rationale:** All verbatim chronological entries (`D-001`–`D-132`) are preserved in [`archive/device-ui-decisions-v0.9.md`](archive/device-ui-decisions-v0.9.md). Read Sections 0–9 and the Standing Decisions Index below first; open the archive on demand when modifying a specific `D-xxx`.

### Standing Decisions Index

| ID | Area | Standing Rule ("Do Not Undo") | Status |
| :--- | :--- | :--- | :--- |
| D-001 | Architecture | Branch UI strictly on `LATTER_*` capability traits and panel geometry, never product/board names. | Active |
| D-002 | Geometry | Single-source layout & `FrameHitTable` bounds; express touch thresholds in mm via `LATTER_PANEL_PPI`. | Active (D-011, D-031) |
| D-003 | Navigation | Home uses floating circular dock icons; multi-mode apps use connected stadium-pill mode bars. | Active (D-042, D-043) |
| D-004 | Rendering | Row-major (`y` outer, `x` inner) full-fidelity RGB565 via `fast_*` / `blit_rgb565_scanline`; no `it.image()` or lossy masks. | Active |
| D-005 | Rendering | Paint each frame background exactly once (`frame_base*()`); never clear twice. | Active |
| D-006 | Takeovers | Alarm & timer takeovers outrank the Voice Assistant overlay; preempt VA synchronously when an alarm rings. | Active (D-039) |
| D-007 | Chrome | Concentric bezel border matching panel `corner_r` (`0` rect, `R` round, calibrated rounded-rect). | Active |
| D-008 | Icons | Solid-filled negative-space vector icons (`ui_mdi` 7,447-icon catalog); container-proportional radii. | Active (D-040, D-051, D-071, D-078) |
| D-009 | Apps | Same universal app set across all boards (gated only by hardware capability traits such as IMU/mic/audio). | Active (D-081) |
| D-010 | Performance | Keep steady interactive frames within display budget (`DirtyBandTracker` localized flushes, P4 PPA offload). | Active (D-031, D-104) |
| D-011 | Touch | Calibrate gesture thresholds in mm via `LATTER_PANEL_PPI` with kinematic deadband (`tap_max < swipe_min`). | Active (D-049, D-139) |
| D-012 | Compositor | Corner-latch & `2px`-aligned full-width horizontal dirty-band flushes run on every panel; `FrameHitTable` stays full-screen. | Active (D-031, D-037) |
| D-013 | Pages | Canonical page IDs and `kAppDescriptors` registry with deterministic `leave_active_app()` teardown. | Active (D-046, D-058, D-066, D-101) |
| D-015 | Motion | Single `210 ms` cubic ease-out motion system across dock, mode bar, pagers, and overlays. | Active |
| D-016 | Pagers | Distinct pagers for dock/mode bar, list pages, and horizontal swipe tile grids (top-bar pips). | Active (D-086) |
| D-017 | Navigation | Back labels sit at `layout().back_y`; top-level Home return is swipe-up-only (home pill is visual cue only). | Active (D-043) |
| D-018 | Geometry | Compute `LATTER_PANEL_PPI` from active display dimensions, never nominal marketing size. | Active |
| D-019 | Accessibility | `>= 4.5:1` small-text contrast, `font_small >= 2.0 mm`, `font_micro >= 1.65 mm`, two-tier hit floors (`7.0 mm` primary / `5.5 mm` dense rows). | Active (D-076, D-087) |
| D-020 | Copy | Use descriptive human option names everywhere; unknown values always render as `—` (`kUnknownGlyph`). | Active |
| D-021 | Color | Named `kPal*` / `kChrome*` tokens in `ui_color.h`; zero raw `Color(r,g,b)` literals in standard pages; single user accent `theme_primary`. | Active (D-032, D-070, D-124) |
| D-022 | Navigation | Single `latter_ui::can_go_home()` predicate gates Home return (including Single-App Mode anchor). | Active (D-036) |
| D-023 | Touch | Target-scoped debounce via `touch_router().allow_tap(now, TOUCH_DEBOUNCE_*)`. | Active (D-049) |
| D-025 | Headers | Shared `render_page_header()` (uppercase `font_small`, `col_white`, 1 px shadow; Orbitron `GAMES` carve-out) and `render_sub_header()`. | Active (D-060, D-070) |
| D-026 | Status | Show an `Offline` pill when Home Assistant connection is lost (frosted glass surface). | Active (D-030) |
| D-027 | Rendering | Anti-aliased shapes and ordered-dithered gradients across all panels (supersedes D-014). | Active |
| D-028 | Home | Adaptive 0/1/2-row Home Activity Card (1 line on round, up to 2 elsewhere), `210 ms` bottom-anchored morph. | Active (D-029, D-045) |
| D-030 | Glass | Frosted glass is the single UI surface style; adaptive 3-way `glass_style` (`Auto` / `Clear` / `Dark`); button-only glass (no glass behind passive text). | Active (D-037, D-041, D-048, D-070, D-082) |
| D-031 | Architecture | Compiled flat `components/latter_ui/` TUs (`recursive_sources = False`), co-located `FrameHitTable` (`kMaxRegions = 128`), `TouchGestureEngine`. | Active (D-032) |
| D-033 | Media | Support `None` album art style on Music; allow system wallpaper across Remote. | Active |
| D-036 | Home | Single-App Mode (`home_screen_enabled`), expanded `start_screen`, `return_to_home_timeout` (default `30s`; Remote exempt while active). | Active (D-079, D-084, D-134) |
| D-038 | Sky/Backdrop | Single `resolve_backdrop_mode()`, PSRAM `WeatherSkyEngine`, volumetric Mie sun/moon, zero-copy `UiStrView`, latched Wake Greeting. | Active (D-047, D-085, D-107, D-130, D-133, D-135) |
| D-039 | Audio | `AudioSessionController` arbitration, intent-gated `PageId::MUSIC` navigation, 5-minute paused Home Activity Card fade. | Active |
| D-042 | Time | Consolidated 4-tab `Time` app (`Clock`, `Timer`, `Stopwatch`, `Alarms`), dynamic 1–6 timers & 0–6 alarms (`PersistedDevicePrefs` v1), unified 8-face clock engine. | Active (D-044, D-105, D-114, D-118, D-138) |
| D-049 | Touch HAL | Unified first-party `latter_core` Touch HAL (`IRAM_ATTR`), `kHitLongPress` (`480 ms`), `EdgeBounceState` pagers, 4-option `tap_to_wake`. | Active (D-052, D-087, D-139) |
| D-050 | Area Control | Split left-icon toggle & right-body detail inspector on Area tiles; capability-adaptive Light Studio & Climate Inspector. | Active (D-061, D-108, D-110, D-113) |
| D-053 | Horology | Pixel-center `(cx + 0.5f, cy + 0.5f)` pivots, cylindrical needles, coaxial sub-pixel counterweights. | Active (D-118) |
| D-056 | Power/Groups | Standalone `PowerProfile` retired (supersedes D-055); cold-boot defaults derive from `LATTER_*` traits + HA Device Groups; always-on wall/desk defaults. | Active (D-062) |
| D-057 | Launchers | Studio-configurable `tools_items` & `games_items`, live Stopwatch `timer_alarm_state` telemetry, and remote `dismiss_ringing` / `cancel_timer` / `reset_stopwatch` commands. | Active (D-058, D-081, D-086, D-138) |
| D-058 | Calendar | Standalone 4-tab `Calendar` app, PSRAM `CalendarWindowStore` (128-event window), universal bottom-right floating `+` STT event composer. | Active (D-100, D-140) |
| D-063 | Bedtime | End-to-end `Bedtime Mode`: `Ambient Clock` default when mains/docked (`Screen Off` on unplugged battery or opt-in), `0.35×` panel dim (`1%` floor) with canonical token contrast, manual screensaver preview bypass, `bedtime_brightness` night-wake, edge-triggered schedule, non-critical alert suppression. | Active (D-065, D-137) |
| D-064 | Formatting | Universal `12-Hour` vs `24-Hour` time formatting everywhere. | Active |
| D-065 | Brightness | Full `1–100%` perceptual brightness HAL with board-calibrated transfer curves (`DUTY_MIN_PM`, AMOLED gamma) and Area-aware `Ambient Light` (`600 ms` ramps). | Active (D-069, D-075, D-137) |
| D-066 | Cameras | Dedicated `Cameras` app (`Grid 2×2` / `Single` / `Carousel` + optional `Pinned`), hardware-tiered MJPEG, aspect-preserving 2×2 grid, touch-active blit holdoff. | Active (D-068, D-097, D-116, D-123) |
| D-067 | Screensaver | Universal `screensaver_mode`, 11-style hardware-accelerated suite (including `Photo Frame`, `Clock Face`, `Camera View`), independent Home vs Sky backgrounds. | Active (D-105, D-119) |
| D-070 | Components | Strict component taxonomy (`ui::mode_bar`, `ui::header_pager_bar`, `ui::action_pill*`, `setting_cycle_row`, `toggle_card_row`, `slider_card_row`, `list_row`, `grid_tile`, `keypad_button`, `icon_circle_button`) enforced by `verify_core`. | Active (D-125, D-132) |
| D-072 | Lists | Universal `slot5_*` 1-line list standard across Music, Cameras, and Home Hub; unlimited paginated Broadcast targets. | Active (D-073) |
| D-073 | Home Hub | 5-tab multi-entity Home Hub (`Alarm`, `Broadcast`, `Thermostat`, `Entry & Garage`, `Vacuum`); thumb-first Broadcast; `v1:` HMAC PIN wrap (`4..12` digits). | Active (D-076, D-122) |
| D-074 | Quick Actions | Universal top-edge / 1 s Crown-hold Quick Actions Control Shade (`D-134`: tactile Brightness capsule, Volume Stepper Deck, 2-up Bento Bedtime/DND, Option P1 Power Stage, idle auto-close); `hold_crown_power_off` retired. | Active (D-076, D-096, D-134) |
| D-077 | Remote Nav | Public `nav:*` / `nav_silent:*` remote navigation and volatile RAM-only `showcase:*` filming engine. | Active |
| D-078 | Shortcuts/MDI | Solid silhouette route icons with outline↔solid state feedback, per-shortcut `badge_style` & semantic `accent`. | Active |
| D-080 | Music UX | Default-speaker `music_auto_open` (Now Playing / Lyrics / Off), 4-slot Music consolidation, corner Lyrics menu orb, paused HUD persistence, anchored Volume HUD popover. | Active (D-088, D-089, D-095, D-098, D-121, D-126, D-127) |
| D-081 | Games | Capability-gated dual 3-game catalog (`IMU` vs `NO_IMU`), zero-idle-SRAM PSRAM `GameArena`, cross-geometry physics scaling. | Active (D-136) |
| D-084 | Home Config | Independent visibility toggles for Date, Time, Weather, Battery + `None` tap actions + `5-Day Forecast` tap; fixed anchors. | Active |
| D-085 | Cold Boot | Additive-only CRC-32 TLV `HibernateSnapshot` v2 cold-boot hydration (semantic timezone rules + optional POSIX TZ via public APIs, zero private struct mirrors), pure-gradient pre-sync sky, zero-pop-in dock hydration. | Active (D-093) |
| D-086 | Tile Grid | Unified variable-span tile-grid engine (`Pinned` & `Tools`): adaptive `2×3`/`3×3`/`4×3` grids, `1×1`–`4×3` spans, horizontal swipe paging, up to 32 titled pages. | Active |
| D-087 | Scaling | Clean-sheet 3-layer scaling: isotropic `dp_px()`/`dp_f()`, `SafeFrame` radial SDF (`safe_span`/`max_content_w`), `SizeClass`, auto-derived 10-font ramp (`kAutoFonts`), 9-geometry host verification (supersedes D-024). | Active (D-108, D-129) |
| D-091 | Color/IPS | Trait-gated IPS chroma compensation & bake-time RGB565 art LUT. | Active |
| D-096 | Settings | 1:1 Studio category parity (`SETTINGS` 1-page `2×3` grid); `nav_bar_overflow` (`Scrollable` vs `More Menu`). | Active (D-111) |
| D-103 | Wake Word | Calibrated per-model wake-word cutoffs (`77..254`) and Voice PE `okay_nabu` defaults. | Active |
| D-106 | Voice Visuals | 9-profile VA lineup (`Nebula`..`Jazzy`), P4 25 FPS hardware PPA + cached-LUT volumetric/perimeter engine, `LPK2` modular cel-sprite puppet (`Jazzy`), `Rings` retired. | Active (D-102, D-104, D-109) |
| D-111 | Area UX | System per-Area `Pinned` category (`All Devices` retired), natural-alphabetical Area ordering, universal bottom Area telemetry bar, strict OS-wide gesture separation (`mode_bar_zone_top()`). | Active (D-112, D-113, D-116) |
| D-114 | Control Grid | Unified `ui::ControlTileGrid` across 6 surfaces with compact 2-zone 38/62 header split. | Active (D-116) |
| D-117 | Protocol | Protocol `v1` 100% Compact RFC 8259 JSON wire contract (`latter_push_v1`, zero-alloc `JsonCursor`/`JsonWriter`, `protocol_rev` + `proto_caps` decoupled from `LATTER_CORE_REV`, HKDF-SHA256 PIN session key derived from ESPHome Noise PSK). | Active |
| D-120 | Remote | 3/4-slot non-scrolling Remote mode bar, single-source `DEVICES` switcher, long-press quick mute, anchored vertical Volume HUD popover, STT dictation slot. | Active (D-090, D-099, D-115) |
| D-124 | Theme | Single-accent theme architecture (`accent_color` / `theme_primary`); `theme_secondary` retired; static `kPal*` palette consolidation. | Active |
| D-127 | Action Pills | 3-tier semantic frosted-glass action pills (`resolve_action_pill_glass`): system accent (`theme_primary`) for routine actions, crimson strictly for destructive/live-transmission controls. | Active (D-125, D-131) |
| D-128 | Weather | Ink-accurate horizontal centering, content-height vertical rhythm, balanced wide forecast, centered portrait sun arc, 256×256 lunar albedo LUT, dedicated `font_home_weather`. | Active (D-129) |
| D-132 | Layout Lint | Metric vertical stack solver (`solve_vstack`) + measurement-driven `ui::pick_fitting_font`; raw percentage Y splits and blind `SizeClass::Compact` font downgrades blocked by CI lint gates (procedural 3D canvas stage centers in `page_tools.cpp` Dice/Coin and `clock_faces.cpp`/`overlay_va_*` remain explicit carve-outs). | Active |
| D-133 | Sky/Clouds | Scalloped fluffy-bottom opaque-core cumulus billows, moonlit nocturnal cloud bodies with celestial occlusion, and single-belt circularly-staggered non-stacking drift (amends D-107). | Active (D-135) |
| D-134 | Quick Actions | Control Shade redesign (`QuickActionsGeom` + `solve_vstack`): live status header, tactile direct-seek Brightness capsule, Option V1 onboard Volume Stepper Deck (`Mute` orb + `[ − | % | + ]` hold-to-repeat), 2-up Bento Bedtime/DND tiles, Option P1 Power Stage (battery 1-tap Screen Off + Slide-to-Hibernate with 210 ms snap-back; mains 2-up Screensaver + Screen Off), pull-shade handle, and `30s` default `return_to_home_timeout` with universal idle auto-close (amends D-036, D-074). | Active (D-141, D-142) |
| D-135 | Sky/Precip | Live sub-pixel Q4 SWAR cloud blitting over pure static sky base cache, dual-ray (`light_l`/`light_r`) celestial-aware cloud lighting with `flip_x` symmetry, and single-array trajectory-aware blue-noise rain + multi-pass stratified snow/hail (amends D-107, D-133). | Active |
| D-137 | Brightness | C1 linear-toe perceptual curve (`hal_perceptual_curve`), `19.5 kHz` 12-bit AP3032 PWM, low-end `1%` hardware floors (`478‰` Desk analog floor + trait-gated `1..14%` 4×4 Bayer SWAR RGB565 sub-floor luma toe `subfloor_toe_pct: 15` / `subfloor_min_q8: 42`, `1‰` Remote, `DBV=2` AMOLED), calibrated baselines (`80%`/`70%` Day, `70%` Manual, `20%`/`15%` Night, `5%` Bedtime, `Ambient Clock` default `bedtime_display`), `1%` standby parity, manual screensaver preview bypass during Bedtime, clean Bedtime clock token contrast, and volatile `bri_raw:` bench override (amends D-063, D-065, D-069). | Active |
| D-138 | Timers | Two-way Home Assistant `timer_list.<device>_timers` synchronization via Protocol v1 `timer_action` RPC (`start`/`pause`/`resume`/`cancel`/`add_time`), `pending_ha_adopt` ULID slot binding, `1200 ms` rapid-tap echo suppression, same-name multi-timer voice isolation, and phantom/duplicate `on_va_timer_finished` ring guards (amends D-042, D-057). | Active |
| D-139 | Touch | Same-button monotonic thumb-roll capture (`<= 3.80 mm`, `<= 360 ms`, `1.50 mm` empty-space release halo when `!swipe_committed`) and enforced `5.5 mm` Pass-2 `hit_pad` halos across dense list/settings rows (amends D-011, D-019, D-049). | Active |
| D-140 | Calendar | Universal bottom-right floating `+` FAB across all 4 Calendar tabs on every geometry (amends D-108, reinstating D-100); keep `< Period >` subheader strictly dedicated to period navigation and cap Wide Week FAB-overlapping column overflow (`+N more`) cleanly above the FAB. | Active |
| D-141 | Quick Actions | Control Shade v2 ergonomic pass: tiered vertical section breaks & wider horizontal gutters (`gap_section > gap_levels`, `pwr_gap > tile_gap`, `460 dp` column cap), clean uncut Brightness `%` readout (no `"Auto · "` prefix), integrated Volume AA capsule level bar inside the `[ − | % | + ]` rocker, 3-up Quick Tiles (`Bedtime` / `DND` / `Assist` launching `START_VOICE_ASSISTANT`), and labeled stadium `Screen Off` (`mdi:sleep`) pill clearly separated from a shorter Slide-to-Hibernate track with Pass-2 tap-exclusion guard (amends D-134). | Active (D-142) |
| D-142 | Quick Actions | Contextual 1-tap Volume Target Switcher (`WidgetId::QUICK_VOL_TARGET_BTN` via `ui::context_switcher_row` + `mdi:swap-horizontal`) directly above Zone 1 when a controllable remote speaker is actively playing: smart-defaults to the playing remote speaker on shade open (reusing `media_step_volume`, half-step `.5%`, mute-cap gating, `—` blind-volume fallback, and single-row dirty-band echoes) with 1-tap flip to `This Device` (`qa_vol_force_local`), resetting on close and hiding completely when idle or playing locally (amends D-134, D-141). | Active |

**Key Superseded Chains (see archive for full context):** `D-014 → D-027` · `D-024 → D-087` · `D-034 → D-117` · `D-055 → D-056` · `D-059/D-060 → D-089/D-121` · `D-102/D-104 → D-106`.

### D-133: Scalloped Opaque-Core Cumulus Clouds, Nocturnal Body Contrast & Single-Belt Non-Stacking Drift (Amends D-107)
- **Decision:** Replace `D-107`'s flat LCL bottom cut (`base_flat`) and pancake bottom lobe with smooth-maximum (`wx_smax`) scalloped multi-puff bottoms and core-shielded Perlin-Worley density (`wx_smoothstep(0.020, 0.32, d)`) so cumulus bodies reach full `a_tex = 255` opacity with soft feathered edges. Remove the nighttime `7/8` opacity penalty, lift night cloud body palettes above the dark sky (`RGB(28..56, 42..78, 68..112)`), and keep all cumulus layers (`opacity_q8 = 256`, with aerial depth carried by `depth_q8` tinting) fully opaque so every transiting cloud cleanly occludes the Moon and Sun. Drive every cumulus deck with `double s_sky_phase_s` on a single cohesive altitude belt (`<= 0.08H` spread) sharing one prevailing wind `cycle_hz`, equidistant circular `x0_frac` stagger (`0.25` / `0.20` / `1/3`), per-condition off-screen wrap breathing space (`0.56W` in `Partly Cloudy` for `0 px` horizontal overlap, `0.16W` in `Cloudy` for side-by-side shoulder knitting), and bounded independent per-cloud sinusoidal gust modulation (`du/dt > 0`).
- **Why:** Semi-translucent cores (`30–55%` effective night alpha) and dark night tints made cloud bodies vanish into the sky leaving only a top rim while letting the Moon/Sun shine straight through; independent speeds caused 3–5 cloud left-side pile-ups; splitting opaque clouds into two slow-relative-speed upper/lower planes caused upper and lower clouds to sit stacked one directly above another marching together `45–83%` of the time; flat horizontal bottoms read overly stark vs. the fluffy crowns.
- **Rejected alternative:** Stateful per-cloud repulsion/respawn timers (breaks stateless determinism across PSRAM eviction and 8 Hz composite cache redraws at fixed `now_ms`), two-speed upper/lower cumulus rows (inevitably creates long vertical double-decker overlaps whenever the faster row overtakes the slower row), or hard-edged vector cloud masks (loses volumetric Beer-Lambert depth and soft edges).

### D-134: Quick Actions Control Shade, Onboard Volume Stepper Deck, Option P1 Power Stage & 30 s Idle Auto-Close (Amends D-036, D-074)
- **Decision:** Redesign Quick Actions (`overlay_quick_actions.cpp`) as a 4-zone Control Shade solved via pure `constexpr compute_quick_actions_geom()` (`solve_vstack` + `SafeFrame::band_safe_span`): live status header (`HH:MM · Area` on mains, `HH:MM · Batt% [Chg/USB]` on battery); Zone 0 direct-seek tactile Brightness thumb capsule (upgrading Settings `SYS_BRI_SLIDER` / `SYS_ALERT_VOL_SLIDER` taps to direct seek as well); Zone 1 Option V1 onboard speaker Volume Stepper Deck (`QUICK_VOL_MUTE_BTN` orb + `[ − | % | + ]` rocker with `0 ms` touch-down + `320 ms -> 140 ms` repeat via `prefs.volume_step_size`, retiring `QUICK_VOL_SLIDER`); Zone 2 2-up Bento tiles for Bedtime & Do Not Disturb; Zone 3 Option P1 Power Stage (battery: 1-tap Screen Off orb + left-thumb-armed crimson Slide-to-Hibernate track with progressive dim curtain, `>= 210/255` commit, `210 ms` cubic snap-back -> `0 FPS` idle; mains: 2-up dynamic-icon Screensaver + inverted-medallion Screen Off, or centered Screen Off when `screensaver_mode == Never`); and a bottom Pull-Shade Handle (`WidgetId::BACK_BUTTON`). Lower default `return_to_home_timeout` across Protocol v1 and Studio from `"2 min"` to `"30s"`, unblock `should_return_to_home_on_idle()` while Quick Actions is open, and auto-dismiss Quick Actions at `quick_actions_idle_timeout_ms()` (falling back to `30s` when RTH is `"Never"` or on RTH-exempt screens) unless `touch_active`.
- **Why:** Quick Actions previously blocked `should_return_to_home_on_idle()` indefinitely on mains panels (`docked_idle_timeout = Never`), used full-width rows for binary toggles, diverged from the device's `[ − | % | + ]` volume paradigm (`D-120`/`D-121`), and exposed 1-tap Hibernate next to routine toggles without an accidental-tap guard.
- **Rejected alternative:** Making Quick Actions volume target the remote Music Assistant player (confusing when adjusting local speaker/chime loudness globally) or adding a two-step modal confirmation dialog for Hibernate (adds an extra screen transition vs. a single deliberate slide gesture).

### D-135: Live Sub-Pixel Cloud Blitting, Celestial-Aware Dual-Ray Cloud Lighting & Trajectory-Aware Blue-Noise Precipitation (Amends D-107, D-133)
- **Decision:** Retire the 8 Hz (`125 ms`) cloud phase staircase, integer `dst_x` truncation, `[Sky + Clouds]` composite cache, and 3-slice `SkyCloudSliceStaging` buffer (`1.04 MB` saved on P4 Desk); keep `SkyBaseCachePool` strictly for the phase-matched static sky base (`Gradient + Stars + Sun/Moon` via hardware PPA Blend / `memcpy`, with a restrained `52/256` clear / `80/256` fog 3D limb-incidence lunar halo that spatially absorbs glow behind unlit gibbous/crescent slivers) and blit clouds live every frame with floating-point `(xf, yf)` sub-pixel Q4 bilinear offsets and hoisted SWAR RGB565 blending (`< 2.9 ms` constant per-frame cost, re-anchoring `dt = 0` on `> 500 ms` pauses). Expand `CloudTexel` to 3 bytes (`{alpha, light_l, light_r}`, `165 KB` PSRAM slab) baked in-place via symmetric upper-left/upper-right 6-step Beer-Lambert rays (`kStepPy <= -2.0 px` sampling untouched rows `<= y - 3`) so `flip_x` swaps `(light_l, light_r)` for exact reflection symmetry, non-celestial skies always light uniformly from the upper-left, and visible Sun/Moon orbs roll cloud highlights smoothly across `(cel_cx, cel_cy)` with perimeter-only backlit silver lining (`a < 144`, zero opaque-core or centered-Moon bleed-through). Replace the 2-array IID white-noise rain pools with one back-to-front depth-stratified `RainStreak` array (`22/44/58/72` drops, `~1.65×` perspective speed shear, shutter-coupled lengths) spawned via trajectory-aware Mitchell's Best-Candidate Blue-Noise (`K = 10` over invariant `cross_x = x + y * slant` across shared on-screen transit), and keep Snow and Hail/Sleet permanently wide-jitter stratified across all passes.
- **Why:** Integer `dst_x` truncation + 8 Hz staircase quantization + 3-slice variable swap delays (`102–204 ms`) made opaque `D-133` clouds visibly stutter behind 30 FPS Wu AA rain and stalled every 24th calm frame (`120 ms` vs `125 ms` beat); mirroring a single baked light channel via `flip_x` flipped highlights onto the wrong side of half the clouds; uncorrelated IID white-noise respawns and `2.6×` speed differences caused constant 2–4 drop Poisson clumps and mid-screen overtaking traffic jams.
- **Rejected alternative:** Re-tuning the 8 Hz cloud-composite cache or 3-slice staging (cannot eliminate dual-framerate judder against 30 FPS rain without matching full frame rate), baking a second set of mirrored sprites (doubles bake time vs. exact `(light_l, light_r)` reflection symmetry), or fixed non-wandering rain/snow columns (produces visible vertical grid rails).

### D-136: Games Launcher Open Arcade Stepper, Top `< Exit` Action Pill, Dual 3-Game Split (`v1` NVS Re-Baseline), Rectangular-First Bricks & Pure-Motion Marbles, Unified Blocks Deck, Drop Four Aim-Preview & 0-FPS Stationary Gating (Amends D-081)
- **Decision:** Replace tiny pagination pips on the Games launcher with an open arcade-style stepper (`ui::arcade_carousel_stepper`: `‹`/`›` chevrons, bold `theme_primary` beveled active block-bar, unlit slate arcade pips, and interactive left/right tap zones — zero frosted-glass container behind pagination indicators per `D-043`/`D-048`), solved in a 3-cushion vertical layout (`~1.4×` larger gap to `PLAY` below than to the swipeable hero card above), with `PLAY` centered on `SCREEN_CX` and `MUTE` (`GAMES_SOUND_BTN`) on the right flank inside `SafeFrame`. Move active-game `Exit` (`render_game_exit_button`, `WidgetId::BACK_BUTTON`) out of the bottom touch play zone to a compact frosted-glass `< Exit` action pill at **top-left** on non-round panels (nesting concentrically inside `LATTER_CORNER_R` on rounded-corner panels, sharing the top header row with `[1P AI | 2P]` in `Drop Four`) and **top-center** inside the upper chord on `layout().is_round` displays, resolving `BACK_BUTTON` on deliberate tap release (`on_touch_up`) rather than `on_touch_down` so bottom-of-screen gameplay touches and drags can never accidentally close a live game. Retire `Snake` and `Chomp` completely and re-baseline `kPersistedPrefsVersion` and `kHibernateSnapshotVersion` cleanly to exact-size `1U` NVS POD blobs (`include/state/state_prefs.h` / `include/state/state_nvs_snapshot.h`) ahead of `v0.9.0`, shipping 5 canonical games `1..5` split 3 per hardware class: IMU boards (`LATTER_HAS_IMU`) ship `Marbles` (`1`, `capability: "imu"`), `Archery` (`2`, `capability: "imu"`), and `Bricks` (`3`, universal); non-IMU boards ship `Blocks` (`4`, `capability: "no_imu"`), `Drop Four` (`5`, `capability: "no_imu"`), and `Bricks` (`3`, sole universal fallback). Give `Bricks` (`3`) a rectangular-first 3-sided aspect-locked (`~1.28–1.45:1`) arcade court (`6`-column × `3`-row Wave 1 / `4`-row Wave 2+ brick wall with proportionally larger bricks on larger displays, `SafeFrame`-cleared top corners, proportional paddle, brisk `~1.12 s` transit speed, `"TAP TO LAUNCH"` pre-launch prompt on IMU boards, and a dedicated `>= 8.5 mm` unobstructed bottom touch-track deck + `"SLIDE TO AIM · LIFT TO LAUNCH"` on non-IMU displays), reserving the circular dome + 18-brick arch strictly for `layout().is_round`. Keep `Marbles` (`1`) strictly IMU-only (`#if LATTER_HAS_IMU`) with pure 3D tilt physics: visible rounded-rectangle table on `!layout().is_round` (circular bowl rim with symmetric top/bottom chord rails on `layout().is_round`), zero touch boost/flick/shockwaves (playfield taps are ignored so gripping never disturbs marbles), zero `max_sink_spd` rim-out lip deflection (fast well-aimed shots always sink cleanly), Wave 5+ peg orbit, and physical side-button level re-tare mid-round (`GAME OVER` button restarts + re-tares). Automatically re-zero IMU neutral tilt balance between rounds/waves (and on `GAME OVER` -> `PLAY AGAIN`) across `Marbles`, `Archery`, and `Bricks` so posture changes after Round 1 calibrate seamlessly into Round 2+. Render the `Archery` aiming sight in high-contrast `col_white` with a subtle dark contrast halo and visible center pip so it stays crisp over both the black playfield and bright target rings. Unify `Blocks` (`4`) to one canonical GUI across all non-IMU geometries (centered `[10×20 Well | Right HUD]` above a split 2-cluster bottom gamepad deck `[ <  > ]   [ Rotate  Drop ]` with D-pad thumb-rocking, live horizontal well-drag & `35 ms` action debounce, and classic rigid-row line-clear gravity). Upgrade `Drop Four` (`5`) to aim-preview (`on_touch_down`/`on_touch_move` column highlight + floating preview disc, drag-off-board cancel, `on_touch_up` release-to-drop), authentic horizontal `7×6` rack proportions (`board_w > board_h`, `col_w >= row_h`) across both narrow portrait (`320×480`) and wide (`720×720`..`1280×800`) displays with subtle tabletop support feet, and perforated behind-the-rack falling-disc clipping with zero occupied-cell overdraw. Add `active_game_needs_anim()` / `active_game_idle_sig()` for 0-FPS stationary Drop Four and `GAME OVER` screens, immediate mid-round NVS dirty marks on high scores, `400 ms` `GAME_OVER_CTA` restart guards, Archery round-bezel reticle clamping, AA sprite polish, Studio mute idle-signature sync, and IMU tilt idle-timeout refresh.
- **Why:** Small floating pagination dots sat visually closer to `PLAY` than the swipeable hero card, and frosted glass belongs strictly on interactive action buttons (never pagination containers); bottom-anchored `Exit` buttons sat directly inside active game touch zones (`Bricks` touch slider, `Blocks` `1×4` deck, `Drop Four` bottom cells) causing accidental mid-game exits; tightly paired `PLAY`/`MUTE` buttons caused arm's-length mis-taps; keeping `Marbles` on touch-only displays required awkward wave/flick compromises while `Chomp` felt weaker than the core 3 motion games; touch-boost and rim-out lip bounces made tilt `Marbles` feel less intuitive; 3 divergent Blocks layouts broke muscle memory across devices; touch-down commits in Drop Four caused unrecoverable mis-drops; and stationary game states wasted ~28 FPS of PSRAM bandwidth and battery.
- **Rejected alternative:** Keeping a frosted-glass pill behind carousel pips (violates button-only glass discipline `D-043`/`D-048`), keeping `Exit` at `layout().back_y` in active games (conflicts with bottom-screen gameplay controls), or keeping `Snake`/`Chomp`/non-IMU `Marbles`.

### D-137: C1 Linear-Toe Perceptual Brightness Curve, 19.5 kHz AP3032 Ripple Suppression, Trait-Gated Sub-Floor RGB565 Luma Toe & 1% Standby Parity (Amends D-063, D-065, D-069)
- **Decision:** Replace pure `t^gamma` in `hal_map_perceptual_u32()` (`include/hal_panel_power.h`) with a closed-form C1-continuous linear toe (`kToeT0 = 0.10f`, `a = (gamma - 1) * kToeT0`) smoothly joined into the board's power curve (`gamma = 2.20` IPS / `1.50` AMOLED) so every `1%` step across `1..15%` advances monotonically with zero flat dead-zone while keeping mid/high calibration intact. Raise Desk Assistant (`waveshare_p4_86_panel`) backlight PWM from `5 kHz` to `19.5 kHz` at full 12-bit (`~4×` lower RC ripple on AP3032 `FB`) and tune hardware floors across all five boards (`duty_min_pm: 478` on Desk above its empirical `~473–474‰` AP3032 analog switching cutoff, `duty_min_pm: 1` on Remote, `LATTER_BRI_DCS_MIN = 2` on CO5300 AMOLEDs; `0%` / Screen Off stays a separate power action). Because the AP3032 boost driver on `waveshare_p4_86_panel` has no series low-side LED dimming MOSFET and snaps straight from `~15 nits` (`474‰`) to `0 mA` (black) within `2–5‰`, add optional `latter_core: backlight:` capability traits `subfloor_toe_pct` (default `0`, compiled out on AMOLEDs and direct-FET IPS boards; `15` on Desk) and `subfloor_min_q8` (`42` on Desk): `15..100%` drives pure `19.5 kHz` DC analog PWM (`478..1000‰`) with unity `256/256` pixels (zero CPU pass), while `1..14%` parks hardware steady at `478‰` and scales the rendered dirty band in-place via an exact-black-preserving 4×4 Bayer-dithered SWAR RGB565 pass (`42/256` -> `~0.28 nits` optical under ST7703 $\gamma \approx 2.2$), promoting partial bands to full-screen on gain changes. Keep canonical volatile `bri_raw:<N|off>` bypassing `LightState` deduplication and sub-floor scaling for raw hardware duty sweeps. Lower automatic proportional standby floors in `resolve_screensaver_brightness()` and `resolve_bedtime_ambient_brightness()` to `0.01f` (`1%`), expand manual `screensaver_brightness` and HA `number.<slug>_bedtime_brightness` to `1..100%` (`step: 1%`), calibrate out-of-the-box brightness defaults across Protocol v1, cold-boot traits, and Studio Device Groups (`day_brightness: 80%` / `70%` Wearables, `manual_brightness: 70%`, `night_brightness: 20%` / `15%` Wearables, `bedtime_brightness: 5%`), default `bedtime_display` to `"Ambient Clock"` (unplugged battery Devices still turn `Screen Off`), remove pre-`D-137` software RGB darkening in `ClockRenderMode::Bedtime` so `col_slate`/`theme_primary`/`col_gold` stay legible at `1%`, let explicit manual screensaver triggers (`StandbyTrigger::Manual` / `manual_screensaver`) bypass Bedtime standby overrides to preview the configured style and `screensaver_brightness` directly, and clarify Studio copy for `screensaver_brightness = 0` and active Bedtime overrides.
- **Why:** Desk's AP3032 boost circuit exhibits a hard bistable `~1.3–1.5 mA` (`~15 nit`) switching cutoff across DC `FB`, `BL_EN`/`CTRL` PWM, and sub-RC burst PWM; pure `t^2.2` crushed `1..15%` into a flat floor dead-zone; AMOLED `LATTER_BRI_DCS_MIN = 10` and Remote `3‰` discarded their darkest usable hardware steps; `5%` standby/number floors blocked low-light dimming; pre-`D-137` Bedtime RGB darkening double-crushed `Ambient Clock` glyphs at `1%`; and evaluating `bedtime_active` ahead of `StandbyTrigger::Manual` caused Studio's `Preview` button to blank the screen during Bedtime Mode.
- **Rejected alternative:** Driving AP3032 below `474‰` or pulsing `BL_EN` / sub-RC `FB` (blacked out abruptly with thermal/unit dropout risk), allowing `0%` on the brightness slider while awake (leaves live touch targets active on an invisible screen), or switching every board to fixed cubic CIE L* without preserving per-technology gamma (`1.50` AMOLED vs `2.20` linear PWM).

### D-138: Two-Way Home Assistant `timer_list` Synchronization & Phantom-Ring Suppression (Amends D-042, D-057)
- **Decision:** Route all interactive touchscreen timer mutations (`Time → Timers` grid/detail Start, Pause, Resume, `+1m`, Reset/Cancel and Home Activity Card timer quick-toggle) through canonical `TimerAlarmController` methods (`toggle_slot_run`, `add_time_to_slot`, `reset_or_cancel_slot`), emitting the Protocol v1 `timer_action` RPC (`action`, `slot`, `timer_id`, `duration_sec`, `delta_sec`, `name`) so `ha-latter` (`coordinator/timer_sync.py`) mirrors mutations onto Home Assistant's native `timer_list.<device>_timers` entity (and cancels active/paused HA timers on Studio `cancel_timer`). Bind `EsphomeTimerList`'s echoed `VOICE_ASSISTANT_TIMER_STARTED` ULID into the originating slot via `MultiTimerSlot::pending_ha_adopt` without creating a duplicate slot, suppress `<= 1200 ms` rapid-tap same-state countdown jitter echoes in `upsert_voice_timer_slot`, require exact `timer_id` matching whenever non-empty so multiple simultaneous voice timers with the same name never overwrite each other, skip `timer_action` for Showcase-owned Slot 0 (`D-077`), and guard `on_va_timer_finished` against phantom/duplicate rings via 6-slot `cancelled_va_ids_` / `5 s` `finished_va_ids_` ring buffers and paused-slot suppression.
- **Why:** Home Assistant `2026.12` exposes `timer_list.<device>_timers` on every ESPHome voice satellite; previously, touchscreen-started timers were invisible to Assist voice queries and HA's Timer list card, while cancelling or pausing a voice/HA timer on the touchscreen left `EsphomeTimerList` ticking in HA until `on_va_timer_finished` phantom-woke the display and blasted the alarm.
- **Rejected alternative:** Piggybacking discrete mutations onto coalesced `timer_alarm_state` snapshots (loses rapid `+1m` and multi-slot transitions) or adding only a local phantom-ring drop without mirroring touchscreen edits back to Home Assistant's Timer list card and Assist intents.

### D-139: Same-Button Thumb-Roll Capture & Dense-Row Pass-2 Halo Enforcement (Amends D-011, D-019, D-049)
- **Decision:** Keep `TouchGestureState::record_move()` strict (`> 1.65 mm` latches `tap_cancelled`, cancelling hold/repeat) and let `try_commit_kinematic_swipe_()` commit any valid swipe/flick first; on `on_touch_up`, if `!swipe_committed`, `!long_press_fired`, `axis_lock != Slider`, `dur <= 360 ms`, `max_travel <= 3.80 mm`, and the stroke is monotonic (`max(|dx|, |dy|) + 0.60 mm >= max_travel`), recover a tap when `start_hit` is a discrete non-slider, non-backdrop `kHitTap` widget and release lands on `start_hit` or empty space (`end_hit == nullptr`) within `1.50 mm` of `start_hit`'s padded bounds (clamping dispatch coordinates inside `start_hit`). Enforce `D-019`'s `5.5 mm` (`min_row_hit_px`) Pass-2 `hit_pad` halo on `MusicListRowGeom` (`register_music_list_row_hits`) and `ui::list_row` / `ui::setting_cycle_row` / `ui::toggle_card_row`.
- **Why:** Single-handed thumb taps near curved edges (e.g., `MUSIC_NEXT_BTN` on a `466×466` round display) naturally roll `~2.5–3.3 mm` in `< 200 ms`, silently dropping whenever the view has no swipe on that axis; meanwhile `48 px` dense list rows registered `hit_pad = 0`, leaving 1-px dead gaps below row borders despite `D-019`'s `5.5 mm` floor.
- **Rejected alternative:** Globally loosening `tap_max()` in `record_move()` (would break long-press cancellation and allow aborted out-and-back swipes to misfire taps) or visually inflating dense list cards past `48 px` (reduces visible row density).

### D-140: Universal Bottom-Right Calendar `+` FAB & Wide Week Overflow Clearance (Amends D-108, Reinstates D-100)
- **Decision:** Remove `D-108`'s top-right subheader `+` carve-out (`use_top_right_add` / `reserve_right_add`) in `components/latter_ui/page_calendar.cpp` so `CAL_ADD_BTN` always renders as the bottom-right floating circular FAB (`compute_calendar_add_fab_geom()`) across all 4 Calendar tabs (`Overview`, `Day`, `Week`, `Month`) on every geometry, keeping the `< Period >` subheader strictly dedicated to period navigation. On Wide Week (`cal_wide_layout()`), cap the chip/overflow bottom (`col_bot`) of any column overlapping the FAB above `fab->cy - fab->vis_r - dp_px(4)` so 4 normal chips fit cleanly on `720×720`+ panels and `"+N more"` stays visible above the FAB on `5+`-event days; on Wide Month, clip FAB-overlapping date-cell hit boxes along whichever axis preserves the larger tappable area (cell `R5C6` is mathematically always a next-month spillover day).
- **Why:** Shrinking `+` to `cal_nav_btn_r()` and squeezing it onto the `< Period >` row crowded period navigation, reduced visual salience of the primary create action, and broke spatial muscle memory across tabs and devices; at bottom-right, the FAB never covers an in-month date cell on `720×720`+ Month views and sits cleanly below all 4 normal chips on Wide Week.
- **Rejected alternative:** Keeping `+` in the top-right subheader on Wide Week/Month (crowds `< Period >` and breaks cross-tab/cross-device consistency) or letting Wide Week Column 6 draw `"+N more"` underneath the FAB.

### D-141: Quick Actions Control Shade v2 Ergonomic Rhythm, Clean Brightness `%`, Volume Level Gauge, Voice Assist Tile & Labeled Screen Off Pill (Amends D-134)
- **Decision:** Upgrade `compute_quick_actions_geom()` (`include/ui_page_geoms.h`) and `overlay_quick_actions.cpp` with tiered vertical section breaks (`gap_section > gap_levels`), wider horizontal gutters (`tile_gap`, `pwr_gap`), and the canonical `460 dp` column cap so distinct functional groups (Levels, Modes & Assist, Power Stage) separate cleanly for both compact handhelds and arm's-length stationary panels. Remove verbose `"Auto · "` / `"Night · "` / `"Bed · "` prefixes from the Brightness slider so it displays only the crisp, never-truncated `"%d%%"` readout alongside a uniform full-size white `mdi:white-balance-sunny` icon (reserving `theme_primary` strictly for the slider fill/thumb and active toggles, and freeing ~48 dp of track travel). Add a centered AA rounded-capsule Volume Level Gauge bar directly beneath `"%d%%"` / `"Muted"` inside the `[ − | % | + ]` rocker well while preserving `−`/`+` step-and-repeat accuracy. Expand Row 2 to 3-up vertical icon-over-label tiles (`Bedtime`, `Do Not Disturb` / `DND`, and `Assist` via `WidgetId::QUICK_ASSIST_BTN` -> `UiHostCmd::START_VOICE_ASSISTANT`), using `theme_primary` accent border + solid icon + top-right active dot for ON toggles. Replace Battery's tiny unlabeled Screen Off circle with a full stadium `Screen Off` (`mdi:sleep`) pill (`~49%` of row width), a wider safety gap (`pwr_gap`), a shorter Slide-to-Hibernate track (`~51%`) showing `"Hibernate"` (auto-fitted via `ui::pick_fitting_font`) above three graduated left-to-right AA chevrons (`› › ›`, consumed progressively as the white-rimmed crimson thumb drags right), and a touch-down guard (`qwid == WidgetId::NONE && tx >= g.hib_x0 - dp_px(4)`) so tapping near Screen Off's right edge can never arm Hibernate via Pass-2 `hit_pad`; give Mains matching stadium action pills (`Screensaver` + `Screen Off`).
- **Why:** Flat `11–14 dp` vertical gaps and `10 dp` horizontal gutters left large top/bottom dead margins while crowding controls together at arm's length; `"Night · 20%"` truncated the percentage off the Brightness card; Volume lacked at-a-glance level feedback; and Battery's small unlabeled `mdi:power` orb sat 10 px from Hibernate's `14 px` left `hit_pad`, letting right-edge Screen Off taps silently arm Hibernate.
- **Rejected alternative:** Replacing the `[ − | % | + ]` Volume rocker with a drag slider (loses fine single-step accuracy) or adding a 5th vertical row for Voice Assist (cramps circular chords on `360×360` and `466×466` panels).

### D-142: Quick Actions Contextual Remote-Volume Target Switcher (`Option 1A`, Amends D-134, D-141)
- **Decision:** Keep Zone 1's single `[ Mute | − | % + bar | + ]` Volume Stepper Deck unchanged when idle or playing on the built-in speaker. Only while a controllable remote speaker is actively playing (`quick_actions_remote_vol_eligible()`: `!ms.is_local`, playing/buffering, and `(ms.media_caps == 0 || (ms.media_caps & (kMediaCapVolumeSet | kMediaCapVolumeMute)) != 0)`), solve a compact inline `ui::context_switcher_row` (`WidgetId::QUICK_VOL_TARGET_BTN`, trailing `mdi:swap-horizontal`) tightly above Zone 1 (`compute_quick_actions_geom(true)` preserving `gap_section > gap_levels` across all 9 geometries). Opening Quick Actions resets `qa_vol_force_local = false` so Zone 1 smart-defaults to the actively playing remote speaker (`mdi:speaker-wireless <Speaker Name> ⇄`, reusing `media_step_volume`, optimistic mute/unmute, half-step `.5%`, `kUnknownGlyph` blind-volume readout, and `schedule_qa_vol_band` partial-band echoes); tapping the switcher flips live between `<Remote Speaker>` and `This Device` (`mdi:speaker This Device ⇄`) for that shade session, automatically falling back to built-in volume if remote playback pauses or stops.
- **Why:** Pulling down Quick Actions and tapping `−` while music plays on a remote Area speaker previously adjusted the built-in speaker silently with no feedback, leaving average users believing volume was broken while still needing quick local speaker control without digging into Settings.
- **Rejected alternative:** Stacking two full-height volume bars (overflows compact `360×360R` / `410×502` / `320×480` vertical budgets below `5.5 mm` hit floors) or silently redirecting Zone 1 without a 1-tap flip back to `This Device` (blocks adjusting local speaker volume during background music).

## Known gaps

Nothing here contradicts a standing decision; these are the places the code doesn't fully reach it yet.

- Row-major loops, skipped scanlines, IPS row patterns and icon style are reviewed by hand.
