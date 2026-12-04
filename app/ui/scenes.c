/* The app's demo scenes (wattline test/dash_shot_test.dart), as the values the dash shows. The derived figures
 * (range in km, kWh, arrival, climate draw, degradation) are what the app works out from each scene's frames. */
#include "scenes.h"
#include <math.h>
#include <string.h>

static void car(dash_state_t *s) /* _car(): live on WiFi, the Commander ready, DRL on, tyres, the pack */
{
	dash_state_blank(s);
	s->live = s->wifi_live = true;
	s->wifi = WIFI_LIVE;
	s->bt = BT_LEAN;
	s->drl = true;
	s->tyre_psi[0] = s->tyre_psi[1] = s->tyre_psi[3] = 2.6f * 14.5038f;
	s->tyre_psi[2] = 2.65f * 14.5038f;
	s->degradation_pct = (1 - 81.76f / 84) * 100;
	s->imbalance_mv = (3.902f - 3.898f) * 1000;
	s->car = DASH_CAR_Y7;
}
static void seen(dash_state_t *s) { s->cabin = true; }
static void buckle(dash_state_t *s, const int *seats, int n)
{
	for (int i = 0; i < n; i++) s->seat[seats[i]] = DS_SEAT_BUCKLED;
}
#define BUCKLE(s, ...) buckle(s, (const int[]){__VA_ARGS__}, sizeof((const int[]){__VA_ARGS__}) / sizeof(int))
#define TEXT(dst, src) strncpy(dst, src, sizeof dst - 1)

static void cold_morning(dash_state_t *s)
{
	car(s);
	s->speed = 38, s->gear = 'D', s->front_kw = -3, s->rear_kw = -18, s->pedal_pct = 0;
	s->soc_pct = 64, s->range = 193 * 1.609344f, s->speed_limit = 50, s->ap = AP_READY;
	s->ind_r = true, s->low_beam = true, s->outside_c = -1.5f, s->washer_low = true;
	s->grip = GRIP_SLIPPERY, s->drl = true, s->high_beam = true; /* every lamp lit: the lights row at its widest */
	TEXT(s->defog, "DEFOG");
	s->pack_temp_c = 3.5f, s->pack_heating = true, s->regen_cap_kw = 24;
	s->draws = true, s->climate_kw = 2.9f, s->lv_kw = 14.63f * 54.6f / 1000, s->other_kw = 1.5f; /* the pack heating */
	s->pack_kw = -380 * 41.6f / 1000; /* 0x132: 41.6 A into the pack at 380 V */
	s->recirc = true, s->co2_ppm = 1650;
	s->cabin_c[0] = 21, s->cabin_c[1] = 19, s->cabin_c[2] = 16;
	TEXT(s->fan[0], "MED"), TEXT(s->fan[1], "MED");
	seen(s);
	BUCKLE(s, DS_SEAT_D, DS_SEAT_P, DS_SEAT_2L, DS_SEAT_2C, DS_SEAT_2R, DS_SEAT_3R);
	s->seat[DS_SEAT_3L] = DS_SEAT_UNBUCKLED;
	s->route = true, s->nav_minutes = 14;
	TEXT(s->arrive_clock, "1:30 AM");
	s->route_kwh = 50.62f - 47.9f, s->arrive_range = 293, s->range_drop = 18, s->arrive_pct = 57, s->pct_drop = 7;
	s->g_shown = true, s->g_long = -0.1f, s->g_lat = 0.02f;
	s->g_peak_accel = 0.18f, s->g_peak_brake = 0.22f, s->g_peak_lat = 0.15f;
}

