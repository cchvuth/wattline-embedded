// SPDX-License-Identifier: MIT
// bt_stats_eval: the Bluetooth grid's figures (bt_stats_eval.h). Where derive.c already makes a figure (bounds checked,
// units turned) it is used as is; the rest straight from the Commander's fields.
#include "bt_stats_eval.h"
#include <math.h>
#include <string.h>

static bool raw(const car_t *c, int f, int64_t *v) {
  if (f < 0 || f >= BT_FIELDS || !c->p.bt.has[f] || !c->p.bt.is_int[f]) return false;
  *v = c->p.bt.v[f];
  return true;
}
static bool zig(const car_t *c, int f, int64_t *v) {   // sint32 comes zigzagged
  if (!raw(c, f, v)) return false;
  *v = (*v >> 1) ^ -(*v & 1);
  return true;
}
static float u(const car_t *c, int f, double scale) { int64_t v; return raw(c, f, &v) ? (float)(v * scale) : NAN; }
static float z(const car_t *c, int f, double scale) { int64_t v; return zig(c, f, &v) ? (float)(v * scale) : NAN; }
static float coolant(const car_t *c, int f) {   // zigzag; 0.5 °C, -40 (unverified: 131 / 127 / 120 parked read 25.5 / 23.5 / 20)
  int64_t v;
  return zig(c, f, &v) && v > 0 && v < 255 ? (float)(v * 0.5 - 40) : NAN;
}
static float on(const car_t *c, int f) { int64_t v; return raw(c, f, &v) ? (v != 0 ? 1.0f : 0.0f) : NAN; }
static float lamp(const car_t *c, int f) {   // two LightStatus nibbles, 1 is ON
  int64_t v;
  return raw(c, f, &v) ? ((v & 15) == 1 || (v >> 4 & 15) == 1 ? 1.0f : 0.0f) : NAN;
}
static float d(double v) { return isnan(v) ? NAN : (float)v; }   // derive.c's figures: NUL is a NAN

static float real(const car_t *c, int f) {   // a double (wire type 1) or float (5) field; a varint taken as is
  if (f < 0 || f >= BT_FIELDS || !c->p.bt.has[f]) return NAN;
  uint64_t b = (uint64_t)c->p.bt.v[f];
  if (c->p.bt.wt[f] == 1) return NAN;   // (pb_next skips doubles: nothing kept to read)
  if (c->p.bt.wt[f] == 5) { uint32_t w = (uint32_t)b; float x; memcpy(&x, &w, sizeof x); return x; }
  return c->p.bt.is_int[f] ? (float)c->p.bt.v[f] : NAN;
}

