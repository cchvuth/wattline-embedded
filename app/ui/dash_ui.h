/* The dash, drawn with LVGL in the Dash arrangement of the app's look. */
#pragma once
#include "lvgl.h"
#include "dash_state.h"

/* The layout set, from the device profile (device/<name>.mk, docs/DEVICES.md): 0 the Dash's 1920x480 strip, 1 the phone
 * app's layouts (full, basic, split) on a plain panel (the F133 screen's 1920x720). The icon set is baked for it. */
#ifndef DASH_PHONE_LAYOUT
#define DASH_PHONE_LAYOUT 0
#endif
/* Builds the dash on [scr], laid out once for the screen's size (H 480 at the example canvas). */
void dash_ui_init(lv_obj_t *scr);
/* Shows [s]; only what changed is touched, so LVGL redraws only those areas. */
void dash_ui_set(const dash_state_t *s);

/* ---- touch ----
 * A chip's tap, a car panel button: [action] is core/cmdr_msg.h's cmdr_action. The UI only asks; the app guards and
 * presses once (app/actions.c), and shows the outcome through dash_state_t's press_pending and toast. */
typedef void (*dash_action_cb)(int action, void *ctx);
void dash_ui_set_action_cb(dash_action_cb cb, void *ctx);

/* The settings screen (the link icons open it). Passphrases go only one way: typed here, handed to the callback,
 * never shown; a network with pass "" keeps the one it has. The car's adapter (S3XY_OBD at first) is an ordinary
 * entry, kept first in the list by settings.c. */
#define DASH_NETS 4
typedef struct {
	char ssid[33];
	char pass[64];
} dash_net_t;
typedef struct {
	bool minor_figures, hour12;
	int brightness_pct;       /* 0..100: the manual value (0: the lowest lit level) */
	bool follow_car;          /* follow the car screen's brightness (0x273); moving the slider turns it off */
	int follow_offset;        /* -50..50: % points added to the followed brightness ("Follow offset") */
	int net_count;
	dash_net_t net[DASH_NETS];
	bool dev_ssh;             /* developer SSH: needs an authorized key on the card */
	bool record;              /* record drive data (CAN and Commander pushes) to /data/rec, for bench replays */
	int car;                  /* CAR_* (core/state.h): the body, seats and drive, as the phone app's picker */
	bool sparse;              /* sparse polling: steadier speed, slower doors and belts */
	bool wifi_first;          /* Bluetooth waits for the WiFi stream, no time limit */
	bool ota_auto;            /* automatic updates: with internet, download + verify + arm for the next start */
	bool aa_low_res;          /* Android Auto at 480p, scaled up: less for the phone and the WiFi (aa reads the file) */
	bool save_logs;           /* logs on the card (the start scripts read the file: from the next start); off: none at all */
	bool car_outline;         /* the car drawn as its picture's outline (car_outline.png), not the picture */
	bool frames60;            /* the dash drawn 60 times a second (frame 16 ms), else dash.conf's frame_ms */
	bool show_fps;            /* the frames a second (and the CPU's share, a frame's ms) in the screen's bottom right corner */
	int unit_miles, unit_f, unit_psi; /* the owner's units, 1 / 0 once switched; -1: as before (the car's speed unit, °F with mph, psi) */
	char tz[64];              /* POSIX TZ for the clocks (arrival, charge done) */
	char tz_conf[64];         /* dash.conf's (the owner's own, kept in the time zone button's cycle); read only */
	char panda_host[64];      /* the Commander's Panda interface (WiFi CAN) */
	int panda_port;
	char join[33];            /* not saved: join this network now (it goes first; the rest stay as fallback), "" none */
	bool basic;               /* the phone layout's basic layout (the ring between cards), not its full one; the gear's tap */
	int cards[4];             /* basic: the card each slot shows, left to right (DASH_CARD_*) */
	int split_card;           /* the phone layout's split: the card right of the ring (DASH_CARD_*); a swipe up or down on it */
	int ring_page;            /* basic's and the split's ring: DASH_RING_* (main.dart _ringPage); a swipe on it */
	char slots[12][56];       /* the dash's twelve buttons (each side's six, the left first): "" its own, else the car panel
	                           * action put there ("Group|Name", car_actions.dart homeSlots) */
	int grid_mode;            /* the Bluetooth grid (docs/GRID.md): DASH_GRID_* */
	int grid_bg;              /* its cards' white over the black, % (0..30; 5 at first) */
	int grid_auto[3];         /* the page (1..8) it turns to as the car starts driving, parks, charges (BT_SIT_*); 0 none */
	char grid[6000];          /* its widgets, in order ("" the default set): ui/grid.c's text */
	char trip[200];           /* its trips' counts, kept across restarts (ui/grid.c's text; "" none yet) */
} dash_settings_t;
enum { DASH_GRID_OFF, DASH_GRID_BT, DASH_GRID_ALWAYS }; /* the layout's: not the grid (the default); (retired: read as off); the grid */
/* the basic layout's cards, as the app's (main.dart _basicRow, kBasicCards: G is its drive card) */
enum { DASH_CARD_ENERGY, DASH_CARD_G, DASH_CARD_CAR, DASH_CARD_BUTTONS, DASH_CARD_ROUTE, DASH_CARD_POWER, DASH_CARDS };
/* the ring's faces (main.dart _ring's pages): the power ring, the speedometer (widgets.dart _Speedo) */
enum { DASH_RING_POWER, DASH_RING_SPEEDO, DASH_RING_PAGES };
enum { DASH_SETTINGS_SAVE, DASH_CMDR_APPROVE, DASH_CMDR_FORGET, DASH_PAIR_START, DASH_PAIR_CANCEL,
       DASH_SETTINGS_OPEN /* the screen shown: the app may hand fresher values back (SSH turned on by pairing) */,
       DASH_NET_SCAN /* the Network tab shown: a fresh scan for its Nearby list */,
       DASH_AA_START, DASH_AA_STOP /* the on-screen button: bring wireless Android Auto up / tear it down */,
       DASH_OTA_CHECK, DASH_OTA_INSTALL, DASH_OTA_RESTART /* Advanced: software update (dash-update check / auto / reboot) */,
       DASH_AA_FORGET /* Advanced: forget the phones paired for Android Auto (dash-aa forget) */,
       DASH_RESTART /* Advanced: restart the screen (the device's quick restart where it has one, else its reboot) */,
       DASH_EXTRA_START /* the second projection button: dash-aa extra (an addition kept outside this repository) */,
       DASH_POWER_CYCLE /* the F133's Full restart: its power cut and restored (S03mcu power-cycle) */ };
