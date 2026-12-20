## Summary

<!-- Briefly describe what this PR changes and why. Link any related issues or ha-latter PRs. -->

## Target Branch & Verification

- [ ] Base branch is **`dev`** (never directly against `main`).
- [ ] `python tools/verify_core.py` passes cleanly (static/DAG checks, Python tools, syntax matrices, and 9-geometry C++20 host tests).
- [ ] `python tools/check_boards.py --release --check-docs` passes cleanly (if touching `boards/`, `devices/`, or hardware facts).
- [ ] `ruff check components tools` passes cleanly (if touching Python components or tools).

## Architectural Checklist

- [ ] **Capability traits & zero legacy:** Core C++/YAML branches strictly on `LATTER_*` / `LATTER_DRV_*` capability traits and `UiLayout` geometry (no hardcoded product names, board filenames, or backward-compatibility shims).
- [ ] **Zero-cycle boundaries:** `latter_core` and `latter_beacon` do not include `ui_*.h` or reference `latter_ui::`; `include/ui_*.h` stays host-compilable (only `ui_esphome_display.h` includes ESPHome/HAL headers).
- [ ] **Terminology:** Uses standard IT / Home Assistant terms (`System`, `Sites`, `Areas`, `Devices`, `Roles`, `Policies`, `Bridges`).
- [ ] **Generated files & Protocol v1:** Any `protocol/latter_v1.json` edits were regenerated via `python tools/gen_protocol.py` (never hand-edited `include/latter_protocol.h` or `components/latter_ui/ui_mdi.cpp`).
- [ ] **DCO Sign-off:** All commits include a `Signed-off-by:` trailer (`git commit -s`) per [`CONTRIBUTING.md`](../CONTRIBUTING.md).

## Hardware / Testing Notes

<!-- List any boards tested on hardware (SKU + ESP32-P4 silicon rev if applicable) and relevant [PROF:*] or serial log observations. -->
