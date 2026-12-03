// SPDX-License-Identifier: MIT
// bt_stats: the Bluetooth grid's figures (bt_stats.h). Where derive.c already makes a figure (bounds checked, units
// turned) it is used as is; the rest straight from the Commander's fields.
#include "bt_stats.h"
#include <math.h>
#include <string.h>

const char *const bt_group_name[BG_GROUPS] = {"Battery", "Energy", "Drive", "Climate", "Driver assist", "Body",
                                              "Tyres and brakes", "Route", "Media", "Car"};

#define S(k, n, l, g, u, d, lo, hi) {k, n, l, g, u, d, lo, hi}
const bt_stat_t bt_stats[BS_COUNT] = {
  [BS_SOC] = S("soc", "Battery level", "BATTERY", BG_BATTERY, BU_PCT, 0, 0, 100),
  [BS_RANGE] = S("range", "Range", "RANGE", BG_BATTERY, BU_DIST, 0, 0, 600),
  [BS_PACK_NEW] = S("pack_new", "Capacity when new", "NEW", BG_BATTERY, BU_KWH, 1, 0, 110),
  [BS_PACK_NOW] = S("pack_now", "Usable capacity", "USABLE", BG_BATTERY, BU_KWH, 1, 0, 110),
  [BS_PACK_LEFT] = S("pack_left", "Energy left", "LEFT", BG_BATTERY, BU_KWH, 1, 0, 110),
  [BS_BUFFER] = S("buffer", "Energy buffer", "BUFFER", BG_BATTERY, BU_KWH, 1, 0, 6),
  [BS_IDEAL_LEFT] = S("ideal_left", "Ideal energy left", "IDEAL", BG_BATTERY, BU_KWH, 1, 0, 110),
  [BS_DEGRADATION] = S("degradation", "Degradation", "DEGRAD.", BG_BATTERY, BU_PCT, 1, 0, 30),
  [BS_CELL_MAX] = S("cell_max", "Highest cell", "CELL MAX", BG_BATTERY, BU_V, 3, 3.0f, 4.2f),
  [BS_CELL_MIN] = S("cell_min", "Lowest cell", "CELL MIN", BG_BATTERY, BU_V, 3, 3.0f, 4.2f),
  [BS_CELL_AVG] = S("cell_avg", "Average cell", "CELL AVG", BG_BATTERY, BU_V, 3, 3.0f, 4.2f),
  [BS_IMBALANCE] = S("imbalance", "Cell imbalance", "IMBALANCE", BG_BATTERY, BU_MV, 0, 0, 50),
  [BS_CELL_TMAX] = S("cell_tmax", "Warmest cells", "CELLS MAX", BG_BATTERY, BU_C, 1, -10, 50),
  [BS_CELL_TMIN] = S("cell_tmin", "Coldest cells", "CELLS MIN", BG_BATTERY, BU_C, 1, -10, 50),
  [BS_HEATING] = S("heating", "Battery heating", "HEATING", BG_BATTERY, BU_ONOFF, 0, 0, 1),
  [BS_INLET_PT] = S("inlet_pt", "Powertrain inlet", "PT INLET", BG_BATTERY, BU_C, 1, -10, 60),
  [BS_INLET_BATT] = S("inlet_batt", "Battery inlet", "BAT INLET", BG_BATTERY, BU_C, 1, -10, 60),
  [BS_INLET_TARGET] = S("inlet_target", "Battery inlet target", "INLET TGT", BG_BATTERY, BU_C, 1, -10, 60),

  [BS_POWER] = S("power", "Battery power", "POWER", BG_ENERGY, BU_KW, 0, -100, 300),
  [BS_PACK_V] = S("pack_v", "Battery voltage", "PACK V", BG_ENERGY, BU_V, 1, 250, 420),
  [BS_PACK_A] = S("pack_a", "Battery current", "PACK A", BG_ENERGY, BU_A, 0, -300, 900),
  [BS_MAX_DISCHARGE] = S("max_discharge", "Most power now", "MAX OUT", BG_ENERGY, BU_KW, 0, 0, 400),
  [BS_MAX_REGEN] = S("max_regen", "Most regen now", "MAX REGEN", BG_ENERGY, BU_KW, 0, 0, 120),
  [BS_LV_V] = S("lv_v", "12 V voltage", "12 V", BG_ENERGY, BU_V, 1, 11, 16),
  [BS_LV_A] = S("lv_a", "12 V current", "12 V A", BG_ENERGY, BU_A, 1, 0, 60),
  [BS_HV_V] = S("hv_v", "High-voltage bus", "HV BUS", BG_ENERGY, BU_V, 1, 250, 420),
  [BS_AC_TOTAL] = S("ac_total", "Charged on AC, total", "AC TOTAL", BG_ENERGY, BU_KWH, 0, 0, 100000),
  [BS_DC_TOTAL] = S("dc_total", "Charged on DC, total", "DC TOTAL", BG_ENERGY, BU_KWH, 0, 0, 100000),
  [BS_REGEN_TOTAL] = S("regen_total", "Regenerated, total", "REGEN TOT", BG_ENERGY, BU_KWH, 0, 0, 100000),
  [BS_USED_TOTAL] = S("used_total", "Used, total", "USED TOT", BG_ENERGY, BU_KWH, 0, 0, 100000),

  [BS_SPEED] = S("speed", "Speed", "SPEED", BG_DRIVE, BU_SPEED, 0, 0, 200),
  [BS_FRONT_KW] = S("front_kw", "Front motor", "FRONT", BG_DRIVE, BU_KW, 0, -100, 200),
  [BS_REAR_KW] = S("rear_kw", "Rear motor", "REAR", BG_DRIVE, BU_KW, 0, -100, 300),
  [BS_PEDAL] = S("pedal", "Accelerator", "PEDAL", BG_DRIVE, BU_PCT, 0, 0, 100),
  [BS_REGEN_LEVEL] = S("regen_level", "Regen level", "REGEN", BG_DRIVE, BU_PCT, 0, 0, 100),
  [BS_STATOR_F] = S("stator_f", "Front motor temperature", "FRONT TEMP", BG_DRIVE, BU_C, 0, 0, 150),
  [BS_STATOR_R] = S("stator_r", "Rear motor temperature", "REAR TEMP", BG_DRIVE, BU_C, 0, 0, 150),
  [BS_GEAR] = S("gear", "Gear", "GEAR", BG_DRIVE, BU_WORD, 0, 0, 0),
  [BS_BRAKE] = S("brake", "Brake pedal", "BRAKE", BG_DRIVE, BU_ONOFF, 0, 0, 1),

  [BS_OUTSIDE] = S("outside", "Outside", "OUTSIDE", BG_CLIMATE, BU_C, 0, -20, 40),
  [BS_CABIN] = S("cabin", "Cabin", "CABIN", BG_CLIMATE, BU_C, 1, -10, 50),
  [BS_FAN] = S("fan", "Fan speed", "FAN", BG_CLIMATE, BU_LEVEL, 0, 0, 11),
  [BS_HVAC] = S("hvac", "Climate", "CLIMATE", BG_CLIMATE, BU_ONOFF, 0, 0, 1),
  [BS_AC] = S("ac", "A/C", "A/C", BG_CLIMATE, BU_ONOFF, 0, 0, 1),
  [BS_RECIRC] = S("recirc", "Recirculation", "RECIRC", BG_CLIMATE, BU_ONOFF, 0, 0, 1),
  [BS_DEFOG] = S("defog", "Defrost", "DEFROST", BG_CLIMATE, BU_WORD, 0, 0, 0),
  [BS_SEAT_FL] = S("seat_fl", "Seat heater, driver", "SEAT L", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_SEAT_FR] = S("seat_fr", "Seat heater, passenger", "SEAT R", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_SEAT_RL] = S("seat_rl", "Seat heater, rear left", "REAR L", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_SEAT_RC] = S("seat_rc", "Seat heater, rear middle", "REAR MID", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_SEAT_RR] = S("seat_rr", "Seat heater, rear right", "REAR R", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_COOL_FL] = S("cool_fl", "Seat cooling, driver", "COOL L", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_COOL_FR] = S("cool_fr", "Seat cooling, passenger", "COOL R", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_WHEEL_HEAT] = S("wheel_heat", "Wheel heater", "WHEEL", BG_CLIMATE, BU_LEVEL, 0, 0, 3),
  [BS_VENT_WINDOWS] = S("vent_windows", "Windows vented", "VENTED", BG_CLIMATE, BU_ONOFF, 0, 0, 1),
  [BS_REAR_VENT] = S("rear_vent", "Rear vents", "REAR VENT", BG_CLIMATE, BU_ONOFF, 0, 0, 1),
  [BS_BIOWEAPON] = S("bioweapon", "Bioweapon defence", "BIOWEAPON", BG_CLIMATE, BU_ONOFF, 0, 0, 1),

  [BS_AUTOPILOT] = S("autopilot", "Autopilot", "AUTOPILOT", BG_ASSIST, BU_WORD, 0, 0, 0),
  [BS_SPEED_LIMIT] = S("speed_limit", "Speed limit", "LIMIT", BG_ASSIST, BU_SPEED, 0, 0, 200),
  [BS_FOLLOW] = S("follow", "Following distance", "FOLLOW", BG_ASSIST, BU_LEVEL, 0, 1, 7),
  [BS_HANDS_ON] = S("hands_on", "Hands on wheel", "HANDS", BG_ASSIST, BU_LEVEL, 0, 0, 10),
  [BS_BLIND_L] = S("blind_l", "Blind spot, left", "BLIND L", BG_ASSIST, BU_ONOFF, 0, 0, 1),
  [BS_BLIND_R] = S("blind_r", "Blind spot, right", "BLIND R", BG_ASSIST, BU_ONOFF, 0, 0, 1),

  [BS_DOOR_FL] = S("door_fl", "Driver's door", "DOOR FL", BG_BODY, BU_OPEN, 0, 0, 1),
  [BS_DOOR_FR] = S("door_fr", "Passenger's door", "DOOR FR", BG_BODY, BU_OPEN, 0, 0, 1),
  [BS_DOOR_RL] = S("door_rl", "Rear left door", "DOOR RL", BG_BODY, BU_OPEN, 0, 0, 1),
  [BS_DOOR_RR] = S("door_rr", "Rear right door", "DOOR RR", BG_BODY, BU_OPEN, 0, 0, 1),
  [BS_FRUNK] = S("frunk", "Frunk", "FRUNK", BG_BODY, BU_OPEN, 0, 0, 1),
  [BS_TRUNK] = S("trunk", "Trunk", "TRUNK", BG_BODY, BU_OPEN, 0, 0, 1),
  [BS_LOCKED] = S("locked", "Locked", "LOCKED", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_LOW_BEAM] = S("low_beam", "Low beam", "LOW", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_HIGH_BEAM] = S("high_beam", "High beam", "HIGH", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_DRL] = S("drl", "Daytime lights", "DRL", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_FOG_F] = S("fog_f", "Front fog lights", "FOG F", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_FOG_R] = S("fog_r", "Rear fog light", "FOG R", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_PARK_LIGHTS] = S("park_lights", "Parking lights", "PARK", BG_BODY, BU_ONOFF, 0, 0, 1),
  [BS_WIPER] = S("wiper", "Wipers", "WIPER", BG_BODY, BU_LEVEL, 0, 0, 5),

  [BS_TYRE_FL] = S("tyre_fl", "Tyre, front left", "TYRE FL", BG_WHEELS, BU_BAR, 1, 1.5f, 3.5f),
  [BS_TYRE_FR] = S("tyre_fr", "Tyre, front right", "TYRE FR", BG_WHEELS, BU_BAR, 1, 1.5f, 3.5f),
  [BS_TYRE_RL] = S("tyre_rl", "Tyre, rear left", "TYRE RL", BG_WHEELS, BU_BAR, 1, 1.5f, 3.5f),
  [BS_TYRE_RR] = S("tyre_rr", "Tyre, rear right", "TYRE RR", BG_WHEELS, BU_BAR, 1, 1.5f, 3.5f),
  [BS_BRAKE_FL] = S("brake_fl", "Brake, front left", "BRAKE FL", BG_WHEELS, BU_C, 0, 0, 400),
  [BS_BRAKE_FR] = S("brake_fr", "Brake, front right", "BRAKE FR", BG_WHEELS, BU_C, 0, 0, 400),
  [BS_BRAKE_RL] = S("brake_rl", "Brake, rear left", "BRAKE RL", BG_WHEELS, BU_C, 0, 0, 400),
  [BS_BRAKE_RR] = S("brake_rr", "Brake, rear right", "BRAKE RR", BG_WHEELS, BU_C, 0, 0, 400),

  [BS_NAV_DIST] = S("nav_dist", "Distance to go", "TO GO", BG_ROUTE, BU_DIST, 0, 0, 500),
  [BS_NAV_MIN] = S("nav_min", "Time to go", "TIME", BG_ROUTE, BU_MIN, 0, 0, 300),
  [BS_NAV_PCT] = S("nav_pct", "Battery at arrival", "ARRIVAL", BG_ROUTE, BU_PCT, 0, 0, 100),
  [BS_NAV_DELAY] = S("nav_delay", "Traffic delay", "DELAY", BG_ROUTE, BU_MIN, 0, 0, 60),

  [BS_VOLUME] = S("volume", "Volume", "VOLUME", BG_MEDIA, BU_LEVEL, 0, 0, 11),
  [BS_TRACK_LEN] = S("track_len", "Track length", "LENGTH", BG_MEDIA, BU_SEC, 0, 0, 600),
  [BS_TRACK_AT] = S("track_at", "Track position", "PLAYED", BG_MEDIA, BU_SEC, 0, 0, 600),

  [BS_BRIGHTNESS] = S("brightness", "Car screen brightness", "SCREEN", BG_CAR, BU_PCT, 0, 0, 100),
};

