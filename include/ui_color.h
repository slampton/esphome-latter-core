#pragma once

// ==============================================================================
// Latter UI Pure C++20 Color Value, Glass Variant & Chrome Tokens (include/ui_color.h)
// Pure C++20 UI leaf — zero ESPHome, HAL, or runtime-state includes.
// Seamlessly interoperates with external RGB types (e.g. esphome::Color) via
// structural templates without including ESPHome headers.
// ==============================================================================

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>

#include "latter_traits.h"

namespace latter_ui {

struct UiColor {
  uint8_t r{0};
  uint8_t g{0};
  uint8_t b{0};
  uint8_t w{0};

  constexpr UiColor() noexcept = default;
  constexpr UiColor(uint8_t red, uint8_t green, uint8_t blue, uint8_t white = 0) noexcept
      : r(red), g(green), b(blue), w(white) {}
  constexpr explicit UiColor(uint32_t hex_rgb) noexcept
      : r(static_cast<uint8_t>((hex_rgb >> 16) & 0xFFU)),
        g(static_cast<uint8_t>((hex_rgb >> 8) & 0xFFU)),
        b(static_cast<uint8_t>(hex_rgb & 0xFFU)),
        w(0) {}

  template <typename ExtColorT>
    requires(!std::is_same_v<std::remove_cvref_t<ExtColorT>, UiColor> &&
             requires(const ExtColorT &c) {
               static_cast<uint8_t>(c.r);
               static_cast<uint8_t>(c.g);
               static_cast<uint8_t>(c.b);
             })
  constexpr UiColor(const ExtColorT &c) noexcept
      : r(static_cast<uint8_t>(c.r)),
        g(static_cast<uint8_t>(c.g)),
        b(static_cast<uint8_t>(c.b)),
        w([&]() constexpr noexcept -> uint8_t {
          if constexpr (requires { static_cast<uint8_t>(c.w); }) {
            return static_cast<uint8_t>(c.w);
          } else {
            return 0U;
          }
        }()) {}

  template <typename ExtColorT>
    requires(!std::is_same_v<std::remove_cvref_t<ExtColorT>, UiColor> &&
             std::is_constructible_v<ExtColorT, uint8_t, uint8_t, uint8_t, uint8_t> &&
             requires(const ExtColorT &c) { c.r; c.g; c.b; })
  constexpr operator ExtColorT() const noexcept {
    return ExtColorT(r, g, b, w);
  }

  constexpr bool is_on() const noexcept { return (r | g | b | w) != 0U; }

  friend constexpr bool operator==(UiColor a, UiColor b) noexcept {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.w == b.w;
  }
  friend constexpr bool operator!=(UiColor a, UiColor b) noexcept { return !(a == b); }

  static const UiColor BLACK;
  static const UiColor WHITE;
};

inline constexpr UiColor UiColor::BLACK{0, 0, 0, 0};
inline constexpr UiColor UiColor::WHITE{255, 255, 255, 0};
inline constexpr UiColor kColorOff{0, 0, 0, 0};

using Color = UiColor;

// Type-erased mutable color target slot (accepts UiColor* on host and esphome::Color* in YAML).
struct UiThemeSlot {
  void *ptr{nullptr};
  void (*assign_fn)(void *, UiColor) noexcept {nullptr};

  constexpr UiThemeSlot() noexcept = default;
  constexpr UiThemeSlot(std::nullptr_t) noexcept {}

  template <typename ColorT>
    requires requires(ColorT &dst) {
      dst.r = uint8_t{0};
      dst.g = uint8_t{0};
      dst.b = uint8_t{0};
    }
  UiThemeSlot(ColorT *target) noexcept
      : ptr(static_cast<void *>(target)),
        assign_fn(target != nullptr ? +[](void *raw, UiColor c) noexcept {
          auto *dst = static_cast<ColorT *>(raw);
          dst->r = c.r;
          dst->g = c.g;
          dst->b = c.b;
          if constexpr (requires { dst->w = uint8_t{0}; }) {
            dst->w = c.w;
          }
        } : nullptr) {}

