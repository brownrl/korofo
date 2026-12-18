#pragma once

#include "driver/i2c_master.h"

struct KoRoFoInput {
    bool home;
    bool clean_screen;
    bool touch;
    unsigned x, y;
};

bool touch_input_init(i2c_master_bus_handle_t bus);
bool touch_input_take(KoRoFoInput &event);