void bt_stats_eval(const car_t *c, float out[BS_COUNT]) {
  for (int i = 0; i < BS_COUNT; i++) out[i] = NAN;
  double mi = c->kph ? 1.609344 : 1;   // miles to the display unit
  out[BS_SOC] = d(c->soc_pct);
  out[BS_RANGE] = d(car_range(c));
  out[BS_PACK_NEW] = d(c->pack_new_kwh);
  out[BS_PACK_NOW] = d(c->pack_kwh);
  out[BS_PACK_LEFT] = d(c->pack_left_kwh);
  out[BS_BUFFER] = d(c->pack_buffer_kwh);
  out[BS_IDEAL_LEFT] = u(c, 31, 0.02);
  if (!isnan(c->pack_new_kwh) && !isnan(c->pack_kwh) && c->pack_new_kwh > 0)
    out[BS_DEGRADATION] = (float)fmax(0, (1 - c->pack_kwh / c->pack_new_kwh) * 100);
  out[BS_CELL_MAX] = d(c->cell_v_max);
  out[BS_CELL_MIN] = d(c->cell_v_min);
  if (!isnan(c->cell_v_max) && !isnan(c->cell_v_min)) {
    out[BS_CELL_AVG] = (float)((c->cell_v_max + c->cell_v_min) / 2);
    out[BS_IMBALANCE] = (float)((c->cell_v_max - c->cell_v_min) * 1000);
  }
  out[BS_CELL_TMAX] = z(c, 41, 0.5);
  out[BS_CELL_TMIN] = z(c, 42, 0.5);
  int64_t x;
  out[BS_HEATING] = raw(c, 49, &x) ? (x == 1 ? 1.0f : 0.0f) : NAN;   // as derive.c's pack_heating
  out[BS_INLET_PT] = coolant(c, 38);
  out[BS_INLET_BATT] = coolant(c, 39);
  out[BS_INLET_TARGET] = coolant(c, 40);

  float v = u(c, 28, 0.01), a = z(c, 29, -0.1);   // the current's sign flipped: a draw positive
  out[BS_PACK_V] = v;
  out[BS_PACK_A] = a;
  if (!isnan(v) && !isnan(a)) out[BS_POWER] = v * a / 1000;
  else if (c->wifi_live) out[BS_POWER] = d(c->pack_kw);   // the grid with WiFi live ("always"): the stream's
  out[BS_MAX_DISCHARGE] = u(c, 33, 0.01);
  out[BS_MAX_REGEN] = d(c->regen_max_kw);
  out[BS_LV_V] = z(c, 77, 0.01);   // the charging group's three are zigzagged
  out[BS_LV_A] = z(c, 78, 0.1);
  out[BS_HV_V] = z(c, 79, 0.1);
  out[BS_AC_TOTAL] = u(c, 45, 0.001);   // Wh
  out[BS_DC_TOTAL] = u(c, 46, 0.001);
  out[BS_REGEN_TOTAL] = u(c, 47, 0.001);
  out[BS_USED_TOTAL] = u(c, 48, 0.001);

  bool wl = c->wifi_live;   // with WiFi live the car state has these from the stream (the grid "always")
  if (c->p.bt.has[61] || wl) out[BS_SPEED] = d(c->speed);
  out[BS_FRONT_KW] = c->car && c->car->rwd ? NAN : d(c->front_kw);
  out[BS_REAR_KW] = d(c->rear_kw);
  out[BS_PEDAL] = d(c->pedal_pct);
  out[BS_REGEN_LEVEL] = u(c, 67, 1);
  out[BS_STATOR_F] = c->car && c->car->rwd ? NAN : z(c, 58, 1);
  out[BS_STATOR_R] = z(c, 59, 1);
  if (c->gear) out[BS_GEAR] = (float)c->gear;
  if (c->p.bt.has[65] || wl) out[BS_BRAKE] = c->braking ? 1.0f : 0.0f;

  out[BS_OUTSIDE] = d(c->outside_c);
  out[BS_CABIN] = d(c->cabin_c1);
  out[BS_FAN] = u(c, 88, 1);
  out[BS_HVAC] = on(c, 91);
  out[BS_AC] = on(c, 102);
  out[BS_RECIRC] = raw(c, 101, &x) ? ((x & 0x7f) == 1 ? 1.0f : 0.0f) : wl ? (c->hvac_on && c->recirc_on ? 1.0f : 0.0f) : NAN;
  if (c->p.bt.has[98] || wl) out[BS_DEFOG] = c->defog ? (c->defog[3] == 'R' ? 2.0f : 1.0f) : 0.0f;
  for (int i = 0; i < 5; i++) out[BS_SEAT_FL + i] = u(c, 93 + i, 1);
  out[BS_COOL_FL] = u(c, 103, 1);
  out[BS_COOL_FR] = u(c, 104, 1);
  out[BS_WHEEL_HEAT] = u(c, 99, 1);
  out[BS_VENT_WINDOWS] = on(c, 92);
  out[BS_REAR_VENT] = on(c, 100);
  out[BS_BIOWEAPON] = on(c, 89);

  if (raw(c, 105, &x)) out[BS_AUTOPILOT] = (float)x;
  out[BS_SPEED_LIMIT] = d(c->speed_limit);
  out[BS_FOLLOW] = u(c, 109, 1);
  if (c->hands_on >= 0 && c->p.bt.has[108]) out[BS_HANDS_ON] = (float)c->hands_on;
  out[BS_BLIND_L] = c->p.bt.has[106] || wl ? (c->blind_l ? 1.0f : 0.0f) : NAN;
  out[BS_BLIND_R] = c->p.bt.has[107] || wl ? (c->blind_r ? 1.0f : 0.0f) : NAN;

  const bool door[6] = {c->door_fl, c->door_fr, c->door_rl, c->door_rr, c->frunk, c->trunk};
  for (int i = 0; i < 6; i++) out[BS_DOOR_FL + i] = c->p.bt.has[113 + i] || wl ? (door[i] ? 1.0f : 0.0f) : NAN;
  out[BS_LOCKED] = on(c, 119);
  out[BS_LOW_BEAM] = lamp(c, 81);
  out[BS_HIGH_BEAM] = lamp(c, 82);
  out[BS_DRL] = lamp(c, 80);
  out[BS_FOG_F] = lamp(c, 83);
  out[BS_FOG_R] = lamp(c, 84);
  out[BS_PARK_LIGHTS] = lamp(c, 85);
  out[BS_WIPER] = u(c, 74, 1);

  const double tp[4] = {c->tp_fl, c->tp_fr, c->tp_rl, c->tp_rr};
  for (int i = 0; i < 4; i++) {
    out[BS_TYRE_FL + i] = d(tp[i]);
    out[BS_BRAKE_FL + i] = d(c->brake_temp_c[i]);
  }

  out[BS_NAV_DIST] = real(c, 7) * (float)mi;   // the route's fields come as floats (the car's API)
  out[BS_NAV_MIN] = real(c, 8);
  out[BS_NAV_PCT] = real(c, 9);
  out[BS_NAV_DELAY] = real(c, 10);
  out[BS_VOLUME] = u(c, 21, 1);
  out[BS_TRACK_LEN] = u(c, 19, 1);
  out[BS_TRACK_AT] = u(c, 20, 1);
  out[BS_BRIGHTNESS] = d(c->display_brightness);
}

