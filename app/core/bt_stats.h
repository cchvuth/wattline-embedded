// SPDX-License-Identifier: MIT
// bt_stats: every figure the Commander's Bluetooth carries on its own, one row each, for the Bluetooth grid's widgets
// (docs/GRID.md). Fields per the public protocol notes (github.com/niklaswa/S3XYCommander, MIT); scales as derive.c's
// where it decodes the same field, else as those notes give them.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// The unit a value is in, and so how the UI shows it: speeds and distances come in the display unit (car_t's kph),
// temperatures in °C and pressures in bar (the UI turns them into °F and psi when the owner picked those).
enum { BU_NONE, BU_PCT, BU_KW, BU_KWH, BU_V, BU_A, BU_MV, BU_C, BU_SPEED, BU_DIST, BU_MIN, BU_BAR, BU_LEVEL, BU_ONOFF,
       BU_OPEN, BU_WORD, BU_SEC, BU_UNITS };
// The groups, in the add list's order.
enum { BG_BATTERY, BG_ENERGY, BG_DRIVE, BG_CLIMATE, BG_ASSIST, BG_BODY, BG_WHEELS, BG_ROUTE, BG_MEDIA, BG_CAR, BG_GROUPS };
extern const char *const bt_group_name[BG_GROUPS];

typedef struct {
  const char *key;      // saved in the grid's layout: never renamed
  const char *name;     // the add list's and a 2x1's label
  const char *label;    // a 1x1's label (short)
  uint8_t group, unit, dec;   // dec: decimals shown
  float lo, hi;         // a bar's and a gauge's range, in the value's unit (°C / bar / the display unit)
} bt_stat_t;

enum {
  // battery
  BS_SOC, BS_RANGE, BS_PACK_NEW, BS_PACK_NOW, BS_PACK_LEFT, BS_BUFFER, BS_IDEAL_LEFT, BS_DEGRADATION, BS_CELL_MAX,
  BS_CELL_MIN, BS_CELL_AVG, BS_IMBALANCE, BS_CELL_TMAX, BS_CELL_TMIN, BS_HEATING, BS_INLET_PT, BS_INLET_BATT,
  BS_INLET_TARGET,
  // energy
  BS_POWER, BS_PACK_V, BS_PACK_A, BS_MAX_DISCHARGE, BS_MAX_REGEN, BS_LV_V, BS_LV_A, BS_HV_V, BS_AC_TOTAL, BS_DC_TOTAL,
  BS_REGEN_TOTAL, BS_USED_TOTAL,
  // drive
  BS_SPEED, BS_FRONT_KW, BS_REAR_KW, BS_PEDAL, BS_REGEN_LEVEL, BS_STATOR_F, BS_STATOR_R, BS_GEAR, BS_BRAKE,
  // climate
  BS_OUTSIDE, BS_CABIN, BS_FAN, BS_HVAC, BS_AC, BS_RECIRC, BS_DEFOG, BS_SEAT_FL, BS_SEAT_FR, BS_SEAT_RL, BS_SEAT_RC,
  BS_SEAT_RR, BS_COOL_FL, BS_COOL_FR, BS_WHEEL_HEAT, BS_VENT_WINDOWS, BS_REAR_VENT, BS_BIOWEAPON,
  // driver assist
  BS_AUTOPILOT, BS_SPEED_LIMIT, BS_FOLLOW, BS_HANDS_ON, BS_BLIND_L, BS_BLIND_R,
  // body
  BS_DOOR_FL, BS_DOOR_FR, BS_DOOR_RL, BS_DOOR_RR, BS_FRUNK, BS_TRUNK, BS_LOCKED, BS_LOW_BEAM, BS_HIGH_BEAM, BS_DRL,
  BS_FOG_F, BS_FOG_R, BS_PARK_LIGHTS, BS_WIPER,
  // wheels
  BS_TYRE_FL, BS_TYRE_FR, BS_TYRE_RL, BS_TYRE_RR, BS_BRAKE_FL, BS_BRAKE_FR, BS_BRAKE_RL, BS_BRAKE_RR,
  // route
  BS_NAV_DIST, BS_NAV_MIN, BS_NAV_PCT, BS_NAV_DELAY,
  // media
  BS_VOLUME, BS_TRACK_LEN, BS_TRACK_AT,
  // car
  BS_BRIGHTNESS,
  BS_COUNT
};
extern const bt_stat_t bt_stats[BS_COUNT];
// The Commander fields each stat is made from (0 ends a list): what the grid subscribes to for it.
extern const uint8_t bt_stat_fields[BS_COUNT][5];

// A stat by its key (the grid's saved layout), -1 none.
int bt_stat_find(const char *key);
// A BU_WORD stat's word for its value ("D", "AUTOPILOT"), "" none.
const char *bt_stat_word(int stat, float v);
