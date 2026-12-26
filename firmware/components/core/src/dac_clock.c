#include "dac_clock.h"

// fs * 64 * R * J = PLL (80 to 110 MHz) = fs * NDAC * MDAC * DOSR
bool dac_clock_for_rate(int hz, dac_clock_t *c)
{
    switch (hz) {
    case 44100: case 48000: *c = (dac_clock_t){1, 32, 8, 2, 128}; return true;
    case 32000:             *c = (dac_clock_t){1, 48, 12, 2, 128}; return true;
    case 22050: case 24000: *c = (dac_clock_t){2, 32, 8, 2, 256}; return true;
    case 16000:             *c = (dac_clock_t){2, 48, 12, 2, 256}; return true;
    case 11025: case 12000: *c = (dac_clock_t){4, 32, 8, 2, 512}; return true;
    case 8000:              *c = (dac_clock_t){4, 48, 12, 2, 512}; return true;
    }
    return false;
}