const uint8_t bt_stat_fields[BS_COUNT][5] = {
  [BS_SOC] = {35, 36, 37, 111}, [BS_RANGE] = {112}, [BS_PACK_NEW] = {34}, [BS_PACK_NOW] = {35}, [BS_PACK_LEFT] = {36},
  [BS_BUFFER] = {37}, [BS_IDEAL_LEFT] = {31}, [BS_DEGRADATION] = {34, 35}, [BS_CELL_MAX] = {43}, [BS_CELL_MIN] = {44},
  [BS_CELL_AVG] = {43, 44}, [BS_IMBALANCE] = {43, 44}, [BS_CELL_TMAX] = {41}, [BS_CELL_TMIN] = {42}, [BS_HEATING] = {49},
  [BS_INLET_PT] = {38}, [BS_INLET_BATT] = {39}, [BS_INLET_TARGET] = {40},
  [BS_POWER] = {28, 29}, [BS_PACK_V] = {28}, [BS_PACK_A] = {29}, [BS_MAX_DISCHARGE] = {33}, [BS_MAX_REGEN] = {32},
  [BS_LV_V] = {77}, [BS_LV_A] = {78}, [BS_HV_V] = {79}, [BS_AC_TOTAL] = {45}, [BS_DC_TOTAL] = {46}, [BS_REGEN_TOTAL] = {47},
  [BS_USED_TOTAL] = {48},
  [BS_SPEED] = {61}, [BS_FRONT_KW] = {51}, [BS_REAR_KW] = {53}, [BS_PEDAL] = {62}, [BS_REGEN_LEVEL] = {67},
  [BS_STATOR_F] = {58}, [BS_STATOR_R] = {59}, [BS_GEAR] = {66}, [BS_BRAKE] = {65},
  [BS_OUTSIDE] = {27}, [BS_CABIN] = {159}, [BS_FAN] = {88}, [BS_HVAC] = {91}, [BS_AC] = {102}, [BS_RECIRC] = {101},
  [BS_DEFOG] = {98}, [BS_SEAT_FL] = {93}, [BS_SEAT_FR] = {94}, [BS_SEAT_RL] = {95}, [BS_SEAT_RC] = {96}, [BS_SEAT_RR] = {97},
  [BS_COOL_FL] = {103}, [BS_COOL_FR] = {104}, [BS_WHEEL_HEAT] = {99}, [BS_VENT_WINDOWS] = {92}, [BS_REAR_VENT] = {100},
  [BS_BIOWEAPON] = {89},
  [BS_AUTOPILOT] = {105}, [BS_SPEED_LIMIT] = {110}, [BS_FOLLOW] = {109}, [BS_HANDS_ON] = {108}, [BS_BLIND_L] = {106},
  [BS_BLIND_R] = {107},
  [BS_DOOR_FL] = {113}, [BS_DOOR_FR] = {114}, [BS_DOOR_RL] = {115}, [BS_DOOR_RR] = {116}, [BS_FRUNK] = {117},
  [BS_TRUNK] = {118}, [BS_LOCKED] = {119}, [BS_LOW_BEAM] = {81}, [BS_HIGH_BEAM] = {82}, [BS_DRL] = {80, 85},
  [BS_FOG_F] = {83}, [BS_FOG_R] = {84}, [BS_PARK_LIGHTS] = {85}, [BS_WIPER] = {74},
  [BS_TYRE_FL] = {132}, [BS_TYRE_FR] = {133}, [BS_TYRE_RL] = {134}, [BS_TYRE_RR] = {135}, [BS_BRAKE_FL] = {125},
  [BS_BRAKE_FR] = {126}, [BS_BRAKE_RL] = {127}, [BS_BRAKE_RR] = {128},
  [BS_NAV_DIST] = {7}, [BS_NAV_MIN] = {8}, [BS_NAV_PCT] = {9}, [BS_NAV_DELAY] = {10},
  [BS_VOLUME] = {21}, [BS_TRACK_LEN] = {19}, [BS_TRACK_AT] = {20}, [BS_BRIGHTNESS] = {24},
};

