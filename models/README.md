# Wake word models

Latter builds load every micro_wake_word model from this folder (`https://raw.githubusercontent.com/slampton/esphome-latter-core/main/models/<name>.json`, like the sounds; CI points it at the commit under test), so firmware builds never depend on github.com's `/raw/` download path.

| Model | Source | License |
|---|---|---|
| okay_nabu (`20241226.3`) | [kahrendt/microWakeWord](https://github.com/kahrendt/microWakeWord/releases/tag/okay_nabu_20241226.3) release `okay_nabu_20241226.3` (matching Home Assistant Voice PE), copied byte-for-byte | Apache License 2.0 |
| hey_jarvis, hey_mycroft, vad | [esphome/micro-wake-word-models](https://github.com/esphome/micro-wake-word-models) `models/v2/`, copied byte-for-byte | Apache License 2.0 |

The SHA-256 of each file is listed next to the `micro_wake_word:` block in `modules/voice_assistant.yaml`.

## Updating

On every ESPHome release intake, compare `okay_nabu` against `kahrendt/microWakeWord` releases / `esphome/home-assistant-voice-pe` (not the older single-language `models/v2/okay_nabu`), and compare `hey_jarvis`, `hey_mycroft`, and `vad` against `esphome/micro-wake-word-models` `models/v2/`. If upstream changed, copy both files, update the hashes in `modules/voice_assistant.yaml`, and note the change in the release notes.
