#pragma once

#include "ui_types.h"

namespace latter_ui {

void render_lunar_halo(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, bool is_fog_mist);
void render_lunar_disc(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, double cycle);

}  // namespace latter_ui