  constexpr explicit operator bool() const noexcept { return ptr != nullptr && assign_fn != nullptr; }
  friend constexpr bool operator==(const UiThemeSlot &s, std::nullptr_t) noexcept { return !static_cast<bool>(s); }
  friend constexpr bool operator!=(const UiThemeSlot &s, std::nullptr_t) noexcept { return static_cast<bool>(s); }

  void assign(UiColor c) const noexcept {
    if (ptr != nullptr && assign_fn != nullptr) assign_fn(ptr, c);
  }
};

// Universal 2-Tier Neutral Smoked Glass Material System (D-037, D-041):
//   Clear        -> kChromeGlassTint(22, 27, 36), fixed backdrop-invariant 37.5-45.3% frosted template (96..116/256)
//   ReadableDark -> kChromeModalBg(16, 20, 28), ~81-95% floor (208..244/256) reserved for high-opacity opt-in
enum class GlassVariant : uint8_t {
  Clear = 0,
  ReadableDark = 1,
};

// Canonical static palette tokens (single source of truth; only theme_primary is runtime-mutable in gui.yaml, D-124).
inline constexpr UiColor kPalBg{0x000000U};
inline constexpr UiColor kPalBlack{0x000000U};
inline constexpr UiColor kPalWhite{0xFFFFFFU};
inline constexpr UiColor kPalSilver{0xC0C0C0U};      // 11.5:1 bright neutral silver (sub-headers, active subtitles, horology)
inline constexpr UiColor kPalSlate{0x9E9E9EU};       //  7.8:1 muted neutral slate (secondary text, back labels, empty states)
inline constexpr UiColor kPalGray{0x616161U};        //  3.4:1 disabled text only
inline constexpr UiColor kPalDarkGray{0x212121U};    //  1.3:1 dark inactive fills / rings
inline constexpr UiColor kPalGold{0xC59B27U};        //  8.1:1 highlights, paused timers, Offline pill
inline constexpr UiColor kPalWarmGold{0xA88424U};    //  6.0:1 muted brass gold
inline constexpr UiColor kPalSolarisGold{0xFFDC1EU}; // 15.5:1 motion-only kinetic gold (D-021)
inline constexpr UiColor kPalCyan{0x456E8AU};        //  3.9:1 steel/slate blue (large text/icons/fills)
inline constexpr UiColor kPalAccentCyan{0x1EC8E6U};  // 10.5:1 motion-only kinetic cyan (D-021)
inline constexpr UiColor kPalGreen{0x529668U};       //  5.6:1 calibrated sage green (>= 4.5:1)
inline constexpr UiColor kPalOrange{0xB85C24U};      //  4.6:1 urgent small text
inline constexpr UiColor kPalRed{0xE06A5EU};         //  6.1:1 calibrated vermilion coral (>= 4.5:1)
inline constexpr UiColor kPalMagenta{0x8E4A7DU};     //  3.0:1 antique mauve (large text/icons/fills)

// Shared chrome color tokens (docs/device-ui-design.md).
inline constexpr UiColor kChromeShadow{0, 0, 0};
inline constexpr UiColor kChromeHomePill{175, 190, 210};
inline constexpr UiColor kChromeTrack{30, 38, 50};
inline constexpr UiColor kChromeTrackBorder{50, 62, 78};
inline constexpr UiColor kChromeBarTrack{16, 20, 27};
inline constexpr UiColor kChromePipInactive{95, 112, 134};
inline constexpr UiColor kChromeGlassSheen{255, 255, 255};
#if LATTER_PANEL_IPS
// IPS backlight bleed reduces black-level separation; lift dark card/glass chrome subtly
// while preserving >= 4.5:1 WCAG AA contrast across all 24 foreground text tokens.
inline constexpr UiColor kChromeCardBorder{48, 58, 74};
inline constexpr UiColor kChromeGlassTint{27, 33, 44};
inline constexpr UiColor kChromeCardBgOn{26, 33, 42};
inline constexpr UiColor kChromeCardBgOff{19, 24, 31};
inline constexpr UiColor kChromeCardBrdOn{64, 76, 94};
inline constexpr UiColor kChromeCardBrdOff{42, 50, 64};
#else
inline constexpr UiColor kChromeCardBorder{38, 46, 58};
inline constexpr UiColor kChromeGlassTint{22, 27, 36};
inline constexpr UiColor kChromeCardBgOn{24, 30, 38};
inline constexpr UiColor kChromeCardBgOff{15, 18, 24};
inline constexpr UiColor kChromeCardBrdOn{52, 62, 78};
inline constexpr UiColor kChromeCardBrdOff{34, 40, 50};
#endif
inline constexpr UiColor kChromeDangerBg{34, 18, 22};
inline constexpr UiColor kChromeModalBg{16, 20, 28};
inline constexpr UiColor kChromeKeyBg{20, 25, 33};
inline constexpr UiColor kChromeKeyBrd{44, 54, 68};
inline constexpr UiColor kChromeWheelInnerRing{70, 82, 96};
inline constexpr UiColor kChromeWheelOuterRing{42, 50, 62};
inline constexpr UiColor kChromeMuted{140, 152, 168};
inline constexpr UiColor kChromeSubtle{128, 140, 156};

// Canonical Light Inspector color-temperature slider bounds (Kelvin, matches ha-latter actions.py).
inline constexpr int kLightKelvinMin = 2000;
inline constexpr int kLightKelvinMax = 6500;
inline constexpr int kLightKelvinMid = 3800;
inline constexpr UiColor kChromeLightFill{92, 68, 22};
inline constexpr UiColor kChromeCoverFill{34, 68, 96};
inline constexpr UiColor kChromeFanFill{24, 76, 64};
inline constexpr UiColor kChromeFanAccent{48, 196, 156};
inline constexpr UiColor kChromeTeleIce{185, 225, 255};
inline constexpr UiColor kChromeWarmKelvin{255, 168, 72};
inline constexpr UiColor kChromeCoolKelvin{185, 222, 255};
inline constexpr UiColor kChromeKelvinWarm{255, 154, 64};
inline constexpr UiColor kChromeKelvinNeutral{255, 242, 224};
inline constexpr UiColor kChromeKelvinCool{194, 226, 255};
inline constexpr UiColor kChromeSliderThumb{250, 252, 255};
inline constexpr UiColor kChromeSliderThumbRing{18, 24, 34};
inline constexpr UiColor kChromeLightRailTrack{34, 42, 54};
inline constexpr UiColor kChromeLightSwatchWarm{255, 179, 71};
inline constexpr UiColor kChromeLightSwatchCoral{255, 107, 107};
inline constexpr UiColor kChromeLightSwatchSky{72, 202, 228};
inline constexpr UiColor kChromeLightSwatchViolet{155, 93, 229};
// Sun Arc tokens (D-108)
inline constexpr UiColor kChromeSunHorizon{214, 224, 238};
inline constexpr UiColor kChromeSunArcTrack{158, 174, 198};
inline constexpr UiColor kChromeSunArcGold{255, 206, 78};
inline constexpr UiColor kChromeSunArcGlow{255, 184, 64};
inline constexpr UiColor kChromeSunNadir{138, 186, 255};
inline constexpr UiColor kChromeSunGlowCore{255, 246, 214};
inline constexpr UiColor kChromeSunGlowHalo{255, 204, 88};
// Thermal Forecast Bar tokens (D-108)
inline constexpr UiColor kChromeThermalBlue{72, 160, 255};
inline constexpr UiColor kChromeThermalCyan{64, 208, 218};
inline constexpr UiColor kChromeThermalGold{252, 210, 74};
inline constexpr UiColor kChromeThermalAmber{255, 158, 60};
inline constexpr UiColor kChromeThermalOrange{248, 96, 56};
inline constexpr UiColor kChromeThermalTrack{28, 36, 48};
// Multi-Tone Layered Weather Icon tokens (D-108)
inline constexpr UiColor kChromeWxSun{255, 204, 56};
inline constexpr UiColor kChromeWxSunHalo{255, 230, 128};
inline constexpr UiColor kChromeWxCloudTop{240, 246, 254};
inline constexpr UiColor kChromeWxCloudShade{174, 190, 212};
inline constexpr UiColor kChromeWxRain{92, 186, 255};
inline constexpr UiColor kChromeWxSnow{226, 242, 255};
inline constexpr UiColor kChromeWxBolt{255, 216, 68};
inline constexpr UiColor kChromeWxFog{188, 200, 218};
inline constexpr UiColor kChromeWxMoon{216, 230, 252};
inline constexpr UiColor kChromeDegSilver{204, 214, 228};
inline constexpr UiColor kChromeDayGold{255, 198, 58};
inline constexpr UiColor kChromeNightBlue{147, 197, 253};
inline constexpr UiColor kChromeNightGlow{214, 232, 255};
inline constexpr UiColor kChromeRgbRed{255, 95, 95};
inline constexpr UiColor kChromeRgbGreen{90, 225, 135};
inline constexpr UiColor kChromeRgbBlue{95, 165, 255};
inline constexpr UiColor kChromeGridBg{14, 18, 24};
inline constexpr UiColor kChromeCaptionBg{10, 14, 20};
inline constexpr UiColor kChromeDwellTrack{48, 56, 72};
inline constexpr UiColor kChromePlayGlyph{245, 248, 252};
inline constexpr UiColor kChromePauseGlyph{12, 16, 22};

inline UiColor hsv_to_rgb(float h, float s, float v) noexcept {
  h = h - static_cast<float>(static_cast<int>(h));
  if (h < 0.0f) h += 1.0f;
  float r = v, g = v, b = v;
  if (s > 0.0f) {
    const float h6 = h * 6.0f;
    const int sector = static_cast<int>(h6);
    const float f = h6 - static_cast<float>(sector);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (sector % 6) {
      case 0: r = v; g = t; b = p; break;
      case 1: r = q; g = v; b = p; break;
      case 2: r = p; g = v; b = t; break;
      case 3: r = p; g = q; b = v; break;
      case 4: r = t; g = p; b = v; break;
      default: r = v; g = p; b = q; break;
    }
  }
  return {static_cast<uint8_t>(r * 255.0f),
          static_cast<uint8_t>(g * 255.0f),
          static_cast<uint8_t>(b * 255.0f)};
}

inline UiColor lerp_color(UiColor a, UiColor b, float k) noexcept {
  if (k <= 0.0f) return a;
  if (k >= 1.0f) return b;
  return {static_cast<uint8_t>(a.r + (b.r - a.r) * k),
          static_cast<uint8_t>(a.g + (b.g - a.g) * k),
          static_cast<uint8_t>(a.b + (b.b - a.b) * k)};
}

inline UiColor scale_color(UiColor c, float scale) noexcept {
  if (scale <= 0.0f) return kChromeShadow;
  if (scale >= 1.0f) return c;
  return {static_cast<uint8_t>(c.r * scale),
          static_cast<uint8_t>(c.g * scale),
          static_cast<uint8_t>(c.b * scale)};
}

// Smooth 3-stop Planckian Kelvin color (2000K warm candle -> 3800K pure warm white -> 6500K daylight).
inline UiColor kelvin_to_planckian_color(int kelvin) noexcept {
  const int k = (kelvin < 1800) ? 1800 : ((kelvin > 7500) ? 7500 : kelvin);
  if (k <= kLightKelvinMid) {
    const float t = static_cast<float>(k - kLightKelvinMin) /
                    static_cast<float>(kLightKelvinMid - kLightKelvinMin);
    return lerp_color(kChromeKelvinWarm, kChromeKelvinNeutral, (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t));
  }
  const float t = static_cast<float>(k - kLightKelvinMid) /
                  static_cast<float>(kLightKelvinMax - kLightKelvinMid);
  return lerp_color(kChromeKelvinNeutral, kChromeKelvinCool, (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t));
}

// Smooth 5-stop Thermal Range color from Fahrenheit temperature (<=32F blue .. >=96F orange).
inline UiColor thermal_temp_color(float temp_f) noexcept {
  if (temp_f <= 32.0f) return kChromeThermalBlue;
  if (temp_f <= 52.0f) return lerp_color(kChromeThermalBlue, kChromeThermalCyan, (temp_f - 32.0f) / 20.0f);
  if (temp_f <= 70.0f) return lerp_color(kChromeThermalCyan, kChromeThermalGold, (temp_f - 52.0f) / 18.0f);
  if (temp_f <= 84.0f) return lerp_color(kChromeThermalGold, kChromeThermalAmber, (temp_f - 70.0f) / 14.0f);
  if (temp_f <= 98.0f) return lerp_color(kChromeThermalAmber, kChromeThermalOrange, (temp_f - 84.0f) / 14.0f);
  return kChromeThermalOrange;
}

// Trait-gated IPS panel color compensation (D-091):
// WLED-backlit IPS panels (~65-72% NTSC, blue phosphor spike, backlight floor) render
// unmanaged sRGB visibly paler and lemon-shifted compared to wide-gamut (~DCI-P3) AMOLED.
// Rec.709-luma-preserving vibrance + warm-highlight overflow redistribution keeps pure
// neutrals (R==G==B) bit-identical, preserves low-chroma dark slate chrome lifted above
// for IPS backlight bleed, and maintains >= 4.5:1 WCAG AA contrast across all 24 UI tokens.
inline constexpr UiColor map_panel_color_ips(UiColor c) noexcept {
  const int r = static_cast<int>(c.r);
  const int g = static_cast<int>(c.g);
  const int b = static_cast<int>(c.b);
  const int mx = (r >= g) ? ((r >= b) ? r : b) : ((g >= b) ? g : b);
  const int mn = (r <= g) ? ((r <= b) ? r : b) : ((g <= b) ? g : b);
  const int delta = mx - mn;
  if (delta <= 0) return c;

  constexpr int kBoostQ8 = 72;   // +28% peak vibrance at low-to-mid saturation
  constexpr int kRolloffQ8 = 72; // gentle taper near full saturation to preserve smooth gradients
  constexpr int kWarmQ4 = 12;    // warm-overflow G trim when saturated R clips >255
  constexpr int kLowChromaFloor = 24;

  const int sat_q8 = (delta << 8) / mx;
  const int chroma_ramp = (delta >= kLowChromaFloor) ? 256 : ((delta << 8) / kLowChromaFloor);
  int eff_q8 = (kBoostQ8 * (256 - ((sat_q8 * kRolloffQ8) >> 8))) >> 8;
  eff_q8 = (eff_q8 * chroma_ramp) >> 8;
  const int scale_q8 = 256 + eff_q8;

  const int y = (54 * r + 183 * g + 19 * b + 128) >> 8;
  auto scale_ch = [&](int ch) constexpr noexcept -> int {
    const int d = ch - y;
    const int s = d * scale_q8;
    return y + ((s >= 0 ? (s + 128) : (s - 128)) / 256);
  };
  int ro = scale_ch(r);
  int go = scale_ch(g);
  int bo = scale_ch(b);
  if (ro > 255 && r >= g && g > b) {
    go -= ((ro - 255) * kWarmQ4) >> 4;
  }
  auto clamp_u8 = [](int v) constexpr noexcept -> uint8_t {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
  };
  return UiColor{clamp_u8(ro), clamp_u8(go), clamp_u8(bo), c.w};
}

inline constexpr UiColor map_panel_color(UiColor c) noexcept {
#if LATTER_PANEL_IPS
  return map_panel_color_ips(c);
#else
  return c;
#endif
}

inline constexpr void map_panel_color_ips_q88(uint32_t &r88, uint32_t &g88, uint32_t &b88) noexcept {
  const int r = static_cast<int>(r88);
  const int g = static_cast<int>(g88);
  const int b = static_cast<int>(b88);
  const int mx = (r >= g) ? ((r >= b) ? r : b) : ((g >= b) ? g : b);
  const int mn = (r <= g) ? ((r <= b) ? r : b) : ((g <= b) ? g : b);
  const int delta = mx - mn;
  if (delta <= 0) return;

  constexpr int kMaxQ88 = 255 << 8;
  constexpr int kBoostQ8 = 72;
  constexpr int kRolloffQ8 = 72;
  constexpr int kWarmQ4 = 12;
  constexpr int kLowChromaFloorQ88 = 24 << 8;

  const int sat_q8 = (delta << 8) / mx;
  const int chroma_ramp = (delta >= kLowChromaFloorQ88) ? 256 : ((delta << 8) / kLowChromaFloorQ88);
  int eff_q8 = (kBoostQ8 * (256 - ((sat_q8 * kRolloffQ8) >> 8))) >> 8;
  eff_q8 = (eff_q8 * chroma_ramp) >> 8;
  const int scale_q8 = 256 + eff_q8;

  const int y = (54 * r + 183 * g + 19 * b + 128) >> 8;
  auto scale_ch = [&](int ch) constexpr noexcept -> int {
    const int d = ch - y;
    const int s = d * scale_q8;
    return y + ((s >= 0 ? (s + 128) : (s - 128)) / 256);
  };
  int ro = scale_ch(r);
  int go = scale_ch(g);
  int bo = scale_ch(b);
  if (ro > kMaxQ88 && r >= g && g > b) {
    go -= ((ro - kMaxQ88) * kWarmQ4) >> 4;
  }
  auto clamp_q88 = [](int v) constexpr noexcept -> uint32_t {
    return static_cast<uint32_t>(v < 0 ? 0 : (v > kMaxQ88 ? kMaxQ88 : v));
  };
  r88 = clamp_q88(ro);
  g88 = clamp_q88(go);
  b88 = clamp_q88(bo);
}

inline constexpr void map_panel_color_q88(uint32_t &r88, uint32_t &g88, uint32_t &b88) noexcept {
#if LATTER_PANEL_IPS
  map_panel_color_ips_q88(r88, g88, b88);
#else
  (void)r88;
  (void)g88;
  (void)b88;
#endif
}

inline constexpr uint16_t map_panel_rgb565_ips(uint16_t raw565) noexcept {
  const uint8_t r5 = static_cast<uint8_t>((raw565 >> 11) & 0x1FU);
  const uint8_t g6 = static_cast<uint8_t>((raw565 >> 5) & 0x3FU);
  const uint8_t b5 = static_cast<uint8_t>(raw565 & 0x1FU);
  const UiColor m = map_panel_color_ips(UiColor{
      static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
      static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
      static_cast<uint8_t>((b5 << 3) | (b5 >> 2)),
  });
  return static_cast<uint16_t>(((static_cast<uint16_t>(m.r) & 0xF8U) << 8) |
                               ((static_cast<uint16_t>(m.g) & 0xFCU) << 3) |
                               (static_cast<uint16_t>(m.b) >> 3));
}

inline constexpr uint16_t map_panel_rgb565(uint16_t raw565) noexcept {
#if LATTER_PANEL_IPS
  return map_panel_rgb565_ips(raw565);
#else
  return raw565;
#endif
}

inline constexpr UiColor rgb24_to_ui_color(uint32_t rgb) noexcept {
  return UiColor{static_cast<uint8_t>((rgb >> 16) & 0xFFU),
                 static_cast<uint8_t>((rgb >> 8) & 0xFFU),
                 static_cast<uint8_t>(rgb & 0xFFU)};
}

// Contrast-safe glyph polarity for solid inverted badges and dock orbs:
// perceptual luminance (299*R + 587*G + 114*B) >= 128000 -> dark shadow glyph, else crisp white.
inline constexpr UiColor inverted_badge_glyph_color(UiColor disc_c) noexcept {
  const int lum = 299 * static_cast<int>(disc_c.r) +
                  587 * static_cast<int>(disc_c.g) +
                  114 * static_cast<int>(disc_c.b);
  return (lum >= 128000) ? kChromeShadow : kPalWhite;
}

inline void apply_custom_rgb_slot(uint32_t rgb, UiThemeSlot out_primary) noexcept {
  out_primary.assign(rgb24_to_ui_color(rgb));
}

inline std::string format_hex_rgb(uint32_t rgb) {
  char buf[12];
  std::snprintf(buf, sizeof(buf), "#%06lX", static_cast<unsigned long>(rgb & 0xFFFFFFUL));
  return std::string(buf);
}

inline float &color_wheel_hue_deg() noexcept {
  static float h = 210.0f;
  return h;
}

inline float &color_wheel_sat() noexcept {
  static float s = 0.78f;
  return s;
}

}  // namespace latter_ui
