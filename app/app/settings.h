// The settings screen's values, kept on /data (R3's writable mount) when there is one, else in memory only (the Mac):
//   <root>/settings.conf        minor_figures, clock_24h, brightness_pct, follow_car, ssh, record, car, sparse,
//                               wifi_first, tz, panda_host, panda_port, ota_auto, aa_low_res,
//                               unit_miles, unit_f, unit_psi (-1 untouched), show_fps, frames60 (only when on);
//                               the phone layout's (the F133's), written once moved off their defaults: basic, cards,
//                               split_card, ring_page   (key = value)
//   <root>/tyres                the last tyre pressures, for the next start
//   <root>/wifi/networks.conf   R3's list: two lines a network, SSID then passphrase ("" open), in order of
//                               preference; folder 0700, file 0600. No file yet: the list is the car's
//                               adapter alone (SETTINGS_CAR_SSID / _PASS), editable and deletable like any other
// Both written whole and atomically (temp, fsync, rename). Passphrases are never logged nor handed back to the UI.
#pragma once
#include "app.h"
#include "../ui/dash_ui.h"

#define SETTINGS_CAR_SSID "S3XY_OBD"   // the Commander's WiFi and its factory passphrase: the first boot's list
#define SETTINGS_CAR_PASS "12345678"

extern const char *settings_root;                                            // "/data"; NULL: memory only
extern const char *settings_wifi_cmd, *settings_ssh_on_cmd, *settings_ssh_off_cmd;   // run on a change; NULL: none
extern const char *settings_aa_cmd;   // run with "start"/"stop": wireless Android Auto on demand (the Network button)
extern const char *settings_ssh_pid;   // Dropbear's pid file: a live one loads the SSH switch as on; NULL: not checked

void settings_load(dash_settings_t *st, const conf_t *cf);   // what was saved, else dash.conf's; passes come back ""
// Takes the screen's save: a network's "" pass keeps the one on file. Writes what changed, then applies it (WiFi
// list -> settings_wifi_cmd, SSH -> on/off cmd). Clears the typed passes in st. 0 ok, -1 a write failed (logged).
// settings.conf goes to a writer thread (its fsyncs off the screen's loop: ~0.5 s on a slow card), the latest text kept
// if saves come faster than the card, and none when the text is what was last written; its failure comes from
// settings_failed. The networks and the SSH switch are written and run here (rare, parked).
int settings_save(dash_settings_t *st);
int settings_failed(void);    // -1 once a settings.conf write failed since the last call (the screen's toast), else 0
int settings_flush(void);     // waits until settings.conf is on the card (before a restart, at stop); settings_failed's
void settings_refresh(dash_settings_t *st);   // as the screen opens: SSH on if Dropbear runs (the pairing turns it on)
void settings_aa_extra(void);         // the second projection button: settings_aa_cmd extra (its stop: settings_aa(false))
void settings_wifi_rejoin(void);      // run settings_wifi_cmd start: the saved networks joined anew (a stuck DHCP)
void settings_aa(bool start);         // the AA button: run settings_aa_cmd start|stop (wireless Android Auto on demand)
// Android Auto left on (dash-aa writes <root>/aa-on once it is up, stop removes it): brought up again at the next start
bool settings_aa_kept(void);
void settings_aa_restore(void);   // dash-aa restore: as start, without the pairing window (nobody at the Dash tapped)
void settings_aa_forget(void);          // dash-aa forget: the phones paired for Android Auto removed
void settings_ota(const char *what);   // run dash-update <what> (check, auto) in the background
void settings_reboot(void);            // the device's reboot (the F133's power cycle): an armed update starts
void settings_restart(void);           // the Restart button: the quick restart (DASH_RESTART_QUICK), else settings_reboot
extern bool settings_car_saved;   // settings.conf names the car (loaded or saved): else the first boot asks for it
bool settings_apply_tz(const char *tz);   // TZ for localtime (the clocks); true if it changed
// The last tyre pressures (bar, NAN none): the car sends them only on the move, the picture shows the last ones meanwhile
// (main.dart _saveTyres). keep: written when changed, at most once a minute, and at stop (stop true).
int settings_car_unit_load(void);            // <root>/car-unit: 1 km/h, 0 mph, -1 not known yet
void settings_car_unit_keep(bool kph);      // written when it changes (the car said its unit)
void settings_tyres_load(double tp[4]);
void settings_tyres_keep(const double tp[4], int64_t now, bool stop);
