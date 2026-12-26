// TLV320DAC3100 clock tree, run from the I2S bit clock (64 x sample rate).
#pragma once
#include <stdbool.h>

typedef struct { int r, j, ndac, mdac, dosr; } dac_clock_t;     // PLL P = 1, D = 0

bool dac_clock_for_rate(int hz, dac_clock_t *c);