typedef void (*dash_settings_cb)(int what, const dash_settings_t *s, void *ctx);
void dash_ui_set_settings_cb(dash_settings_cb cb, void *ctx);
void dash_ui_settings(const dash_settings_t *s); /* the saved values, as the screen should show them */
/* the settings' categories, in the rail's order: the screen's brightness first (reached for most, and at night) */
enum { DASH_SET_DISPLAY, DASH_SET_LAYOUT, DASH_SET_UNITS, DASH_SET_CAR, DASH_SET_COMMANDER, DASH_SET_NETWORK, DASH_SET_AA,
       DASH_SET_SYSTEM, DASH_SET_TABS };
void dash_ui_settings_tab(int i);                 /* a DASH_SET_* */
void dash_ui_ask_car(void);                       /* first boot: the Car tab, "Which car do you have?" over it */

enum { DASH_VIEW_DASH, DASH_VIEW_CAR_PANEL, DASH_VIEW_SETTINGS, DASH_VIEW_NETWORK, DASH_VIEW_PAIR, DASH_VIEW_PROJECT };
/* The phone map (Android Auto) takes the left 2/3; the dash shrinks to a strip on the right. The left region is where
 * decoded video is drawn; project_region() gives its pixel rect so the video layer can blit straight to the framebuffer. */
void dash_ui_project_region(int *x, int *y, int *w, int *h);
void dash_ui_show(int view); /* also opened and closed by touch */
/* The Commander fields the Bluetooth grid shows now (its page, and a trip's while one is counting), sorted, into [out];
 * 0 when the grid is not shown (the session's own lists then). */
int dash_ui_bt_fields(uint8_t *out, int cap);
lv_obj_t *dash_ui_grid(void); /* the grid's layer (the shots look in it: the dash stays under it) */
extern const char *dash_ui_pj_marker; /* "/run/dash-project": an AA session is up (aa serve raises it) */
extern const char *dash_ui_pj_region; /* PJ_REGION: the grid's Android Auto widget offers its region there */
extern const char *dash_ui_aa_cert;   /* "/etc/wattline/aa.crt": the AA button only with a head-unit certificate */
extern const char *dash_ui_aa_up;     /* "/run/dash-aa": Android Auto is on (dash-aa start raises it) */
/* The second projection button, left of AA: only where an addition kept outside this repository put its hook and its
 * icon (A8, AA's icon's size). Its session is dash-aa's in the extra mode (marked up by the third file). */
extern const char *dash_ui_extra_hook, *dash_ui_extra_icon, *dash_ui_extra_up;
extern const char *dash_ui_pj_fps;    /* PJ_FPS: the phone's pictures shown per second (spike-vdec writes it) */
/* Set by a port that can show a frame whole (the F133's G2D: fb_rot_whole_next), else NULL: asked for when the split is
 * left with its session gone. With it, the split's Exit keeps the picture until the session has gone (or 1.5 s), so
 * the dash comes back in one step instead of down the screen in strips. */
extern void (*dash_ui_whole_frame)(void);
