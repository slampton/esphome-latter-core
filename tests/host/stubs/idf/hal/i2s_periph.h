#pragma once
typedef struct { int mck_out_sig; } i2s_signal_conn_t;
inline constexpr i2s_signal_conn_t i2s_periph_signal[2] = {{23}, {24}};