static void highway_cruise(dash_state_t *s)
{
	car(s);
	s->speed = 108, s->gear = 'D', s->front_kw = 18, s->rear_kw = 24, s->pedal_pct = 0;
	s->soc_pct = 71, s->range = 214 * 1.609344f, s->speed_limit = 110;
	s->ap = AP_HOLD, s->ap_nag_ms = 6500, s->cruise_set = 110, s->follow_gap = 3; /* AUTOPILOT, hands-on nag 3: its chime 6.5 s off */
	s->low_beam = true, s->outside_c = 4.5f, s->pack_temp_c = 24;
	s->draws = true, s->climate_kw = 1.7f, s->co2_ppm = 820;
	s->lv_kw = 14.63f * 54.6f / 1000, s->other_kw = 3.4f - 1.7f - 14.63f * 54.6f / 1000; /* 3.4 kW besides the motors */
	s->pack_kw = 400 * 113.5f / 1000; /* 0x132: the pack at 400 V, 113.5 A */
	s->cabin_c[0] = 22, s->cabin_c[1] = 21, s->cabin_c[2] = 20;
	TEXT(s->fan[0], "4"), TEXT(s->fan[1], "HIGH");
	seen(s);
	BUCKLE(s, DS_SEAT_D, DS_SEAT_P);
	s->route = true, s->nav_minutes = 96;
	TEXT(s->arrive_clock, "2:52 AM");
	s->route_kwh = 50.62f - 38, s->arrive_range = 252, s->range_drop = 93, s->arrive_pct = 44, s->pct_drop = 27;
	s->g_shown = true, s->g_long = 0.02f, s->g_lat = 0.12f;
	s->g_peak_accel = 0.31f, s->g_peak_brake = 0.42f, s->g_peak_lat = 0.28f;
}

static void city_turn(dash_state_t *s)
{
	car(s);
	s->speed = 27, s->gear = 'D', s->front_kw = -9, s->rear_kw = -41, s->pedal_pct = 0;
	s->braking = true, s->brake_pct = 30, s->ind_l = true, s->blind_r = true;
	s->brake_nm[0] = 140, s->brake_nm[1] = 130, s->brake_nm[2] = 50, s->brake_nm[3] = 40; /* the fronts do most of it */
	s->steer_deg = 150, s->steer_lines = true; /* into the turn */
	s->soc_pct = 52, s->range = 158 * 1.609344f, s->speed_limit = 50, s->ap = AP_READY;
	s->low_beam = true, s->outside_c = 12, s->pack_temp_c = 27, s->regen_cap_kw = 84, s->co2_ppm = 640;
	s->cabin_c[0] = 21, s->cabin_c[1] = 21, s->cabin_c[2] = 21;
	TEXT(s->fan[0], "AUTO"), TEXT(s->fan[1], "LOW");
	seen(s);
	BUCKLE(s, DS_SEAT_D, DS_SEAT_P, DS_SEAT_2L, DS_SEAT_2R);
	s->g_shown = true, s->g_long = -0.24f, s->g_lat = -0.05f;
	s->g_peak_accel = 0.35f, s->g_peak_brake = 0.29f, s->g_peak_lat = 0.21f;
}

static void rear_motor(dash_state_t *s)
{
	car(s);
	seen(s);
	s->high_beam = true, s->car = DASH_CAR_Y5, s->rwd = true;
	s->speed = 64, s->gear = 'D', s->rear_kw = 23, s->pedal_pct = 18;
	s->soc_pct = 77, s->range = 231 * 1.609344f, s->speed_limit = 70, s->ap = AP_READY;
	s->outside_c = 16, s->pack_temp_c = 29, s->regen_cap_kw = 70;
	s->cabin_c[0] = 20, s->cabin_c[1] = 20, s->cabin_c[2] = 19;
	TEXT(s->fan[0], "2"), TEXT(s->fan[1], "OFF");
	BUCKLE(s, DS_SEAT_D, DS_SEAT_P, DS_SEAT_2R);
}

static void model_3(dash_state_t *s)
{
	car(s);
	seen(s);
	s->car = DASH_CAR_3, s->low_beam = true, s->braking = true, s->ind_l = true;
	s->speed = 23, s->gear = 'D', s->front_kw = -8, s->rear_kw = -14, s->brake_pct = 40;
	s->brake_nm[0] = 230, s->brake_nm[1] = 220, s->brake_nm[2] = 100, s->brake_nm[3] = 90;
	s->soc_pct = 64, s->range = 198 * 1.609344f, s->speed_limit = 50, s->outside_c = 9;
	s->cabin_c[0] = 21, s->cabin_c[1] = 21;
	TEXT(s->fan[0], "3"), TEXT(s->fan[1], "OFF");
	BUCKLE(s, DS_SEAT_D, DS_SEAT_P);
	s->seat[DS_SEAT_2L] = DS_SEAT_UNBUCKLED;
}

