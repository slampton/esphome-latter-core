#pragma once

#include "ui_types.h"

namespace latter_ui {

extern const uint8_t kLunarAlbedo256[256][256];

void render_lunar_halo(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, bool is_fog_mist,
                       double moon_cycle = 0.5);
void render_lunar_disc(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, double cycle);
void render_radiant_sun_orb(Rgb565Surface &it, int sun_cx, int sun_cy, int r_core, bool is_bright_sky);

}  // namespace latter_ui
