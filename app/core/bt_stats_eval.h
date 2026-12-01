// SPDX-License-Identifier: MIT
// bt_stats_eval: each Bluetooth grid stat's value from the car (bt_stats.h's table). Apart from the table so the UI's
// own builds (the screenshots) take the table without the car's derivations.
#pragma once
#include "bt_stats.h"
#include "state.h"

// Each stat's value from the car now (NAN: not pushed, or out of its bounds). BU_ONOFF / BU_OPEN: 0 or 1.
void bt_stats_eval(const car_t *c, float out[BS_COUNT]);