int bt_stat_find(const char *key) {
  for (int i = 0; i < BS_COUNT; i++)
    if (!strcmp(bt_stats[i].key, key)) return i;
  return -1;
}

const char *bt_stat_word(int stat, float v) {
  if (isnan(v)) return "";
  switch (stat) {
  case BS_GEAR: { static char g[2]; g[0] = (char)v, g[1] = 0; return g; }
  case BS_AUTOPILOT: return v == 1 ? "TACC" : v == 2 || v == 3 ? "AUTOPILOT" : "OFF";
  case BS_DEFOG: return v == 2 ? "DEFROST" : v == 1 ? "DEFOG" : "OFF";
  default: return "";
  }
}

void bt_sit_init(bt_sit_t *t) { t->cand = t->settled = -1, t->cand_at = 0; }

int bt_situation(bt_sit_t *t, const float *gs, bool live, int64_t now) {
  float g = gs[BS_GEAR], pw = gs[BS_POWER];
  int raw = -1;   // not known now (no data, the gear between): nothing settles, nothing is lost
  if (live && !isnan(g)) {
    char c = (char)g;
    if (c == 'P') raw = !isnan(pw) && pw < -1 ? BT_SIT_CHARGE : BT_SIT_PARK;
    else if (c == 'D' || c == 'R' || c == 'N') raw = BT_SIT_DRIVE;
  }
  if (raw != t->cand) t->cand = raw, t->cand_at = now;
  if (t->cand < 0 || t->cand == t->settled || now - t->cand_at < (t->cand == BT_SIT_CHARGE ? 10000 : 2000)) return -1;
  return t->settled = t->cand;
}
