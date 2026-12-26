#include "hw.h"

static i2c_master_dev_handle_t dev;

void battery_init(i2c_master_bus_handle_t bus)
{
    i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x36, .scl_speed_hz = 400000};
    if (i2c_master_probe(bus, 0x36, 100) == ESP_OK) i2c_master_bus_add_device(bus, &cfg, &dev);
}

static bool rd(uint8_t reg, uint16_t *v)
{
    uint8_t b[2];
    if (!dev || i2c_master_transmit_receive(dev, &reg, 1, b, 2, 100) != ESP_OK) return false;
    *v = b[0] << 8 | b[1];
    return true;
}

bool battery_read(int *pct, int *mv, bool *charging)
{
    uint16_t vcell, soc, crate;
    if (!rd(0x02, &vcell) || !rd(0x04, &soc) || !rd(0x16, &crate)) return false;
    *mv = vcell * 5 / 64;                               // 78.125 uV per bit
    *pct = soc >> 8;
    if (*pct > 100) *pct = 100;
    *charging = (int16_t)crate > 5;                     // 0.208 % per hour per bit
    return *mv > 2500;                                  // otherwise no battery fitted
}