static void model_y_l(dash_state_t *s)
{
	car(s);
	seen(s);
	s->car = DASH_CAR_YL, s->low_beam = true, s->braking = true, s->ind_r = true;
	s->speed = 31, s->gear = 'D', s->front_kw = 6, s->rear_kw = 11;
	s->soc_pct = 71, s->range = 250 * 1.609344f, s->speed_limit = 50, s->outside_c = 14;
	s->cabin_c[0] = 21, s->cabin_c[1] = 21, s->cabin_c[2] = 20;
	TEXT(s->fan[0], "2"), TEXT(s->fan[1], "1");
	BUCKLE(s, DS_SEAT_D, DS_SEAT_P, DS_SEAT_2L, DS_SEAT_3R);
	s->seat[DS_SEAT_2R] = DS_SEAT_UNBUCKLED;
}

static void charging(dash_state_t *s)
{
	car(s);
	seen(s);
	s->speed = 0, s->gear = 'P', s->soc_pct = 46, s->range = 140 * 1.609344f;
	s->charging = true, s->charge_kw = 48, s->charge_max_kw = 62;
	TEXT(s->charge_why, "COLD PACK");
	s->charge_limit_pct = 80, s->charge_minutes = 35;
	TEXT(s->charge_clock, "1:51 AM");
	s->outside_c = 2, s->pack_temp_c = 9, s->pack_heating = true, s->co2_ppm = 560;
	s->cabin_c[0] = 20, s->cabin_c[1] = 18, s->cabin_c[2] = 17;
	TEXT(s->fan[0], "LOW"), TEXT(s->fan[1], "OFF");
	TEXT(s->defog, "DEFROST"); /* the windscreen clearing while it charges */
}

/* Plugged in at the charge limit, defrosting: the charger feeds part of it in the background, the battery the rest */
static void plugged_at_limit(dash_state_t *s)
{
	charging(s);
	s->charging = false, s->charge_kw = NAN, s->charge_max_kw = NAN, s->charge_why[0] = 0;
	s->charge_minutes = -1, s->charge_clock[0] = 0, s->pack_heating = false;
	s->soc_pct = 80, s->range = 250 * 1.609344f;
	s->plugged = true, s->wall_kw = 3.2f, s->wall_max_kw = 11, s->climate_kw = 4.6f, s->pack_kw = 1.7f;
	s->g_shown = true, s->g_peak_brake = 0.41f, s->g_peak_accel = 0.35f, s->g_peak_lat = 0.28f; /* after a drive: no g-meter */
	s->cabin_c[0] = 24, TEXT(s->fan[0], "HIGH");
}

static void no_new_data(dash_state_t *s)
{
	car(s);
	s->speed = 64, s->gear = 'D', s->front_kw = 10, s->rear_kw = 20, s->soc_pct = 58, s->range = 175 * 1.609344f;
}

static void bluetooth_only(dash_state_t *s)
{
	dash_state_blank(s);
	s->live = true, s->wifi_live = false;
	for (int i = 0; i < 4; i++) s->tyre_psi[i] = (2.9f + 0.025f * (i == 2)) * 14.5038f;
	s->cabin_c[0] = 22.1f;
	s->brake_temp_c[0] = 86, s->brake_temp_c[1] = 84, s->brake_temp_c[2] = 52, s->brake_temp_c[3] = 50;
	s->wifi = WIFI_IDLE, s->bt = BT_FULL;
	s->speed = 72, s->gear = 'D', s->rear_kw = 13, s->front_kw = 8, s->speed_limit = 70, s->ap = AP_STEERING;
	s->soc_pct = 58, s->range = 175 * 1.609344f, s->drl = true, s->low_beam = true;
	s->degradation_pct = (1 - 81.76f / 84) * 100;
	s->route = true;
	TEXT(s->dest, "Eiffel Tower, Paris");
	s->nav_minutes = 38;
	TEXT(s->arrive_clock, "1:54 AM");
	s->route_len = 31.1f * 1.609344f, s->route_kwh = 9.5f, s->arrive_range = 225, s->range_drop = 57;
	s->arrive_pct = 48, s->pct_drop = 10;
	/* the Bluetooth grid's figures (core/bt_stats.h), as the Commander would push them on this drive */
	static const struct { int k; float v; } g[] = {
		{BS_SOC, 58}, {BS_RANGE, 175 * 1.609344f}, {BS_SPEED, 72}, {BS_POWER, 21.4f}, {BS_PACK_V, 371.2f}, {BS_PACK_A, 57.6f},
		{BS_FRONT_KW, 8}, {BS_REAR_KW, 13}, {BS_PEDAL, 18}, {BS_GEAR, 'D'}, {BS_AUTOPILOT, 2}, {BS_SPEED_LIMIT, 70},
		{BS_OUTSIDE, 12}, {BS_CABIN, 22.1f}, {BS_LV_V, 15.6f}, {BS_LV_A, 21.3f}, {BS_HV_V, 371.2f}, {BS_PACK_NEW, 84},
		{BS_PACK_NOW, 81.76f}, {BS_PACK_LEFT, 47.9f}, {BS_BUFFER, 3.6f}, {BS_IDEAL_LEFT, 49.2f}, {BS_DEGRADATION, 2.7f},
		{BS_CELL_MAX, 3.832f}, {BS_CELL_MIN, 3.828f}, {BS_CELL_AVG, 3.83f}, {BS_IMBALANCE, 4}, {BS_CELL_TMAX, 24.5f},
		{BS_CELL_TMIN, 23}, {BS_HEATING, 0}, {BS_MAX_DISCHARGE, 248}, {BS_MAX_REGEN, 70}, {BS_REGEN_LEVEL, 100},
		{BS_STATOR_F, 48}, {BS_STATOR_R, 61}, {BS_BRAKE, 0}, {BS_FAN, 4}, {BS_HVAC, 1}, {BS_AC, 1}, {BS_RECIRC, 0},
		{BS_DEFOG, 0}, {BS_SEAT_FL, 2}, {BS_SEAT_FR, 0}, {BS_WHEEL_HEAT, 0}, {BS_FOLLOW, 3}, {BS_HANDS_ON, 0},
		{BS_BLIND_L, 0}, {BS_BLIND_R, 0}, {BS_DOOR_FL, 0}, {BS_DOOR_FR, 0}, {BS_DOOR_RL, 0}, {BS_DOOR_RR, 0},
		{BS_FRUNK, 0}, {BS_TRUNK, 0}, {BS_LOCKED, 1}, {BS_LOW_BEAM, 1}, {BS_HIGH_BEAM, 0}, {BS_DRL, 1},
		{BS_TYRE_FL, 2.9f}, {BS_TYRE_FR, 2.9f}, {BS_TYRE_RL, 2.925f}, {BS_TYRE_RR, 2.9f}, {BS_BRAKE_FL, 86},
		{BS_BRAKE_FR, 84}, {BS_BRAKE_RL, 52}, {BS_BRAKE_RR, 50}, {BS_NAV_DIST, 31.1f * 1.609344f}, {BS_NAV_MIN, 38},
		{BS_NAV_PCT, 48}, {BS_NAV_DELAY, 4}, {BS_VOLUME, 6}, {BS_TRACK_LEN, 214}, {BS_TRACK_AT, 63},
		{BS_AC_TOTAL, 2976}, {BS_DC_TOTAL, 5356}, {BS_REGEN_TOTAL, 2403}, {BS_USED_TOTAL, 8457}, {BS_BRIGHTNESS, 70}};
	for (size_t i = 0; i < sizeof g / sizeof *g; i++) s->gs[g[i].k] = g[i].v;
	TEXT(s->gtxt[DS_TITLE], "Long Way Home");
	TEXT(s->gtxt[DS_ARTIST], "The Night Lanes");
	TEXT(s->gtxt[DS_SOURCE], "Bluetooth");
	TEXT(s->gtxt[DS_PLACE], "Boulevard Haussmann");
}

const scene_t scenes[] = {
	{"cold-morning", cold_morning}, {"highway-cruise", highway_cruise}, {"city-turn", city_turn},
	{"rear-motor-5-seats", rear_motor}, {"model-3", model_3}, {"model-y-l", model_y_l},
	{"charging", charging}, {"no-new-data", no_new_data}, {"bluetooth-only", bluetooth_only},
	{"plugged-at-limit", plugged_at_limit}, /* (new scenes last: port/sim/shots.c picks some by index) */
};
const int scene_count = sizeof scenes / sizeof scenes[0];
