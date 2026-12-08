/* The Bluetooth grid (docs/GRID.md): built inside dash_ui.c (its helpers, fonts, overlays and the chips' presses),
 * included just before dash_ui_set. Exactly 4 rows; the columns follow the width; the widgets a list packed into the
 * grid in order, page after page; each widget's size changes how it shows its figure. */

enum { GW_STAT, GW_ACT, GW_COMBO, GW_TRIP, GW_NAV, GW_MEDIA, GW_SPEED, GW_POWER, GW_BATTERY, GW_TYRES, GW_WARN, GW_CLOCK,
       GW_PROJ, GW_LINKS, GW_TYPES };
typedef struct { uint8_t w, h; } gsz_t;
static const struct {
	const char *key, *name;
	uint8_t n;
	gsz_t sz[6];
} gw_type[GW_TYPES] = {
	[GW_STAT] = {"stat", "Figure", 6, {{1, 1}, {1, 2}, {2, 1}, {2, 2}, {4, 2}, {4, 4}}},
	[GW_ACT] = {"act", "Button", 3, {{1, 1}, {2, 1}, {2, 2}}},
	[GW_COMBO] = {"combo", "3 in 1", 2, {{2, 1}, {2, 2}}},
	[GW_TRIP] = {"trip", "Trip", 3, {{2, 1}, {2, 2}, {4, 2}}},
	[GW_NAV] = {"nav", "Navigation", 3, {{2, 1}, {4, 1}, {4, 2}}},
	[GW_MEDIA] = {"media", "Media", 3, {{2, 1}, {4, 1}, {4, 2}}},
	[GW_SPEED] = {"speed", "Speedometer", 4, {{2, 2}, {4, 2}, {4, 4}, {1, 2}}},
	[GW_POWER] = {"power", "Power", 4, {{2, 2}, {4, 2}, {4, 4}, {1, 2}}},
	[GW_BATTERY] = {"battery", "Battery", 5, {{1, 1}, {2, 2}, {4, 2}, {4, 4}, {1, 2}}},
	[GW_TYRES] = {"tyres", "Tyres", 2, {{1, 1}, {2, 2}}},
	[GW_WARN] = {"warn", "Warnings", 2, {{2, 1}, {4, 2}}},
	[GW_CLOCK] = {"clock", "Clock", 2, {{1, 1}, {2, 1}}},
	/* the button (1x1, 2x1, 2x2), or the phone's picture inside the widget (3 rows and more: the Dash's decoder draws only
	 * the panel's full height, so 4 there); a size wider than 1280 shows the picture its middle 1280 wide */
#if PJ_RGN_Y == 0 && PJ_RGN_H == PJ_PANEL_H
	[GW_PROJ] = {"proj", "Android Auto", 6, {{1, 1}, {2, 1}, {2, 2}, {6, 4}, {8, 4}, {10, 4}}},
#else
	[GW_PROJ] = {"proj", "Android Auto", 6, {{1, 1}, {2, 1}, {2, 2}, {4, 3}, {6, 3}, {6, 4}}},
#endif
	[GW_LINKS] = {"links", "Connections", 2, {{1, 1}, {2, 1}}},
};

enum { GRID_MAX = 160, GRID_PAGES = 8, GV_TXT = 12 };
typedef struct {
	uint8_t type, size; /* size: an index into gw_type[type].sz */
	uint8_t page;       /* the page it is on (its own: a removal elsewhere moves nothing across pages) */
	int16_t arg[3];     /* GW_STAT: the stat; GW_ACT: the car panel's action (cmdr_car_acts); GW_COMBO: three stats;
	                     * GW_TRIP: the period */
	int8_t col, row;    /* its place on its page ("@col,row" after its size; -1: none yet, the first free one) */
} gwid_t;
static gwid_t gw[GRID_MAX];
static int gw_n;
/* each widget as built: its card, page and cells; its labels, gauge and bar; the figure's lowest and highest this
 * session (the 4x2's) */
static struct {
	lv_obj_t *card, *t[GV_TXT], *arc, *bar;
	int page, col, row, w, h;
	float W, H;            /* the card's size, px */
	float lo, hi;
	int8_t rule;           /* a button: its state's rule in act_rules (-1 none known) */
	bool pend;             /* a button: its press out, the answer not back yet */
	float room[GV_TXT];    /* each run's room across, px (0: a label, or no fitting) */
	float fit[GV_TXT];     /* each run's scale, fitted to its room for the text in fit_for */
	char fit_num[GV_TXT][24], fit_unit[GV_TXT][12], fit_name[GV_TXT][48];
	float fit_big[GV_TXT];
} gv[GRID_MAX];
static lv_obj_t *grid_root, *grid_page[GRID_PAGES], *grid_dots[GRID_PAGES], *grid_bar;
static int grid_pages, grid_at; /* pages built; the one shown */
static bool grid_edit, grid_shown;
static uint32_t grid_swiped_at; /* a swipe's moment: the card it began on takes no tap from the same finger */
static int drag_i = -1;          /* the edit mode: the card under the finger (-1 none); dragging once it has moved */
static int drop_i = -1;          /* the card a drag would drop on (outlined) */
static lv_obj_t *grid_lifted;    /* the card being dragged, lifted onto the grid's root (seen over every page it passes) */
static bool drag_new_page;       /* the drag held past the last page: dropped, it starts a new one */
static int resize_i = -1;        /* the edit mode: the card whose corner handle is held (-1 none) */
static bool drag_on;
static lv_point_t press_from;    /* where the finger went down on a card */
static uint32_t edit_touch_at;   /* the edit mode's last touch: it ends by itself a minute after */
static char grid_built[sizeof ST.grid + 16]; /* the layout as built (ST.grid and the columns): a change rebuilds */
static struct {
	float x0, y0, cw, ch, gap;
	float bar; /* the edit toolbar's height: a strip of its own under the grid while editing */
	int cols;
} GG;

/* Android Auto inside the grid (its widget at 3 rows and more): the region it offers (PJ_REGION, as written), the session
 * shown in it (the region the AA receiver took, from its marker), the widget that is, and PJ_VISIBLE as the grid made it */
static char gpic_said[48];
static bool gpj, gpj_vis;
static int gpj_r[4], gpj_i = -1;
static int gpic_auto = -1;  /* the widget an automatic start was made for: once each time it comes into view */
static bool gw_pic(int i) { return gw[i].type == GW_PROJ && gv[i].page >= 0 && gv[i].h >= 3; }
/* its picture on the canvas: the card's middle, W and H in 4s (at most 1280 x 720), Y even; the Dash's full height */
static void pic_rect(int i, int r[4])
{
	float W = gv[i].w * GG.cw + (gv[i].w - 1) * GG.gap, H = gv[i].h * GG.ch + (gv[i].h - 1) * GG.gap;
	float X = GG.x0 + gv[i].col * (GG.cw + GG.gap), Y = GG.y0 + gv[i].row * (GG.ch + GG.gap);
	int w = (int)fminf(W, 1280) & ~3, h = (int)fminf(H, 720) & ~3;
	r[0] = (int)ri(X + (W - w) / 2), r[1] = (int)ri(Y + (H - h) / 2) & ~1, r[2] = w, r[3] = h;
#if PJ_RGN_Y == 0 && PJ_RGN_H == PJ_PANEL_H
	r[1] = 0, r[3] = PJ_PANEL_H;
#endif
}
/* a press on the phone's picture when no widget took it (it lies over cards): the phone's, not theirs */
static bool pic_hit(void) /* (where the press began: a card's, an option's or STOP's press_from) */
{
	if (!gpj || gpj_i >= 0) return false;
	lv_point_t p = press_from;
	return p.x >= gpj_r[0] && p.x < gpj_r[0] + gpj_r[2] && p.y >= gpj_r[1] && p.y < gpj_r[1] + gpj_r[3];
}
static void gw_press_at(lv_event_t *e) /* an option's or STOP's press: where it began (pic_hit) */
{
	(void)e;
	lv_indev_get_point(lv_indev_active(), &press_from);
}
static bool press_moved(void)
{
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);
	return abs(p.x - press_from.x) + abs(p.y - press_from.y) > GG.ch * 0.15f;
}
static void gedge(int i);
static void grid_full(void);

/* the cards' white over the black: the settings' % (5 at first), a card, not a panel */
#define GRID_TRACK 0x2EFFFFFFu /* a gauge's and a bar's track: white at 18 %, over the card */
#define GRID_CARD ((uint32_t)(ST.grid_bg < 0 ? 0 : ST.grid_bg > 30 ? 30 : ST.grid_bg) * 255 / 100 << 24 | 0xFFFFFFu)
#define GRID_EDGE 0xFF2C2C32u
/* "on" without glare at night: never a bright fill */
#define GRID_LIT_OPT 0x664EA1FFu /* the edit mode's Done: the accent at 40 % */
/* a button's card: 7 points lighter than the figures' (it reads as a thing to press), whatever their setting */
#define GRID_CTL ((uint32_t)((ST.grid_bg < 0 ? 0 : ST.grid_bg > 30 ? 30 : ST.grid_bg) + 7) * 255 / 100 << 24 | 0xFFFFFFu)

/* ---- the layout's text: "type:size:arg,arg,arg" widgets, ';' between; a stat by its key, an action by its
 * "Group|Name" (car_actions.dart's key), a size as WxH ---- */
static int act_by_key(const char *key)
{
	const char *bar = strchr(key, '|');
	if (!bar) return -1;
	size_t g = (size_t)(bar - key);
	for (int k = 0; k < cmdr_car_act_count; k++)
		if (strlen(cmdr_car_acts[k].group) == g && !strncmp(cmdr_car_acts[k].group, key, g) &&
		    !strcmp(cmdr_car_acts[k].name, bar + 1))
			return k;
	return -1;
}
static int act_find(const char *group, const char *name)
{
	for (int k = 0; k < cmdr_car_act_count; k++)
		if (!strcmp(cmdr_car_acts[k].group, group) && !strcmp(cmdr_car_acts[k].name, name)) return k;
	return -1;
}
static bool stat_arg(int t) { return t == GW_STAT || t == GW_COMBO; }
static void grid_parse(const char *text)
{
	gw_n = 0;
	char buf[sizeof ST.grid];
	snprintf(buf, sizeof buf, "%s", text);
	int pg = 0; /* "|" between widgets: the next page (a layout without: all on the first, packed over as they fit) */
	for (char *save1 = NULL, *w = strtok_r(buf, ";", &save1); w && gw_n < GRID_MAX; w = strtok_r(NULL, ";", &save1)) {
		if (!strcmp(w, "|")) { if (pg + 1 < GRID_PAGES) pg++; continue; }
		char *f[3] = {0};
		int nf = 0;
		for (char *save2 = NULL, *p = strtok_r(w, ":", &save2); p && nf < 3; p = strtok_r(NULL, ":", &save2)) f[nf++] = p;
		if (nf < 2) continue;
		int t = -1;
		for (int i = 0; i < GW_TYPES; i++)
			if (!strcmp(gw_type[i].key, f[0])) t = i;
		if (t < 0) continue;
		gwid_t g = {(uint8_t)t, 0, (uint8_t)pg, {-1, -1, -1}, -1, -1};
		const char *at = strchr(f[1], '@'); /* its place, if written */
		int pc, pr;
		if (at && sscanf(at + 1, "%d,%d", &pc, &pr) == 2 && pc >= 0 && pc < 32 && pr >= 0 && pr < 4) g.col = (int8_t)pc, g.row = (int8_t)pr;
		int sw = 0, sh = 0;
		if (sscanf(f[1], "%dx%d", &sw, &sh) == 2)
			for (int i = 0; i < gw_type[t].n; i++)
				if (gw_type[t].sz[i].w == sw && gw_type[t].sz[i].h == sh) g.size = (uint8_t)i;
		int na = 0;
		bool ok = true;
		if (nf == 3)
			for (char *save3 = NULL, *a = strtok_r(f[2], ",", &save3); a && na < 3; a = strtok_r(NULL, ",", &save3)) {
				int v = stat_arg(t) ? bt_stat_find(a) : t == GW_ACT ? act_by_key(a) : atoi(a);
				if (v < 0 && t != GW_TRIP) ok = false;
				g.arg[na++] = (int16_t)v;
			}
		if (t == GW_STAT && g.arg[0] < 0) ok = false;
		if (t == GW_ACT && g.arg[0] < 0) ok = false;
		if (t == GW_COMBO && na < 3) ok = false;
		if (t == GW_TRIP && g.arg[0] < 0) g.arg[0] = 0;
		if (ok) gw[gw_n++] = g;
	}
}
static void grid_text(char *out, size_t n)
{
	size_t k = 0;
	out[0] = 0;
	for (int i = 0; i < gw_n && k < n; i++) {
		const gwid_t *g = &gw[i];
		gsz_t z = gw_type[g->type].sz[g->size];
		for (int pg = i ? gw[i - 1].page : 0; pg < g->page && k < n; pg++) k += snprintf(out + k, n - k, "%s|", i || pg ? ";" : "");
		if (k >= n) break; /* (too long: the check after the loop) */
		k += snprintf(out + k, n - k, "%s%s:%dx%d", i || g->page ? ";" : "", gw_type[g->type].key, z.w, z.h);
		if (g->col >= 0 && k < n) k += snprintf(out + k, n - k, "@%d,%d", g->col, g->row);
		for (int a = 0; a < 3 && g->arg[a] >= 0 && k < n; a++) {
			const char *s = stat_arg(g->type) ? bt_stats[g->arg[a]].key : NULL;
			char key[80];
			if (g->type == GW_ACT)
				snprintf(key, sizeof key, "%s|%s", cmdr_car_acts[g->arg[a]].group, cmdr_car_acts[g->arg[a]].name), s = key;
			else if (!s)
				snprintf(key, sizeof key, "%d", g->arg[a]), s = key;
			k += snprintf(out + k, n - k, "%c%s", a ? ',' : ':', s);
		}
	}
	if (k >= n) out[0] = 0; /* (too long to keep: the default set rather than a cut one) */
}
/* The set a fresh grid starts with, made for the width (every cell of each page filled, first fit): the first page for
 * driving (the gauges, the route and the media, the tyres, the trip, the climate, the warnings, the most used buttons),
 * the second the battery's and the power's details and the car's controls. */
static void grid_default(void)
{
	/* Four pages by what the car is doing: 1 driving (the full layout's shape: buttons down each side, the speedometer
	 * in the middle, power and the battery beside it), 2 parked (doors, locks, climate left on, the tyres and cabin),
	 * 3 charging (the battery and its figures), 4 comfort (seats, climate, media). Every cell of each page filled. */
	static const char *const wide = /* the Dash: 14 columns */
		"act:1x1@0,0:Headlights|High Beam;act:1x1@0,1:Headlights|Fog Lights (beta);act:1x1@0,2:Wipers|Single Wipe;"
		"act:1x1@0,3:Accessibility|Hazard Lights;act:1x1@1,0:Heated Seats|Toggle FL;"
		"act:1x1@1,1:Climate Control|Steering Wheel Heater;links:1x1@1,2;clock:1x1@1,3;nav:2x1@2,0;media:2x1@2,1;"
		"tyres:2x2@2,2;speed:4x4@4,0;power:2x2@8,0;battery:2x2@8,2;act:2x2@10,0:Autopilot|Follow Distance;"
		"warn:2x1@10,2;combo:2x1@10,3:outside,cabin,lv_v;act:1x1@12,0:Climate Control|Recirculation Toggle;"
		"act:1x1@12,1:Climate Control|Defog/Defrost;act:1x1@12,2:Climate Control|AC Toggle;proj:1x1@12,3;"
		"act:1x1@13,0:Heated Seats|Toggle FR;act:1x1@13,1:Climate Control|Fan speed +;"
		"act:1x1@13,2:Climate Control|Fan speed -;act:1x1@13,3:Accessibility|Voice Command;|;act:1x1@0,0:Open|Trunk;"
		"act:1x1@0,1:Open|Front Left Door;act:1x1@0,2:Open|Rear Left Door;act:1x1@0,3:Mirrors|Fold mirrors;"
		"act:1x1@1,0:Lock / Unlock|Lock;act:1x1@1,1:Lock / Unlock|Unlock;act:1x1@1,2:Climate Control|Vent Windows;"
		"act:1x1@1,3:Open|Glovebox;tyres:2x2@2,0;combo:2x2@2,2:outside,cabin,lv_v;battery:4x4@4,0;stat:2x1@8,0:range;"
		"stat:2x1@8,1:pack_left;trip:2x2@8,2:0;act:1x1@10,0:Climate Control|Keep Climate On;"
		"act:1x1@10,1:Climate Control|Camp Mode;act:1x1@10,2:Others|Interior Lights;"
		"act:1x1@10,3:Seat Massage|Left Seat Massage;act:1x1@11,0:Climate Control|Dog Mode;"
		"act:1x1@11,1:Climate Control|Bioweapon Defence;act:1x1@11,2:Charging|Charge Port;"
		"act:1x1@11,3:Seat Massage|Right Seat Massage;act:1x1@12,0:Heated Seats|Toggle FL;"
		"act:1x1@12,1:Heated Seats|Toggle FR;act:1x1@12,2:Climate Control|Steering Wheel Heater;"
		"act:1x1@12,3:Climate Control|Climate System ON/OFF;act:1x1@13,0:Open|Frunk;"
		"act:1x1@13,1:Open|Front Right Door;act:1x1@13,2:Open|Rear Right Door;act:1x1@13,3:Accessibility|Short Honk;"
		"|;clock:1x1@0,0;links:1x1@1,0;act:1x1@0,1:Charging|Charge Port;"
		"act:1x1@1,1:Charging|Battery Precondition (beta);stat:2x1@0,2:heating;stat:2x1@0,3:inlet_batt;"
		"stat:2x1@2,0:pack_left;stat:2x1@2,1:range;stat:2x1@2,2:cell_tmin;stat:2x1@2,3:cell_tmax;battery:4x4@4,0;"
		"stat:2x1@8,0:power;stat:2x1@8,1:buffer;stat:2x1@8,2:pack_v;stat:2x1@8,3:pack_a;stat:2x1@10,0:imbalance;"
		"stat:2x1@10,1:degradation;trip:2x2@10,2:1;stat:2x1@12,0:ac_total;stat:2x1@12,1:dc_total;"
		"stat:2x1@12,2:regen_total;stat:2x1@12,3:used_total;|;act:2x2@0,0:Seat Massage|Left Seat Massage;"
		"act:2x2@0,2:Seat Adjustment|Left Seat Profile;stat:2x1@2,0:cabin;stat:2x1@2,1:outside;stat:2x1@2,2:fan;"
		"stat:2x1@2,3:hvac;act:1x1@4,0:Heated Seats|Toggle FL;act:1x1@4,1:Heated Seats|Toggle RL;"
		"act:1x1@4,2:Heated Seats|Toggle RC;act:1x1@4,3:Heated Seats|All Heaters OFF;"
		"act:1x1@5,0:Heated Seats|Toggle FR;act:1x1@5,1:Heated Seats|Toggle RR;"
		"act:1x1@5,2:Heated Seats|Toggle All Rear;act:1x1@5,3:Climate Control|Steering Wheel Heater;"
		"act:1x1@6,0:Seat Cooling|Toggle FL;act:1x1@6,1:Climate Control|AC Toggle;"
		"act:1x1@6,2:Climate Control|Defog/Defrost;act:1x1@6,3:Climate Control|Fan speed -;"
		"act:1x1@7,0:Seat Cooling|Toggle FR;act:1x1@7,1:Climate Control|Recirculation Toggle;"
		"act:1x1@7,2:Climate Control|Fan speed +;act:1x1@7,3:Climate Control|Rear Fan;"
		"act:1x1@8,0:Climate Control|Keep Climate On;act:1x1@8,1:Climate Control|Camp Mode;"
		"act:1x1@8,2:Climate Control|Vent Windows;act:1x1@8,3:Climate Control|Left Air Vent Toggle;"
		"act:1x1@9,0:Climate Control|Dog Mode;act:1x1@9,1:Climate Control|Bioweapon Defence;"
		"act:1x1@9,2:Climate Control|Climate System ON/OFF;act:1x1@9,3:Climate Control|Right Air Vent Toggle;"
		"act:2x2@10,0:Seat Massage|Right Seat Massage;act:2x2@10,2:Seat Adjustment|Right Seat Profile;"
		"act:1x1@12,0:Others|Interior Lights;act:1x1@13,0:Others|Light Strip Brightness;media:2x1@12,1;"
		"act:1x1@12,2:Media|Volume Down;act:1x1@13,2:Media|Volume Up;act:1x1@12,3:Media|Play/Pause/Mute;"
		"act:1x1@13,3:Media|Next song";
	static const char *const mid = /* the F133: 10 columns */
		"act:1x1@0,0:Headlights|High Beam;act:1x1@0,1:Headlights|Fog Lights (beta);act:1x1@0,2:Wipers|Single Wipe;"
		"act:1x1@0,3:Accessibility|Hazard Lights;nav:2x1@1,0;media:2x1@1,1;act:2x2@1,2:Autopilot|Follow Distance;"
		"speed:4x4@3,0;power:2x2@7,0;battery:2x2@7,2;act:1x1@9,0:Climate Control|Recirculation Toggle;"
		"act:1x1@9,1:Climate Control|Defog/Defrost;act:1x1@9,2:Climate Control|AC Toggle;"
		"act:1x1@9,3:Heated Seats|Toggle FL;|;act:1x1@0,0:Open|Trunk;act:1x1@0,1:Open|Front Left Door;"
		"act:1x1@0,2:Open|Rear Left Door;act:1x1@0,3:Mirrors|Fold mirrors;tyres:2x2@1,0;"
		"combo:2x2@1,2:outside,cabin,lv_v;battery:4x4@3,0;act:1x1@7,0:Lock / Unlock|Lock;"
		"act:1x1@7,1:Lock / Unlock|Unlock;act:1x1@7,2:Climate Control|Vent Windows;act:1x1@7,3:Open|Glovebox;"
		"act:1x1@8,0:Climate Control|Keep Climate On;act:1x1@8,1:Climate Control|Dog Mode;"
		"act:1x1@8,2:Climate Control|Camp Mode;act:1x1@8,3:Charging|Charge Port;act:1x1@9,0:Open|Frunk;"
		"act:1x1@9,1:Open|Front Right Door;act:1x1@9,2:Open|Rear Right Door;links:1x1@9,3;|;clock:1x1@0,0;"
		"links:1x1@1,0;act:1x1@0,1:Charging|Charge Port;act:1x1@1,1:Charging|Battery Precondition (beta);"
		"stat:2x1@0,2:heating;stat:2x1@0,3:inlet_batt;battery:4x4@2,0;stat:2x1@6,0:power;stat:2x1@6,1:buffer;"
		"stat:2x1@6,2:pack_left;stat:2x1@6,3:range;stat:2x1@8,0:cell_tmin;stat:2x1@8,1:cell_tmax;"
		"stat:2x1@8,2:imbalance;stat:2x1@8,3:degradation;|;act:2x2@0,0:Seat Massage|Left Seat Massage;"
		"act:2x2@0,2:Seat Massage|Right Seat Massage;act:1x1@2,0:Heated Seats|Toggle FL;"
		"act:1x1@2,1:Heated Seats|Toggle RL;act:1x1@2,2:Climate Control|Steering Wheel Heater;"
		"act:1x1@2,3:Seat Cooling|Toggle FL;act:1x1@3,0:Heated Seats|Toggle FR;act:1x1@3,1:Heated Seats|Toggle RR;"
		"act:1x1@3,2:Heated Seats|All Heaters OFF;act:1x1@3,3:Seat Cooling|Toggle FR;"
		"act:1x1@4,0:Climate Control|AC Toggle;act:1x1@4,1:Climate Control|Defog/Defrost;"
		"act:1x1@4,2:Climate Control|Fan speed +;act:1x1@4,3:Climate Control|Bioweapon Defence;"
		"act:1x1@5,0:Climate Control|Recirculation Toggle;act:1x1@5,1:Climate Control|Climate System ON/OFF;"
		"act:1x1@5,2:Climate Control|Fan speed -;act:1x1@5,3:Others|Interior Lights;stat:2x1@6,0:cabin;"
		"stat:2x1@6,1:outside;media:2x1@6,2;act:1x1@6,3:Media|Play/Pause/Mute;act:1x1@7,3:Media|Next song;"
		"act:2x2@8,0:Seat Adjustment|Left Seat Profile;act:2x2@8,2:Seat Adjustment|Right Seat Profile";
	static const char *const narrow = /* 8 columns (the phone's) */
		"act:1x1@0,0:Headlights|High Beam;act:1x1@0,1:Headlights|Fog Lights (beta);act:1x1@0,2:Wipers|Single Wipe;"
		"act:1x1@0,3:Accessibility|Hazard Lights;speed:4x4@1,0;power:2x2@5,0;battery:2x2@5,2;"
		"act:1x1@7,0:Climate Control|Recirculation Toggle;act:1x1@7,1:Climate Control|Defog/Defrost;"
		"act:1x1@7,2:Climate Control|AC Toggle;act:1x1@7,3:Heated Seats|Toggle FL;|;act:1x1@0,0:Open|Trunk;"
		"act:1x1@0,1:Open|Front Left Door;act:1x1@0,2:Open|Rear Left Door;act:1x1@0,3:Mirrors|Fold mirrors;"
		"tyres:2x2@1,0;combo:2x2@1,2:outside,cabin,lv_v;battery:2x2@3,0;stat:2x1@3,2:range;stat:2x1@3,3:pack_left;"
		"act:1x1@5,0:Lock / Unlock|Lock;act:1x1@5,1:Climate Control|Keep Climate On;"
		"act:1x1@5,2:Climate Control|Camp Mode;act:1x1@5,3:Open|Glovebox;act:1x1@6,0:Lock / Unlock|Unlock;"
		"act:1x1@6,1:Climate Control|Dog Mode;act:1x1@6,2:Climate Control|Vent Windows;"
		"act:1x1@6,3:Charging|Charge Port;act:1x1@7,0:Open|Frunk;act:1x1@7,1:Open|Front Right Door;"
		"act:1x1@7,2:Open|Rear Right Door;links:1x1@7,3;|;battery:4x4@0,0;stat:2x1@4,0:power;stat:2x1@4,1:pack_v;"
		"stat:2x1@4,2:pack_left;stat:2x1@4,3:range;clock:1x1@6,0;links:1x1@7,0;act:1x1@6,1:Charging|Charge Port;"
		"act:1x1@7,1:Charging|Battery Precondition (beta);stat:2x1@6,2:cell_tmin;stat:2x1@6,3:heating;|;"
		"act:2x2@0,0:Seat Massage|Left Seat Massage;act:2x2@0,2:Seat Massage|Right Seat Massage;"
		"act:1x1@2,0:Heated Seats|Toggle FL;act:1x1@2,1:Heated Seats|Toggle RL;"
		"act:1x1@2,2:Climate Control|Steering Wheel Heater;act:1x1@2,3:Seat Cooling|Toggle FL;"
		"act:1x1@3,0:Heated Seats|Toggle FR;act:1x1@3,1:Heated Seats|Toggle RR;"
		"act:1x1@3,2:Heated Seats|All Heaters OFF;act:1x1@3,3:Seat Cooling|Toggle FR;"
		"act:1x1@4,0:Climate Control|AC Toggle;act:1x1@4,1:Climate Control|Defog/Defrost;"
		"act:1x1@4,2:Climate Control|Fan speed +;act:1x1@4,3:Climate Control|Bioweapon Defence;"
		"act:1x1@5,0:Climate Control|Recirculation Toggle;act:1x1@5,1:Climate Control|Climate System ON/OFF;"
		"act:1x1@5,2:Climate Control|Fan speed -;act:1x1@5,3:Others|Interior Lights;nav:2x1@6,0;media:2x1@6,1;"
		"act:2x2@6,2:Autopilot|Follow Distance";
	grid_parse(GG.cols >= 14 ? wide : GG.cols >= 10 ? mid : narrow);
}

/* ---- geometry: exactly 4 rows, as many about square columns as the width takes ---- */
static void grid_geom(void)
{
	float m = px(8), gap = px(6), mx = (G.phone ? 0 : inset(0)) + m; /* the Dash: clear of its top's slant everywhere */
	GG.gap = gap;
	float ch = (G.H - 2 * m - 3 * gap) / 4, wid = G.W - 2 * mx;
	GG.cols = (int)floorf((wid + gap) / (ch + gap));
	if (GG.cols < 4) GG.cols = 4;
	GG.cw = (wid - (GG.cols - 1) * gap) / GG.cols;
	GG.x0 = mx, GG.y0 = m;
	/* the toolbar: a finger's size (53 px at least, the Dash), and room for it while editing: the rows lower, the
	 * columns as they are (the layout being edited is the one shown) */
	GG.bar = fmaxf(ch * 0.4f, fminf(53, ch * 0.5f));
	GG.ch = grid_edit ? ch - (GG.bar + m) / 4 : ch;
}
/* Places the widgets (grid_pack, below): each at its own place, the edited one first, the rest making room. */
static int gw_fix = -1; /* the widget an edit has just placed or resized: it keeps its place, the others make room */
static bool cells_free(uint8_t u[4][32], int c, int r, int w, int h)
{
	for (int y = r; y < r + h; y++)
		for (int x = c; x < c + w; x++)
			if (u[y][x]) return false;
	return true;
}
static void grid_pack(void)
{
	static uint8_t used[GRID_PAGES][4][32];
	memset(used, 0, sizeof used);
	/* Each widget at its own place (gw[].page, col, row; the empty pages closed up): nothing moves into a place another
	 * left (a removal, a smaller size). The one an edit placed first (gw_fix); then each whose place is still free; the
	 * rest (no place yet, or pushed by it) at the first free place from their own on, row by row, then on later pages.
	 * A widget wider than the grid cut to it. */
	int comp[GRID_PAGES] = {0}, n = 0;
	bool has[GRID_PAGES] = {false}, done[GRID_MAX] = {false};
	for (int i = 0; i < gw_n; i++) has[gw[i].page < GRID_PAGES ? gw[i].page : GRID_PAGES - 1] = true;
	for (int p = 0; p < GRID_PAGES; p++) comp[p] = n, n += has[p];
	grid_pages = 1;
	for (int pass = 0; pass < 3; pass++)
		for (int i = 0; i < gw_n; i++) {
			if (done[i] || (pass == 0 && i != gw_fix) || (pass == 1 && i == gw_fix)) continue;
			gsz_t z = gw_type[gw[i].type].sz[gw[i].size];
			int w = z.w < GG.cols ? z.w : GG.cols, h = z.h, pg = comp[gw[i].page < GRID_PAGES ? gw[i].page : GRID_PAGES - 1];
			int c = gw[i].col, r = gw[i].row, at = -1;
			if (pass < 2) { /* at its own place */
				if (c < 0 || r < 0) continue;
				if (pass == 0) c = c + w > GG.cols ? GG.cols - w : c, r = r + h > 4 ? 4 - h : r; /* (the edited one: kept inside) */
				if (c + w > GG.cols || r + h > 4 || !cells_free(used[pg], c, r, w, h)) continue;
				at = r * 32 + c;
			} else { /* the first free place from its own on, then the later pages */
				int from = c >= 0 && r >= 0 ? r * GG.cols + (c < GG.cols ? c : GG.cols - 1) : 0;
				for (; pg < GRID_PAGES && at < 0; pg++, from = 0)
					for (int k = from; k < 4 * GG.cols && at < 0; k++) {
						int y = k / GG.cols, x = k % GG.cols;
						if (x + w <= GG.cols && y + h <= 4 && cells_free(used[pg], x, y, w, h)) at = y * 32 + x;
					}
				if (at < 0) { gv[i].page = -1; done[i] = true; continue; }
				pg--; /* (the loop's step past the page it fitted on) */
			}
			done[i] = true;
			gv[i].page = pg, gv[i].row = at / 32, gv[i].col = at % 32, gv[i].w = w, gv[i].h = h;
			if (pg + 1 > grid_pages) grid_pages = pg + 1;
			for (int y = gv[i].row; y < gv[i].row + h; y++)
				for (int x = gv[i].col; x < gv[i].col + w; x++) used[pg][y][x] = 1;
		}
	for (int i = 0; i < gw_n; i++) /* where each is now: its place from here on (written at the next change) */
		if (gv[i].page >= 0) gw[i].page = (uint8_t)gv[i].page, gw[i].col = (int8_t)gv[i].col, gw[i].row = (int8_t)gv[i].row;
}

/* ---- figures in words ---- */
#define TYRE_LOW 2.4f /* bar: a tyre under it is low (its figure amber, a warning) */
static float gs_conv(int stat, float v, const char **unit, int *dec)
{
	const bt_stat_t *b = &bt_stats[stat];
	*dec = b->dec;
	switch (b->unit) {
	case BU_PCT: *unit = "%"; break;
	case BU_KW: *unit = "kW"; break;
	case BU_KWH: *unit = "kWh"; break;
	case BU_V: *unit = "V"; break;
	case BU_A: *unit = "A"; break;
	case BU_MV: *unit = "mV"; break;
	case BU_C:
		*unit = S.fahrenheit ? "°F" : "°C";
		if (!isnan(v) && S.fahrenheit) v = v * 9 / 5 + 32;
		break;
	case BU_SPEED: *unit = S.kph ? "km/h" : "mph"; break;
	case BU_DIST: *unit = S.kph ? "km" : "mi"; break;
	case BU_MIN: *unit = "min"; break;
	case BU_BAR:
		*unit = S.psi ? "psi" : "bar";
		if (S.psi) v *= 14.5038f, *dec = 0;
		break;
	default: *unit = ""; break;
	}
	return v;
}
/* The figure as shown: [num] its digits (or word), [unit] its unit ("" none), [col] its colour. */
static void gs_fmt(int stat, float v, char *num, size_t nn, const char **unit, uint32_t *col)
{
	const bt_stat_t *b = &bt_stats[stat];
	*col = WHITE;
	*unit = "";
	if (isnan(v)) {
		snprintf(num, nn, "—");
		*col = W38;
		return;
	}
	switch (b->unit) {
	case BU_ONOFF:
		snprintf(num, nn, "%s", v != 0 ? "ON" : "OFF");
		*col = v != 0 ? REGEN : W54;
		return;
	case BU_OPEN:
		snprintf(num, nn, "%s", v != 0 ? "OPEN" : "CLOSED");
		*col = v != 0 ? WARN : W54;
		return;
	case BU_WORD:
		snprintf(num, nn, "%s", bt_stat_word(stat, v));
		*col = stat == BS_AUTOPILOT && v != 0 ? ACCENT : WHITE;
		return;
	case BU_SEC:
		snprintf(num, nn, "%d:%02d", (int)v / 60, (int)v % 60);
		return;
	case BU_MIN:
		if (v >= 60) {
			snprintf(num, nn, "%d:%02d", (int)v / 60, (int)v % 60);
			*unit = "h";
			return;
		}
		break;
	default: break;
	}
	if (stat >= BS_TYRE_FL && stat <= BS_TYRE_FL + 3 && v < TYRE_LOW) *col = WARN;
	int dec;
	v = gs_conv(stat, v, unit, &dec);
	if (b->unit == BU_KWH && fabsf(v) >= 1000) dec = 0;
	snprintf(num, nn, "%.*f", dec, v);
	if (b->unit == BU_KW && v < 0) *col = REGEN;
}

/* ---- building ---- */
static const lv_font_t *gf_min(int weight, float of_cell, float min) /* a share of the cell's height, [min] px at least, in 2 px steps */
{
	return font_px(weight, 2 * ri(fmaxf(GG.ch * of_cell, min) / 2));
}
static const lv_font_t *gf(int weight, float of_cell) { return gf_min(weight, of_cell, px(11)); }
/* a figure: Light where it is big enough to stay readable, Regular under 48 px (thin strokes wash out on a dim panel) */
static int gfig_weight(float of_cell) { return GG.ch * of_cell < 48 ? REGULAR : LIGHT; }
static const lv_font_t *gfig(float of_cell) { return gf(gfig_weight(of_cell), of_cell); }
static const lv_font_t *gunit(float of_cell) { return gf_min(REGULAR, of_cell, 15); } /* a unit: 15 px at least (the Dash) */
static float gpad(void) { return GG.ch * 0.09f; }
static lv_obj_t *grun(lv_obj_t *card) { return run_new(card); } /* (its cache freed with it) */
static lv_obj_t *glabel(lv_obj_t *card, int weight, float of_cell, uint32_t c) { return label(card, gf(weight, of_cell), c); }
/* every caption and header one style: capitals, Medium, 54 % white, 16 px at least, a little letter spacing */
static lv_obj_t *gcap(lv_obj_t *card)
{
	lv_obj_t *l = label(card, gf_min(MEDIUM, 0.13f, 16), W54);
	lv_obj_set_style_text_letter_space(l, ri(fmaxf(GG.ch * 0.13f, 16) * 0.04f), 0);
	return l;
}
/* a caption held to [w] px across, cut with dots; centred in it, or from the left */
static lv_obj_t *gcap_in(lv_obj_t *l, float w, bool centre)
{
	lv_obj_set_size(l, ri(w), lv_font_get_line_height(lv_obj_get_style_text_font(l, 0))); /* (one line: dots, not a wrap) */
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
	if (centre) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	return l;
}
/* a caption's words in capitals (the stats' names are written as sentences) */
static const char *gupper(const char *w)
{
	static char b[4][64];
	static int n;
	char *o = b[n++ & 3];
	size_t k = 0;
	for (; w[k] && k + 1 < sizeof b[0]; k++) o[k] = (char)((unsigned char)w[k] < 128 ? toupper((unsigned char)w[k]) : w[k]);
	o[k] = 0;
	return o;
}
static void gw_tap(lv_event_t *e);
static void gw_long(lv_event_t *e);
static void gw_opt_tap(lv_event_t *e);
static void gw_x_tap(lv_event_t *e);
static void gw_stop_tap(lv_event_t *e);
static void gw_drag(lv_event_t *e);
static void gw_resize(lv_event_t *e);
static bool flow(int stat) { return bt_stats[stat].unit == BU_KW || bt_stats[stat].unit == BU_A; }
static lv_obj_t *garc(lv_obj_t *card, float side, float lo, float hi, uint32_t c, bool from0)
{
	lv_obj_t *a = lv_arc_create(card);
	lv_obj_remove_style_all(a);
	lv_obj_set_size(a, ri(side), ri(side));
	lv_arc_set_rotation(a, 135);
	lv_arc_set_bg_angles(a, 0, 270);
	if (lo < 0 && from0) lo = 0, hi = fmaxf(hi, 0); /* a flow across 0 (power): its size from 0, regen in green (garc_set's colour) */
	lv_arc_set_range(a, (int32_t)(lo * 10), (int32_t)(hi * 10));
	lv_arc_set_value(a, (int32_t)(lo * 10));
	float w = side * 0.08f;
	lv_obj_set_style_arc_width(a, ri(w), LV_PART_MAIN);
	lv_obj_set_style_arc_width(a, ri(w), LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(a, rgb(GRID_TRACK), LV_PART_MAIN); /* (translucent: seen on any card's white) */
	lv_obj_set_style_arc_opa(a, opa(GRID_TRACK), LV_PART_MAIN);
	lv_obj_set_style_arc_color(a, rgb(c), LV_PART_INDICATOR);
	lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(a, true, LV_PART_MAIN);
	lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
	lv_obj_set_clickable(a, false);
	return a;
}
static lv_obj_t *gbar(lv_obj_t *card, float w, float h, float lo, float hi, bool from0)
{
	lv_obj_t *b = lv_bar_create(card);
	lv_obj_remove_style_all(b);
	lv_obj_set_size(b, ri(w), ri(h));
	if (lo < 0 && from0) lo = 0, hi = fmaxf(hi, 0); /* as the arc: a flow's size from 0, regen in green */
	lv_bar_set_range(b, (int32_t)(lo * 10), (int32_t)(hi * 10));
	lv_obj_set_style_bg_color(b, rgb(GRID_TRACK), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(b, opa(GRID_TRACK), LV_PART_MAIN);
	lv_obj_set_style_bg_color(b, rgb(ACCENT), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_radius(b, ri(h / 2), LV_PART_MAIN);
	lv_obj_set_style_radius(b, ri(h / 2), LV_PART_INDICATOR);
	return b;
}
static bool numeric(int stat) { return bt_stats[stat].lo < bt_stats[stat].hi && bt_stats[stat].unit != BU_ONOFF && bt_stats[stat].unit != BU_OPEN; }
static bool binary(int stat) { return bt_stats[stat].unit == BU_ONOFF || bt_stats[stat].unit == BU_OPEN; } /* (on / off, open / shut) */
/* a gauge's or a bar's range: the stat's; on / off and open / shut 0..1 (full when on or open); none for a word */
static bool grange(int stat, float *lo, float *hi)
{
	if (binary(stat)) return *lo = 0, *hi = 1, true;
	*lo = bt_stats[stat].lo, *hi = bt_stats[stat].hi;
	return numeric(stat);
}
/* an option button inside a card (a 2x2 action's choices, the media's controls): [arg] the widget and the option */
static lv_obj_t *gopt(lv_obj_t *card, int i, int j, float x, float y, float w, float h, const char *word)
{
	lv_obj_t *o = box(card);
	place(o, x, y, w, h);
	fill(o, 0xFF2A2A30u);
	lv_obj_set_style_radius(o, ri(h * 0.25f), 0);
	pressed_look(o, 0x40FFFFFF);
	tappable(o, gw_opt_tap, (i << 8) | j, 0);
	lv_obj_add_event_cb(o, gw_press_at, LV_EVENT_PRESSED, NULL);
	lv_obj_t *l = label(o, gf(MEDIUM, h > GG.ch * 0.3f ? 0.15f : 0.13f), WHITE);
	lv_label_set_text(l, word);
	lv_obj_center(l);
	return o;
}
/* ---- a button's state, as the car reports it over Bluetooth: lit while it is on (a door open, the heater on, the gear it
 * sets); a button with choices lights the one the car is at. The functions with no state the Commander carries stay
 * plain. ---- */
enum { AR_ON, AR_OFF, AR_EQ, AR_PAIR, AR_OPT, AR_MASSAGE_L, AR_MASSAGE_R }; /* AR_PAIR: v or v + 1 */
static const struct { const char *group, *name; int8_t stat; uint8_t how; int16_t v; } act_rules[] = {
	{"Open", "Trunk", BS_TRUNK, AR_ON, 0}, {"Open", "Frunk", BS_FRUNK, AR_ON, 0},
	{"Open", "Front Left Door", BS_DOOR_FL, AR_ON, 0}, {"Open", "Front Right Door", BS_DOOR_FR, AR_ON, 0},
	{"Open", "Rear Left Door", BS_DOOR_RL, AR_ON, 0}, {"Open", "Rear Right Door", BS_DOOR_RR, AR_ON, 0},
	{"Autopilot", "Cruise Control", BS_AUTOPILOT, AR_EQ, 1}, {"Autopilot", "Autopilot", BS_AUTOPILOT, AR_PAIR, 2},
	{"Autopilot", "Autopilot ON", BS_AUTOPILOT, AR_PAIR, 2}, {"Autopilot", "Follow Distance", BS_FOLLOW, AR_OPT, 0},
	{"Heated Seats", "Toggle FL", BS_SEAT_FL, AR_ON, 0}, {"Heated Seats", "On/Off FL", BS_SEAT_FL, AR_ON, 0},
	{"Heated Seats", "Toggle FR", BS_SEAT_FR, AR_ON, 0}, {"Heated Seats", "On/Off FR", BS_SEAT_FR, AR_ON, 0},
	{"Heated Seats", "Toggle RL", BS_SEAT_RL, AR_ON, 0}, {"Heated Seats", "On/Off RL", BS_SEAT_RL, AR_ON, 0},
	{"Heated Seats", "Toggle RR", BS_SEAT_RR, AR_ON, 0}, {"Heated Seats", "On/Off RR", BS_SEAT_RR, AR_ON, 0},
	{"Heated Seats", "Toggle RC", BS_SEAT_RC, AR_ON, 0}, {"Heated Seats", "On/Off RC", BS_SEAT_RC, AR_ON, 0},
	{"Seat Cooling", "Toggle FL", BS_COOL_FL, AR_ON, 0}, {"Seat Cooling", "On/Off FL", BS_COOL_FL, AR_ON, 0},
	{"Seat Cooling", "Toggle FR", BS_COOL_FR, AR_ON, 0}, {"Seat Cooling", "On/Off FR", BS_COOL_FR, AR_ON, 0},
	{"Seat Massage", "Left Seat Massage", -1, AR_MASSAGE_L, 0}, {"Seat Massage", "Right Seat Massage", -1, AR_MASSAGE_R, 0},
	{"Climate Control", "Steering Wheel Heater", BS_WHEEL_HEAT, AR_ON, 0},
	{"Climate Control", "Defog/Defrost", BS_DEFOG, AR_ON, 0},
	{"Climate Control", "Recirculation Toggle", BS_RECIRC, AR_ON, 0}, {"Climate Control", "Recirculation On", BS_RECIRC, AR_ON, 0},
	{"Climate Control", "Recirculation Fresh", BS_RECIRC, AR_OFF, 0},
	{"Climate Control", "AC Toggle", BS_AC, AR_ON, 0}, {"Climate Control", "AC On", BS_AC, AR_ON, 0},
	{"Climate Control", "Bioweapon Defence", BS_BIOWEAPON, AR_ON, 0},
	{"Climate Control", "Climate System ON/OFF", BS_HVAC, AR_ON, 0},
	{"Climate Control", "Vent Windows", BS_VENT_WINDOWS, AR_ON, 0},
	{"Headlights", "High Beam", BS_HIGH_BEAM, AR_ON, 0}, {"Headlights", "Low Beam", BS_LOW_BEAM, AR_ON, 0},
	{"Headlights", "Fog Lights (beta)", BS_FOG_F, AR_ON, 0}, {"Headlights", "Fog Lights Rear (beta)", BS_FOG_R, AR_ON, 0},
	{"Headlights", "Fog Lights all (beta)", BS_FOG_F, AR_ON, 0},
	{"Gear Shift", "Set to P", BS_GEAR, AR_EQ, 'P'}, {"Gear Shift", "Set to R", BS_GEAR, AR_EQ, 'R'},
	{"Gear Shift", "Set to N", BS_GEAR, AR_EQ, 'N'}, {"Gear Shift", "Set to D", BS_GEAR, AR_EQ, 'D'},
	{"Lock / Unlock", "Toggle", BS_LOCKED, AR_ON, 0}, {"Lock / Unlock", "Lock", BS_LOCKED, AR_ON, 0},
};
/* a button's group as the grid shows it: a category, not a verb (the S3XY app's own names stay the keys, and the car
 * panel's) */
static const char *act_group(int k)
{
	static const char *const was[][2] = {{"Open", "Body"}, {"Lock / Unlock", "Locks"}, {"Others", "More"},
					     {"Climate Control", "Climate"}, {"Traction Control", "Traction"},
					     {"Ride And Handling", "Handling"}, {"Seat Adjustment", "Seat position"},
					     {"Regen Braking", "Regen"}, {"Stopping Mode", "Stopping"}, {"Gear Shift", "Gear"}};
	for (size_t j = 0; j < sizeof was / sizeof *was; j++)
		if (!strcmp(cmdr_car_acts[k].group, was[j][0])) return was[j][1];
	return cmdr_car_acts[k].group;
}
/* a button's icon (car_icons_gen.h, the app's kActionIcons), alone on the card: its size, held to the [room] over its
 * state (the 2x2 alone bigger) */
static float act_icon_d(gsz_t z, float room) { return fminf(GG.ch * (z.h == 2 ? 0.7f : 0.44f), room); }
/* the words a button's first [n] choices all start with, to a space ("Profile "), or 0: on its choice buttons they say
 * only what differs */
static size_t opt_common(const cmdr_car_act *a, int n)
{
	const char *w[4];
	for (int j = 0; j < n && j < 4; j++) { /* (each as its button says it: after any "Group: ") */
		const char *c = strstr(cmdr_car_words[a->first + j], ": ");
		w[j] = c ? c + 2 : cmdr_car_words[a->first + j];
	}
	const char *w0 = w[0];
	size_t cut = 0;
	for (size_t k = 0; w0[k]; k++) {
		if (w0[k] != ' ') continue;
		bool all = true;
		for (int j = 1; j < n && j < 4 && all; j++) all = !strncmp(w[j], w0, k + 1) && w[j][k + 1];
		if (all && w0[k + 1]) cut = k + 1;
		else break;
	}
	return cut;
}
static bool act_multi(int r) { return r >= 0 && (act_rules[r].how == AR_OPT || act_rules[r].how == AR_MASSAGE_L || act_rules[r].how == AR_MASSAGE_R); }
static int act_rule(int k)
{
	for (int r = 0; r < (int)(sizeof act_rules / sizeof *act_rules); r++)
		if (!strcmp(act_rules[r].group, cmdr_car_acts[k].group) && !strcmp(act_rules[r].name, cmdr_car_acts[k].name)) return r;
	return -1;
}
/* [j]: the option, or -1 the button as a whole (one with choices shown as its name: lit only for a massage running);
 * lit as the car reports it now (no data: not lit) */
static bool act_lit(int r, int k, int j, const dash_state_t *s)
{
	if (r < 0 || !s->live) return false;
	if (j < 0 && cmdr_car_acts[k].n == 1) j = 0;
	int opt = j >= 0 ? cmdr_car_opts[cmdr_car_acts[k].first + j].state : -1;
	switch (act_rules[r].how) {
	case AR_MASSAGE_L: return j < 0 ? massage_mode(s->massage_l) : s->massage_l == opt;
	case AR_MASSAGE_R: return j < 0 ? massage_mode(s->massage_r) : s->massage_r == opt;
	default: break;
	}
	if (j < 0) return false;
	float v = s->gs[act_rules[r].stat];
	if (isnan(v)) return false;
	switch (act_rules[r].how) {
	case AR_ON: return v != 0;
	case AR_OFF: return v == 0;
	case AR_EQ: return lroundf(v) == act_rules[r].v;
	case AR_PAIR: return lroundf(v) == act_rules[r].v || lroundf(v) == act_rules[r].v + 1; /* (as the stat: steering is 2, 3) */
	case AR_OPT: return lroundf(v) == opt;
	default: return false;
	}
}
/* The media controls' icons, drawn on their buttons (no icon asset): previous (a bar and two triangles left), play /
 * pause (a triangle and two bars), next (two triangles right and a bar); [user data] which */
static void gmedia_tri(lv_layer_t *l, float x0, float x1, float cy, float h, uint32_t c)
{
	lv_draw_triangle_dsc_t t;
	lv_draw_triangle_dsc_init(&t);
	t.color = rgb(c), t.opa = LV_OPA_COVER;
	t.p[0].x = (int32_t)x0, t.p[0].y = (int32_t)(cy - h / 2), t.p[1].x = (int32_t)x0, t.p[1].y = (int32_t)(cy + h / 2);
	t.p[2].x = (int32_t)x1, t.p[2].y = (int32_t)cy;
	lv_draw_triangle(l, &t);
}
static void gmedia_bar(lv_layer_t *l, float x, float w, float cy, float h, uint32_t c)
{
	lv_draw_rect_dsc_t r;
	lv_draw_rect_dsc_init(&r);
	r.bg_color = rgb(c), r.radius = 1;
	lv_area_t a = {ri(x), ri(cy - h / 2), ri(x + w) - 1, ri(cy + h / 2) - 1};
	lv_draw_rect(l, &r, &a);
}
static void gmedia_draw(lv_event_t *e)
{
	lv_obj_t *o = lv_event_get_target_obj(e);
	lv_layer_t *l = lv_event_get_layer(e);
	int k = (int)(intptr_t)lv_event_get_user_data(e);
	lv_area_t a;
	lv_obj_get_coords(o, &a);
	float h = (a.y2 - a.y1 + 1) * 0.4f, cx = (a.x1 + a.x2 + 1) / 2.0f, cy = (a.y1 + a.y2 + 1) / 2.0f, t = h * 0.75f, b = h * 0.18f;
	uint32_t c = WHITE;
	if (k == 0) { /* previous: a bar, then two triangles pointing left */
		float x = cx - (b + 2 * t) / 2;
		gmedia_bar(l, x, b, cy, h, c), gmedia_tri(l, x + b + t, x + b, cy, h, c), gmedia_tri(l, x + b + 2 * t, x + b + t, cy, h, c);
	} else if (k == 2) { /* next: two triangles pointing right, then a bar */
		float x = cx - (b + 2 * t) / 2;
		gmedia_tri(l, x, x + t, cy, h, c), gmedia_tri(l, x + t, x + 2 * t, cy, h, c), gmedia_bar(l, x + 2 * t, b, cy, h, c);
	} else { /* play / pause: a triangle, then two bars */
		float g = h * 0.22f, x = cx - (t + g + 3 * b) / 2;
		gmedia_tri(l, x, x + t, cy, h, c), gmedia_bar(l, x + t + g, b, cy, h, c), gmedia_bar(l, x + t + g + 2 * b, b, cy, h, c);
	}
}
static void gw_remove_tap(lv_event_t *e);
static void gw_build(int i)
{
	const gwid_t *g = &gw[i];
	float W = gv[i].w * GG.cw + (gv[i].w - 1) * GG.gap, H = gv[i].h * GG.ch + (gv[i].h - 1) * GG.gap, p = gpad();
	lv_obj_t *c = gv[i].card = box(grid_page[gv[i].page]);
	place(c, GG.x0 + gv[i].col * (GG.cw + GG.gap), GG.y0 + gv[i].row * (GG.ch + GG.gap), W, H);
	fill(c, GRID_CARD);
	lv_obj_set_style_radius(c, ri(GG.ch * 0.12f), 0);
	pressed_look(c, 0x30FFFFFF);
	tappable(c, gw_tap, i, 0);
	lv_obj_set_press_lock(c, true); /* kept while the finger moves: a swipe over several cards is one gesture */
	lv_obj_add_event_cb(c, gw_long, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
	lv_obj_add_event_cb(c, gw_drag, LV_EVENT_PRESSED, (void *)(intptr_t)i); /* the edit mode's drag and drop */
	lv_obj_add_event_cb(c, gw_drag, LV_EVENT_PRESSING, (void *)(intptr_t)i);
	lv_obj_add_event_cb(c, gw_drag, LV_EVENT_RELEASED, (void *)(intptr_t)i);
	lv_obj_add_event_cb(c, gw_drag, LV_EVENT_PRESS_LOST, (void *)(intptr_t)i);
	lv_obj_set_gesture_bubble(c, true);
	memset(gv[i].t, 0, sizeof gv[i].t);
	gv[i].arc = gv[i].bar = NULL;
	gv[i].W = W, gv[i].H = H; /* (its lowest and highest: the rebuild's to keep or forget) */
	memset(gv[i].fit_num, 0, sizeof gv[i].fit_num), memset(gv[i].fit_big, 0, sizeof gv[i].fit_big);
	memset(gv[i].room, 0, sizeof gv[i].room);
	gsz_t z = {gv[i].w, gv[i].h};
	float side = fminf(z.h == 2 ? H : H, z.w >= 2 ? fminf(W, H) : W) - 2 * p;
	switch (g->type) {
	case GW_STAT: {
		int st = g->arg[0];
		if (z.w == 1 && z.h == 2) { /* tall: the label, the figure, a bar up the rest */
			gv[i].t[0] = gcap_in(gcap(c), W - p, true);
			align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(p));
			gv[i].t[1] = grun(c);
			float lo, hi;
			if (grange(st, &lo, &hi)) {
				align(gv[i].t[1], LV_ALIGN_TOP_MID, 0, ri(p + GG.ch * 0.22f));
				float top = p + GG.ch * 0.8f;
				gv[i].bar = gbar(c, W * 0.22f, H - top - p, lo, hi, flow(st));
				align(gv[i].bar, LV_ALIGN_BOTTOM_MID, 0, -ri(p));
			} else {
				align(gv[i].t[1], LV_ALIGN_CENTER, 0, ri(GG.ch * 0.1f)); /* (a word: in the middle, big) */
			}
		} else if (z.w == 1) { /* the label over the figure */
			gv[i].t[0] = gcap_in(gcap(c), W - p, true);
			align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(p));
			gv[i].t[1] = grun(c);
			align(gv[i].t[1], LV_ALIGN_CENTER, 0, ri(GG.ch * 0.1f));
		} else if (z.h == 1) { /* its name, the figure, a bar */
			gv[i].t[0] = gcap_in(gcap(c), W - 2 * p, false);
			align(gv[i].t[0], LV_ALIGN_TOP_LEFT, ri(p), ri(p));
			gv[i].t[1] = grun(c);
			align(gv[i].t[1], LV_ALIGN_LEFT_MID, ri(p), ri(GG.ch * 0.08f));
			float lo, hi;
			if (grange(st, &lo, &hi)) {
				gv[i].bar = gbar(c, W - 2 * p, GG.ch * 0.06f, lo, hi, flow(st));
				align(gv[i].bar, LV_ALIGN_BOTTOM_MID, 0, -ri(p));
			}
		} else if (z.h == 4) { /* the square, full height: the gauge alone, big, its figure and its name in it */
			float gs = fminf(W, H) - 2 * p;
			float lo, hi;
			if (grange(st, &lo, &hi)) {
				gv[i].arc = garc(c, gs, lo, hi, ACCENT, flow(st));
				lv_obj_center(gv[i].arc);
			}
			gv[i].t[1] = grun(c);
			align(gv[i].t[1], LV_ALIGN_CENTER, 0, -ri(gs * 0.05f));
			gv[i].t[0] = gcap_in(label(c, gf_min(MEDIUM, 0.2f, 16), W54), gs * 0.6f, true);
			align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(H / 2 + gs * 0.15f));
		} else { /* a gauge; the 4x2 its name, the figure and the session's lowest and highest beside it */
			float gx = z.w >= 4 ? (2 * GG.cw + GG.gap) / 2 : W / 2;
			float lo, hi;
			if (grange(st, &lo, &hi)) {
				gv[i].arc = garc(c, side, lo, hi, ACCENT, flow(st));
				align(gv[i].arc, LV_ALIGN_TOP_LEFT, ri(gx - side / 2), ri((H - side) / 2));
			}
			gv[i].t[1] = grun(c);
			if (z.w >= 4) { /* the figure in the gauge; its name, the session's lowest and highest beside it (words
			                 * left, figures right) */
				float rx = 2 * GG.cw + GG.gap + p;
				gv[i].t[0] = gcap_in(glabel(c, REGULAR, 0.18f, W70), W - rx - p, false);
				align(gv[i].t[0], LV_ALIGN_TOP_LEFT, ri(rx), ri(p * 1.5f));
				align(gv[i].t[1], LV_ALIGN_RIGHT_MID, -ri(p), ri(GG.ch * 0.06f));
				gv[i].t[2] = grun(c);
				float hy = H / 2 - p - GG.ch * 0.25f; /* the HIGH row's middle */
				align(gv[i].t[2], LV_ALIGN_RIGHT_MID, -ri(p), ri(hy));
				gv[i].t[4] = gcap(c), gv[i].t[5] = gcap(c);
				lv_label_set_text(gv[i].t[4], "LOW"), lv_label_set_text(gv[i].t[5], "HIGH");
				align(gv[i].t[4], LV_ALIGN_LEFT_MID, ri(rx), ri(GG.ch * 0.06f));
				align(gv[i].t[5], LV_ALIGN_LEFT_MID, ri(rx), ri(hy));
				gv[i].t[3] = grun(c);
				align(gv[i].t[3], LV_ALIGN_CENTER, ri(gx - W / 2), -ri(GG.ch * 0.04f));
			} else { /* the caption where the other gauges have theirs */
				gv[i].t[0] = gcap_in(gcap(c), side * 0.6f, true);
				align(gv[i].t[1], LV_ALIGN_CENTER, 0, -ri(GG.ch * 0.06f));
				align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(H / 2 + GG.ch * 0.3f));
			}
		}
		break;
	}
	case GW_ACT: {
		const cmdr_car_act *a = &cmdr_car_acts[g->arg[0]];
		fill(c, GRID_CTL);
		pressed_look(c, 0x40FFFFFF);
		gv[i].rule = (int8_t)act_rule(g->arg[0]), gv[i].pend = false;
		/* its options as buttons, in one row, big enough for a finger on the move (the 2x2) */
		bool opts = z.h == 2 && a->n > 1;
		float bh = GG.ch * 0.45f;
		if (opts) {
			int n = a->n < 4 ? a->n : 4;
			float g8 = p * 0.6f, bw = (W - 2 * p - (n - 1) * g8) / n;
			size_t cut = opt_common(a, n); /* ("Profile 1".."Profile 4": 1..4, the word they share left out) */
			for (int j = 0; j < n; j++) {
				const char *w = cmdr_car_words[a->first + j];
				const char *colon = strstr(w, ": ");
				gv[i].t[2 + j] = gopt(c, i, j, p + j * (bw + g8), H - p - bh, bw, bh, (colon ? colon + 2 : w) + cut);
			}
		}
		/* its icon alone (the name is the car panel's and the picker's: here it never fits, nor loops): in the middle of
		 * what is over its state, or over its choices */
		bool st = gv[i].rule >= 0 && !(act_multi(gv[i].rule) && opts && a->n <= 4);
		float word = act_multi(gv[i].rule) ? GG.ch * 0.24f : GG.ch * 0.14f; /* (a word under it takes more than a dash) */
		float bot = opts ? p * 1.6f + bh : st ? p * 1.1f + word : p, top = st || opts ? p : bot;
		float d = act_icon_d(z, H - top - bot);
		if (car_act_badged[g->arg[0]]) d = fminf(d * 1.3f, H - top - bot); /* (its badge read: the symbol 70 % of it) */
		d = fminf(d, W - 2 * p); /* (never past its card) */
		align(icon_px(c, car_act_icon[g->arg[0]], WHITE, d), LV_ALIGN_TOP_MID, 0, ri(top + (H - top - bot - d) / 2));
		if (gv[i].rule >= 0 && !(act_multi(gv[i].rule) && gv[i].t[2] && a->n <= 4)) { /* its state under its icon: a dash (on / off), or a
			* word (one of more states; the 2x2's choices show it themselves) */
			lv_align_t at = LV_ALIGN_BOTTOM_MID; /* (under its icon, centred, at every size) */
			int32_t x = 0, y = -ri(gv[i].t[2] ? p * 1.6f + GG.ch * 0.45f : p * 1.1f);
			if (act_multi(gv[i].rule)) {
				gv[i].t[6] = label(c, gf_min(MEDIUM, 0.16f, 15), ACCENT);
				lv_label_set_text(gv[i].t[6], "");
				align(gv[i].t[6], at, x, y + ri(p * 0.3f));
			} else {
				gv[i].t[6] = box(c);
				lv_obj_set_size(gv[i].t[6], ri(GG.ch * 0.2f), ri(fmaxf(GG.ch * 0.035f, 3)));
				lv_obj_set_style_radius(gv[i].t[6], LV_RADIUS_CIRCLE, 0);
				fill(gv[i].t[6], W38);
				align(gv[i].t[6], at, x, y);
			}
		}
		break;
	}
	case GW_COMBO:
		for (int k = 1; k < 3 && z.h == 1; k++) { /* the thirds apart */
			lv_obj_t *d = box(c);
			place(d, p + (W - 2 * p) * k / 3, H * 0.28f, 1, H * 0.5f);
			fill(d, W12);
		}
		for (int k = 0; k < 3; k++) {
			/* (the 2x1's thirds are narrow on the Dash: its captions 14 px at least, no letter spacing) */
			gv[i].t[k] = z.h == 1 ? gcap_in(label(c, gf_min(MEDIUM, 0.13f, 14), W54), (W - 2 * p) / 3 - p * 0.2f, true)
			                      : gcap_in(gcap(c), (W - 2 * p) * 0.4f, false);
			gv[i].t[3 + k] = grun(c);
			if (z.h == 1) {
				float cx = p + (W - 2 * p) * (k + 0.5f) / 3 - W / 2;
				align(gv[i].t[k], LV_ALIGN_TOP_MID, ri(cx), ri(p));
				align(gv[i].t[3 + k], LV_ALIGN_CENTER, ri(cx), ri(GG.ch * 0.1f));
			} else {
				float y = p + (H - 2 * p) * (k + 0.5f) / 3 - H / 2;
				align(gv[i].t[k], LV_ALIGN_LEFT_MID, ri(p), ri(y));
				align(gv[i].t[3 + k], LV_ALIGN_RIGHT_MID, -ri(p), ri(y));
			}
		}
		break;
	case GW_NAV: { /* time to go the figure a glance wants; the destination under it */
		if (z.h == 2) { /* a column: the destination, time to go (and the arrival), the distance and the charge left */
			lv_obj_t *col = box(c);
			place(col, p, p, W - 2 * p, H - 2 * p);
			lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
			lv_obj_set_style_pad_row(col, ri(GG.ch * 0.04f), 0);
			lv_obj_set_clickable(col, false);
			gv[i].t[0] = glabel(col, MEDIUM, 0.22f, WHITE);
			lv_obj_set_width(gv[i].t[0], ri(W - 2 * p));
			lv_label_set_long_mode(gv[i].t[0], LV_LABEL_LONG_MODE_WRAP);
			gv[i].t[1] = grun(col);
			gv[i].t[2] = glabel(col, REGULAR, 0.2f, W70);
			lv_obj_set_width(gv[i].t[2], ri(W - 2 * p));
			lv_label_set_long_mode(gv[i].t[2], LV_LABEL_LONG_MODE_DOTS);
			break;
		}
		bool wide = z.w >= 4;
		gv[i].t[1] = grun(c); /* time to go */
		align(gv[i].t[1], LV_ALIGN_TOP_LEFT, ri(wide ? W / 2 + p : p), ri(p));
		gv[i].t[0] = glabel(c, wide ? MEDIUM : REGULAR, wide ? 0.22f : 0.16f, wide ? WHITE : W70); /* the destination */
		lv_obj_set_width(gv[i].t[0], ri((wide ? W / 2 : W) - 2 * p));
		lv_label_set_long_mode(gv[i].t[0], LV_LABEL_LONG_MODE_DOTS);
		align(gv[i].t[0], wide ? LV_ALIGN_TOP_LEFT : LV_ALIGN_BOTTOM_LEFT, ri(p), wide ? ri(p) : -ri(p));
		if (wide) { /* the arrival, the distance, the charge left */
			gv[i].t[2] = glabel(c, REGULAR, 0.16f, W70);
			lv_obj_set_width(gv[i].t[2], ri(W / 2 - 2 * p));
			lv_label_set_long_mode(gv[i].t[2], LV_LABEL_LONG_MODE_DOTS);
			align(gv[i].t[2], LV_ALIGN_BOTTOM_LEFT, ri(W / 2 + p), -ri(p));
		}
		break;
	}
	case GW_MEDIA:
		gv[i].t[0] = glabel(c, MEDIUM, z.h == 2 ? 0.26f : 0.22f, WHITE); /* the title */
		lv_obj_set_width(gv[i].t[0], ri((z.w >= 4 && z.h == 1 ? W / 2 : W) - 2 * p));
		lv_label_set_long_mode(gv[i].t[0], z.h == 2 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
		gv[i].t[1] = glabel(c, REGULAR, z.h == 2 ? 0.2f : 0.16f, W70); /* the artist (the 4x2: and the source) */
		lv_obj_set_width(gv[i].t[1], ri(W - 2 * p));
		lv_label_set_long_mode(gv[i].t[1], LV_LABEL_LONG_MODE_DOTS);
		if (z.h == 2) { /* the title and the artist stacked; the progress and the controls along the foot */
			lv_obj_t *col = box(c);
			place(col, p, p, W - 2 * p, H * 0.55f);
			lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
			lv_obj_set_style_pad_row(col, ri(GG.ch * 0.04f), 0);
			lv_obj_set_clickable(col, false);
			lv_obj_set_parent(gv[i].t[0], col), lv_obj_set_parent(gv[i].t[1], col);
			float bw = (W - 4 * p) / 3, bh = GG.ch * 0.45f;
			gv[i].bar = gbar(c, W - 2 * p, GG.ch * 0.05f, 0, 100, false);
			align(gv[i].bar, LV_ALIGN_BOTTOM_MID, 0, -ri(p * 2 + bh));
			static const char *const ctl[][2] = {{"Previous Song", "Previous"}, {"Play/Pause/Mute", "Play / Pause"}, {"Next song", "Next"}};
			for (int j = 0; j < 3; j++)
				if (act_find("Media", ctl[j][0]) >= 0) { /* icons, not words (quicker to read on the move) */
					lv_obj_t *o = gopt(c, i, j, p + j * (bw + p), H - p - bh, bw, bh, "");
					lv_obj_add_event_cb(o, gmedia_draw, LV_EVENT_DRAW_MAIN_END, (void *)(intptr_t)j);
				}
		} else if (z.w >= 4) { /* the title left; the artist, the progress and the source right */
			align(gv[i].t[0], LV_ALIGN_LEFT_MID, ri(p), 0);
			lv_obj_set_width(gv[i].t[1], ri(W / 2 - 2 * p));
			align(gv[i].t[1], LV_ALIGN_TOP_LEFT, ri(W / 2 + p), ri(p));
			gv[i].t[2] = glabel(c, REGULAR, 0.16f, W70);
			lv_obj_set_width(gv[i].t[2], ri(W / 2 - 2 * p));
			lv_label_set_long_mode(gv[i].t[2], LV_LABEL_LONG_MODE_DOTS);
			align(gv[i].t[2], LV_ALIGN_BOTTOM_LEFT, ri(W / 2 + p), -ri(p));
			gv[i].bar = gbar(c, W / 2 - 2 * p, GG.ch * 0.05f, 0, 100, false);
			align(gv[i].bar, LV_ALIGN_LEFT_MID, ri(W / 2 + p), 0);
		} else {
			align(gv[i].t[0], LV_ALIGN_TOP_LEFT, ri(p), ri(p));
			align(gv[i].t[1], LV_ALIGN_BOTTOM_LEFT, ri(p), -ri(p));
		}
		break;
	case GW_SPEED:
	case GW_POWER:
	case GW_BATTERY: {
		if (z.w == 1 && z.h == 2) { /* tall: the figure, its word, a bar up the rest (power's from 0) */
			float lo = g->type == GW_POWER ? -100 : 0, hi = g->type == GW_SPEED ? (S.kph ? 200 : 125) : g->type == GW_POWER ? 300 : 100;
			gv[i].t[1] = grun(c);
			align(gv[i].t[1], LV_ALIGN_TOP_MID, 0, ri(p));
			gv[i].t[0] = g->type == GW_POWER ? gcap(c) : glabel(c, REGULAR, 0.15f, W54);
			align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(p + GG.ch * 0.5f));
			float top = p + GG.ch * 0.8f;
			gv[i].bar = gbar(c, W * 0.22f, H - top - p, lo, hi, true);
			align(gv[i].bar, LV_ALIGN_BOTTOM_MID, 0, -ri(p));
			break;
		}
		if (z.h == 4) { /* the square, full height: the gauge alone, big (its figure and its word in it, nothing else) */
			float side = fminf(W, H) - 2 * p, lo = g->type == GW_POWER ? -100 : 0;
			float hi = g->type == GW_SPEED ? (S.kph ? 200 : 125) : g->type == GW_POWER ? 300 : 100;
			gv[i].arc = garc(c, side, lo, hi, g->type == GW_BATTERY ? REGEN : ACCENT, true);
			lv_obj_center(gv[i].arc);
			gv[i].t[1] = grun(c);
			align(gv[i].t[1], LV_ALIGN_CENTER, 0, -ri(side * 0.05f));
			gv[i].t[0] = g->type == GW_POWER ? label(c, gf_min(MEDIUM, 0.2f, 16), W54) : glabel(c, REGULAR, 0.24f, W54);
			align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(H / 2 + side * 0.15f));
			break;
		}
		float sq = z.w >= 2 ? fminf(2 * GG.cw + GG.gap, H) : W, gx = z.w >= 4 ? (2 * GG.cw + GG.gap) / 2 : W / 2;
		if (z.h == 2) {
			float lo = g->type == GW_POWER ? -100 : 0, hi = g->type == GW_SPEED ? (S.kph ? 200 : 125) : g->type == GW_POWER ? 300 : 100;
			gv[i].arc = garc(c, sq - 2 * p, lo, hi, g->type == GW_BATTERY ? REGEN : ACCENT, true);
			align(gv[i].arc, LV_ALIGN_TOP_LEFT, ri(gx - (sq - 2 * p) / 2), ri((H - (sq - 2 * p)) / 2));
		}
		gv[i].t[1] = grun(c); /* the figure a little above the middle, its words under it */
		align(gv[i].t[1], z.h == 2 ? LV_ALIGN_CENTER : LV_ALIGN_TOP_MID, ri(gx - W / 2), z.h == 2 ? -ri(GG.ch * 0.1f) : ri(p + GG.ch * 0.06f));
		gv[i].t[0] = g->type == GW_POWER ? gcap(c) : glabel(c, REGULAR, 0.15f, W54); /* (km/h, the range: a unit, a figure) */
		align(gv[i].t[0], LV_ALIGN_TOP_MID, ri(gx - W / 2), ri(z.h == 2 ? H / 2 + GG.ch * 0.3f : GG.ch * 0.68f));
		if (z.w >= 4) /* the figures beside it: their words lined up on the left, the figures on the right */
			for (int k = 0; k < 4; k++) {
				float y = p + (k + 0.5f) * (H - 2 * p) / 4 - H / 2;
				gv[i].t[6 + k] = gcap(c);
				align(gv[i].t[6 + k], LV_ALIGN_LEFT_MID, ri(2 * GG.cw + GG.gap + p), ri(y));
				gv[i].t[2 + k] = grun(c);
				align(gv[i].t[2 + k], LV_ALIGN_RIGHT_MID, -ri(p), ri(y));
			}
		break;
	}
	case GW_TYRES:
		if (z.w == 1) {
			gv[i].t[0] = gcap(c);
			lv_label_set_text(gv[i].t[0], "TYRES");
			align(gv[i].t[0], LV_ALIGN_TOP_MID, 0, ri(p));
			gv[i].t[1] = grun(c);
			align(gv[i].t[1], LV_ALIGN_CENTER, 0, ri(GG.ch * 0.08f));
		} else { /* the car's outline, a pressure at each wheel */
			lv_obj_t *car = box(c);
			float cw_ = W * 0.18f, chh = H * 0.62f;
			place(car, (W - cw_) / 2, (H - chh) / 2, cw_, chh);
			border(car, W38, px(1.5f));
			lv_obj_set_style_radius(car, ri(cw_ * 0.3f), 0);
			for (int k = 0; k < 4; k++) {
				gv[i].t[k] = grun(c);
				align(gv[i].t[k], k % 2 ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, k % 2 ? -ri(p) : ri(p),
				      ri((k < 2 ? -1 : 1) * H * 0.22f));
			}
		}
		break;
	case GW_WARN:
		gv[i].t[0] = gcap(c);
		lv_label_set_text(gv[i].t[0], "WARNINGS");
		align(gv[i].t[0], LV_ALIGN_TOP_LEFT, ri(p), ri(p));
		gv[i].t[1] = glabel(c, MEDIUM, z.h == 2 ? 0.22f : 0.2f, WHITE); /* the critical ones (red), the 2x1's one */
		gv[i].t[2] = glabel(c, MEDIUM, z.h == 2 ? 0.22f : 0.2f, WARN);  /* the rest (amber) */
		for (int k = 1; k < 3; k++) {
			lv_obj_set_width(gv[i].t[k], ri(W - 2 * p));
			lv_label_set_long_mode(gv[i].t[k], z.h == 2 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
		}
		align(gv[i].t[1], LV_ALIGN_TOP_LEFT, ri(p), ri(p + GG.ch * 0.18f));
		gv[i].t[3] = glabel(c, REGULAR, 0.2f, W54); /* none: a calm word in the middle */
		lv_label_set_text(gv[i].t[3], "No warnings");
		lv_obj_center(gv[i].t[3]);
		break;
	case GW_CLOCK:
		gv[i].t[0] = grun(c); /* (fitted to the card: the Dash's 1x1 is narrow; AM / PM after it in 12 hours) */
		align(gv[i].t[0], LV_ALIGN_CENTER, 0, z.w == 1 ? 0 : -ri(GG.ch * 0.1f));
		if (z.w > 1) {
			gv[i].t[1] = glabel(c, REGULAR, 0.16f, W70);
			align(gv[i].t[1], LV_ALIGN_BOTTOM_MID, 0, -ri(p));
		}
		break;
	case GW_PROJ: {
		if (z.h >= 3) { /* the picture's widget */
			if (gpj && i == gpj_i) { /* the phone's picture on it, the decoder's to draw: nothing of LVGL's there */
				fill(c, BLACK);
				lv_obj_set_style_radius(c, 0, 0);
				lv_obj_set_clickable(c, false);
				break;
			}
			gv[i].t[0] = icon(c, &ic_aa, WHITE);
			lv_image_set_scale(gv[i].t[0], (uint32_t)(256 * GG.ch * 0.62f / ic_aa.header.h));
			align(gv[i].t[0], LV_ALIGN_CENTER, 0, -ri(GG.ch * 0.42f));
			gv[i].t[2] = glabel(c, MEDIUM, 0.22f, WHITE);
			gv[i].t[3] = glabel(c, REGULAR, 0.15f, W54);
			gv[i].t[4] = glabel(c, MEDIUM, 0.15f, W70);
			lv_label_set_text(gv[i].t[4], "STOP");
			tappable(gv[i].t[4], gw_stop_tap, i, GG.ch * 0.2f);
			lv_obj_add_event_cb(gv[i].t[4], gw_press_at, LV_EVENT_PRESSED, NULL);
			align(gv[i].t[4], LV_ALIGN_BOTTOM_RIGHT, -ri(p), -ri(p));
			break;
		}
		bool x = x_btn != NULL;
		/* the icons scaled to the card (the asset is the dash's small button's) */
		int32_t sc = (int32_t)(256 * GG.ch * (z.h > 1 ? 0.6f : 0.42f) / ic_aa.header.h);
		gv[i].t[0] = icon(c, &ic_aa, WHITE);
		lv_image_set_scale(gv[i].t[0], sc);
		align(gv[i].t[0], LV_ALIGN_CENTER, x && z.w > 1 ? -ri(W / 4) : 0, z.w > 1 || z.h > 1 ? -ri(GG.ch * 0.1f) : 0);
		if (x && z.w > 1) {
			gv[i].t[1] = icon(c, &ic_x, WHITE);
			lv_image_set_scale(gv[i].t[1], sc);
			tappable(gv[i].t[1], gw_x_tap, i, GG.ch * 0.2f);
			align(gv[i].t[1], LV_ALIGN_CENTER, ri(W / 4), -ri(GG.ch * 0.1f));
		}
		if (z.w > 1 || z.h > 1) {
			gv[i].t[2] = gcap(c);
			lv_label_set_text(gv[i].t[2], x ? "PROJECTION" : "ANDROID AUTO");
			align(gv[i].t[2], LV_ALIGN_BOTTOM_MID, 0, -ri(p));
		}
		break;
	}
	case GW_LINKS:
		if (z.w == 1) { /* two icons, coloured by their state: no words */
			gv[i].t[0] = icon(c, &ic_wifi_s, W38);
			gv[i].t[1] = icon(c, &ic_bt_s, W38);
			for (int k = 0; k < 2; k++) {
				lv_image_set_scale(gv[i].t[k], (uint32_t)(256 * GG.ch * 0.28f / ic_wifi_s.header.h));
				align(gv[i].t[k], LV_ALIGN_CENTER, (k ? 1 : -1) * ri(W * 0.2f), 0);
			}
			break;
		}
		gv[i].t[0] = grun(c);
		gv[i].t[1] = grun(c);
		align(gv[i].t[0], LV_ALIGN_LEFT_MID, ri(gpad()), -ri(GG.ch * 0.14f));
		align(gv[i].t[1], LV_ALIGN_LEFT_MID, ri(gpad()), ri(GG.ch * 0.14f));
		break;
	case GW_TRIP:
		gv[i].t[0] = gcap(c);
		align(gv[i].t[0], LV_ALIGN_TOP_LEFT, ri(p), ri(p));
		for (int k = 0; k < (z.w >= 4 ? 5 : z.h == 2 ? 4 : 2); k++) {
			gv[i].t[1 + k] = grun(c);
			float top = p + GG.ch * 0.22f, rest = H - top - p, rh = rest / 2; /* rows that fill what the header leaves */
			if (z.h == 1) align(gv[i].t[1 + k], LV_ALIGN_BOTTOM_LEFT, ri(p + k * (W - 2 * p) / 2), -ri(p));
			else if (z.w >= 4) /* three big figures, then the average and the time smaller under them */
				align(gv[i].t[1 + k], LV_ALIGN_LEFT_MID, ri(p + (k % 3) * (W - 2 * p) / 3), ri(top + (k < 3 ? 0.36f : 0.82f) * rest - H / 2));
			else align(gv[i].t[1 + k], LV_ALIGN_LEFT_MID, ri(p + (k % 2) * (W - 2 * p) / 2), ri(top + (k / 2 + 0.5f) * rh - H / 2));
		}
		break;
	}
	/* each run's room across (its text is fitted to it): the card less its padding, or its share of it */
	float full = W - 2 * p, beside = W - (2 * GG.cw + GG.gap) - 2 * p;
	float sq_ = z.w >= 2 ? fminf(2 * GG.cw + GG.gap, H) : W;
	for (int k = 0; k < GV_TXT; k++)
		if (gv[i].t[k] && lv_obj_check_type(gv[i].t[k], &lv_obj_class)) gv[i].room[k] = full;
	switch (g->type) {
	case GW_STAT:
		/* (in a gauge: its inner circle's width, less a margin; beside it: what its word leaves) */
		if (z.h == 4) gv[i].room[1] = (fminf(W, H) - 2 * p) * 0.56f;
		else if (z.h == 2 && z.w >= 4) gv[i].room[1] = gv[i].room[2] = beside * 0.62f, gv[i].room[3] = side * 0.56f;
		else if (z.h == 2 && z.w >= 2) gv[i].room[1] = side * 0.56f; /* (the 1x2: its width, as set above) */
		break;
	case GW_COMBO:
		for (int k = 3; k < 6; k++) gv[i].room[k] = z.h == 1 ? full / 3 - p * 0.3f : full * 0.6f;
		break;
	case GW_SPEED:
	case GW_POWER:
	case GW_BATTERY:
		gv[i].room[1] = z.h == 4 ? (fminf(W, H) - 2 * p) * 0.56f : z.w == 1 ? full : z.h == 2 ? (sq_ - 2 * p) * 0.56f : full;
		for (int k = 2; k < 6; k++) gv[i].room[k] = beside * 0.62f;
		break;
	case GW_TYRES:
		if (z.w > 1)
			for (int k = 0; k < 4; k++) gv[i].room[k] = (W - W * 0.18f) / 2 - p * 1.2f;
		break;
	case GW_TRIP:
		for (int k = 1; k < 6; k++) gv[i].room[k] = full / (z.w >= 4 ? 3 : 2) - p * 0.3f;
		break;
	case GW_NAV:
		if (z.w >= 4 && z.h == 1) gv[i].room[1] = W / 2 - 2 * p;
		break;
	default: break;
	}
	if (grid_edit && gw_type[g->type].n > 1 && !(gpj && i == gpj_i)) /* the edit mode: two corner handles to resize it */
		for (int k = 0; k < 2; k++) { /* 0 bottom-right, 1 top-left: the card's own corner drawn thick in the accent */
			float hs = fmaxf(GG.ch * 0.3f, 36), rad = GG.ch * 0.12f;
			int32_t bw = ri(px(1.5f)); /* (the edit mode's border: children sit inside it; the handle over it, flush) */
			lv_obj_t *h = box(c);
			lv_obj_set_size(h, ri(hs) + bw, ri(hs) + bw);
			align(h, k ? LV_ALIGN_TOP_LEFT : LV_ALIGN_BOTTOM_RIGHT, k ? -bw : bw, k ? -bw : bw);
			lv_obj_set_clickable(h, true);
			lv_obj_set_press_lock(h, true);
			lv_obj_set_style_radius(h, ri(rad), 0);
			lv_obj_set_style_border_side(h, k ? LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_TOP : LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM, 0);
			border(h, ACCENT, fmaxf(GG.ch * 0.035f, 3));
			void *ud = (void *)(intptr_t)(i << 1 | k);
			lv_obj_add_event_cb(h, gw_resize, LV_EVENT_PRESSED, ud);
			lv_obj_add_event_cb(h, gw_resize, LV_EVENT_PRESSING, ud);
			lv_obj_add_event_cb(h, gw_resize, LV_EVENT_RELEASED, ud);
			lv_obj_add_event_cb(h, gw_resize, LV_EVENT_PRESS_LOST, ud);
		}
	if (grid_edit && gw_n > 1 && !(gpj && i == gpj_i)) { /* the edit mode: a remove button at its top-right corner, a dark
		                                               * disc with a cross (no bright fill: nothing glares at night) */
		float d = fmaxf(GG.ch * 0.24f, 30), t = fmaxf(d * 0.08f, 2);
		lv_obj_t *x = box(c);
		lv_obj_set_size(x, ri(d), ri(d));
		align(x, LV_ALIGN_TOP_RIGHT, -ri(GG.ch * 0.05f), ri(GG.ch * 0.05f));
		lv_obj_set_style_radius(x, LV_RADIUS_CIRCLE, 0);
		fill(x, 0xFF38363Eu);
		border(x, W38, 1);
		static lv_point_precise_t v[2][2];
		float a = d * 0.3f;
		v[0][0] = (lv_point_precise_t){ri(a), ri(a)}, v[0][1] = (lv_point_precise_t){ri(d - a), ri(d - a)};
		v[1][0] = (lv_point_precise_t){ri(d - a), ri(a)}, v[1][1] = (lv_point_precise_t){ri(a), ri(d - a)};
		for (int k = 0; k < 2; k++) {
			lv_obj_t *l = lv_line_create(x);
			lv_obj_remove_style_all(l);
			lv_line_set_points(l, v[k], 2);
			lv_obj_set_style_line_width(l, ri(t), 0);
			lv_obj_set_style_line_color(l, rgb(WHITE), 0);
			lv_obj_set_style_line_rounded(l, true, 0);
			lv_obj_set_pos(l, 0, 0);
		}
		tappable(x, gw_remove_tap, i, GG.ch * 0.06f);
		pressed_look(x, 0x40FFFFFF);
	}
}

/* ---- the trip: distance and energy over time, from speed and the pack's power (Bluetooth), per period: today (from
 * midnight), since the last charge (the charge level rising), trip A and trip B (reset from the widget's menu) ---- */
enum { TRIP_TODAY, TRIP_CHARGE, TRIP_A, TRIP_B, TRIPS };
static const char *const trip_name[TRIPS] = {"TODAY", "SINCE CHARGE", "TRIP A", "TRIP B"};
static struct { double dist, kwh, secs, moving; } trip[TRIPS]; /* dist in km (shown in the unit of the moment); kwh drawn */
static uint32_t trip_at, trip_saved_at;
static int trip_day = -1;
static float trip_soc_low = NAN;
static bool trip_loaded, trip_dirty;
/* kept across restarts in the settings (ST.trip): "day;dist,kwh,secs,moving;..." four periods, then the lowest charge */
static void trip_load(void)
{
	trip_loaded = true;
	const char *p = ST.trip;
	if (!p[0] || sscanf(p, "%d", &trip_day) != 1) { trip_day = -1; return; }
	for (int k = 0; k < TRIPS && (p = strchr(p, ';')); k++) {
		p++;
		if (sscanf(p, "%lf,%lf,%lf,%lf", &trip[k].dist, &trip[k].kwh, &trip[k].secs, &trip[k].moving) != 4)
			memset(&trip[k], 0, sizeof trip[k]);
	}
	if (!p || !(p = strchr(p, ';')) || sscanf(p + 1, "%f", &trip_soc_low) != 1 || trip_soc_low < 0) trip_soc_low = NAN;
}
static void trip_store(void)
{
	size_t k = (size_t)snprintf(ST.trip, sizeof ST.trip, "%d", trip_day);
	for (int i = 0; i < TRIPS && k < sizeof ST.trip; i++)
		k += (size_t)snprintf(ST.trip + k, sizeof ST.trip - k, ";%.2f,%.3f,%.0f,%.0f", trip[i].dist, trip[i].kwh, trip[i].secs, trip[i].moving);
	if (k < sizeof ST.trip) snprintf(ST.trip + k, sizeof ST.trip - k, ";%.0f", isnan(trip_soc_low) ? -1.0f : trip_soc_low);
	save(DASH_SETTINGS_SAVE);
	trip_dirty = false, trip_saved_at = lv_tick_get() | 1;
}
static void trip_tick(const dash_state_t *s)
{
	if (!trip_loaded) trip_load();
	uint32_t now = lv_tick_get();
	double dt = trip_at ? (now - trip_at) / 1000.0 : 0;
	trip_at = now;
	time_t t = time(NULL);
	struct tm lt;
	localtime_r(&t, &lt);
	if (lt.tm_year >= 124 && lt.tm_yday != trip_day) { /* a new day (not while the clock still reads 1970: no RTC time yet) */
		if (trip_day >= 0) memset(&trip[TRIP_TODAY], 0, sizeof trip[0]);
		trip_day = lt.tm_yday, trip_dirty = true;
	}
	float soc = s->gs[BS_SOC], v = s->gs[BS_SPEED];
	if (!isnan(soc) && (isnan(v) || v < 1)) { /* charged: 2 points above the lowest seen since, parked (not regen downhill) */
		if (isnan(trip_soc_low) || soc < trip_soc_low) trip_soc_low = soc;
		if (soc >= trip_soc_low + 2) memset(&trip[TRIP_CHARGE], 0, sizeof trip[0]), trip_soc_low = soc, trip_dirty = true;
	}
	/* kept every 5 minutes while it counts (a card write each: not every frame), and at once after a reset */
	if (trip_dirty && (!trip_saved_at || lv_tick_elaps(trip_saved_at) > 300000)) trip_store();
	if (!s->live || dt <= 0 || dt > 5) return; /* (a gap: not counted) */
	float kw = s->gs[BS_POWER], kmh = s->kph ? v : v * 1.609344f;
	for (int k = 0; k < TRIPS; k++) {
		if (!isnan(v) && v > 0.5f) trip[k].dist += kmh * dt / 3600, trip[k].moving += dt;
		if (!isnan(kw)) trip[k].kwh += kw * dt / 3600;
		trip[k].secs += dt;
	}
	trip_dirty = true;
}

/* ---- each frame ---- */
/* The widget being set (gw_set), and the scale at which a run's text fills its room (the card's width less its
 * padding, or its column's): as big as asked, smaller in 8 % steps only when it would not fit. Worked out once for
 * each text (kept in fit_for), so a frame that changes nothing measures nothing. */
static int g_cur;
static float grun_scale(lv_obj_t *r, const char *name, const char *num, const char *unit, float big, float small)
{
	int i = g_cur, k = 0;
	while (k < GV_TXT && gv[i].t[k] != r) k++;
	if (k == GV_TXT || gv[i].room[k] <= 0) return 1;
	if (!unit) unit = "";
	if (!name) name = "";
	if (gv[i].fit_big[k] == big && !strcmp(gv[i].fit_num[k], num) && !strcmp(gv[i].fit_unit[k], unit) && !strcmp(gv[i].fit_name[k], name))
		return gv[i].fit[k];
	float f = 1;
	for (; f > 0.4f; f -= 0.08f) {
		lv_point_t a, b = {0, 0}, c = {0, 0};
		lv_text_get_size(&a, num, gfig(big * f), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (unit[0]) lv_text_get_size(&b, unit, gunit(small * f), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (name[0]) lv_text_get_size(&c, name, gf(REGULAR, big * 0.48f * f), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (a.x + b.x + c.x + GG.ch * 0.1f * f <= gv[i].room[k]) break;
	}
	snprintf(gv[i].fit_num[k], sizeof gv[i].fit_num[k], "%s", num);
	snprintf(gv[i].fit_unit[k], sizeof gv[i].fit_unit[k], "%s", unit);
	snprintf(gv[i].fit_name[k], sizeof gv[i].fit_name[k], "%s", name);
	gv[i].fit_big[k] = big;
	return gv[i].fit[k] = f;
}
static void grun_text(lv_obj_t *r, const char *num, const char *unit, uint32_t col, float big, float small)
{
	float f = grun_scale(r, NULL, num, unit, big, small);
	part_t pp[2] = {TXT(gfig(big * f), col, num), TXT(gunit(small * f), W70, unit)};
	pp[1].gap = GG.ch * 0.03f * f;
	run_set(r, pp, unit && unit[0] ? 2 : 1);
}
static void grun_fig(lv_obj_t *r, int stat, float v, float big, float small)
{
	char num[24];
	const char *unit;
	uint32_t col;
	gs_fmt(stat, v, num, sizeof num, &unit, &col);
	float f = grun_scale(r, NULL, num, isnan(v) ? "" : unit, big, small);
	part_t pp[2] = {TXT(gfig(big * f), col, num), TXT(gunit(small * f), W70, unit)};
	pp[1].gap = GG.ch * 0.03f * f;
	run_set(r, pp, unit[0] && !isnan(v) ? 2 : 1);
}
static void grun_fig_at(lv_obj_t *r, int stat, float v, float big, float small, float f)
{
	char num[24];
	const char *unit;
	uint32_t col;
	gs_fmt(stat, v, num, sizeof num, &unit, &col);
	part_t pp[2] = {TXT(gfig(big * f), col, num), TXT(gunit(small * f), W70, unit)};
	pp[1].gap = GG.ch * 0.03f * f;
	run_set(r, pp, unit[0] && !isnan(v) ? 2 : 1);
}
static float gfig_scale(lv_obj_t *r, int stat, float v, float big, float small)
{
	char num[24];
	const char *unit;
	uint32_t col;
	gs_fmt(stat, v, num, sizeof num, &unit, &col);
	return grun_scale(r, NULL, num, isnan(v) ? "" : unit, big, small);
}
/* a figure beside a gauge: its word (a caption on the left) and the figure (on the right) */
static void gside(int i, int k, const char *word, int stat, float v, float big)
{
	if (!gv[i].t[k]) return;
	set_text(gv[i].t[k + 4], "%s", word);
	grun_fig(gv[i].t[k], stat, v, big, big * 0.35f);
}
/* [x] in [lo, hi] to a step of about half a pixel along [len] px (the arc's or bar's length): a tenth of a kW no longer
 * redraws a gauge that would move a fiftieth of a pixel; its ends kept exact */
static int32_t gstep(int32_t x, int32_t lo, int32_t hi, float len)
{
	if (x <= lo || x >= hi || len < 1) return x < lo ? lo : x > hi ? hi : x;
	int32_t st = (int32_t)((hi - lo) * 0.5f / len);
	return st > 1 ? lo + (x - lo + st / 2) / st * st : x;
}
static void garc_set(lv_obj_t *a, float v, uint32_t c, bool mag) /* [mag]: its size (a flow, speed in reverse) */
{
	if (!a) return;
	int32_t lo = lv_arc_get_min_value(a), x = isnan(v) ? lo : (int32_t)lroundf((mag ? fabsf(v) : v) * 10);
	int32_t sweep = (int32_t)lv_arc_get_bg_angle_end(a) - (int32_t)lv_arc_get_bg_angle_start(a);
	if (sweep <= 0) sweep += 360;
	x = gstep(x, lo, lv_arc_get_max_value(a), lv_obj_get_width(a) / 2.0f * sweep * (float)M_PI / 180);
	if (lv_arc_get_value(a) != x) lv_arc_set_value(a, x);
	if (!lv_color_eq(lv_obj_get_style_arc_color(a, LV_PART_INDICATOR), rgb(c))) lv_obj_set_style_arc_color(a, rgb(c), LV_PART_INDICATOR);
}
static void gbar_set(lv_obj_t *b, float v, float scale, uint32_t c, bool mag)
{
	if (!b) return;
	if (!lv_color_eq(lv_obj_get_style_bg_color(b, LV_PART_INDICATOR), rgb(c))) lv_obj_set_style_bg_color(b, rgb(c), LV_PART_INDICATOR);
	int32_t lo = lv_bar_get_min_value(b), x = isnan(v) ? lo : (int32_t)lroundf((mag ? fabsf(v) : v) * scale * 10);
	int32_t w = lv_obj_get_width(b), h = lv_obj_get_height(b);
	x = gstep(x, lo, lv_bar_get_max_value(b), (float)(w > h ? w : h));
	if (lv_bar_get_value(b) != x) lv_bar_set_value(b, x, LV_ANIM_OFF);
}
/* What needs attention, over Bluetooth: a door, the trunk or frunk open, a tyre low, a blind spot. */
static int warnings(const dash_state_t *s, const char **w, int max, int *critical)
{
	static const struct { int st; const char *word; } open_[] = {
		{BS_DOOR_FL, "Driver's door open"}, {BS_DOOR_FR, "Passenger's door open"}, {BS_DOOR_RL, "Rear left door open"},
		{BS_DOOR_RR, "Rear right door open"}, {BS_TRUNK, "Trunk open"}, {BS_FRUNK, "Frunk open"},
		{BS_BLIND_L, "Car in the left blind spot"}, {BS_BLIND_R, "Car in the right blind spot"}};
	static const char *const tyre_word[4] = {"Front left tyre low", "Front right tyre low", "Rear left tyre low", "Rear right tyre low"};
	int n = 0;
	*critical = 0;
	for (int k = 0; k < 4 && n < max; k++) /* a low tyre first: critical (red); the rest advice (amber) */
		if (!isnan(s->gs[BS_TYRE_FL + k]) && s->gs[BS_TYRE_FL + k] < TYRE_LOW) w[n++] = tyre_word[k], (*critical)++;
	for (size_t k = 0; k < sizeof open_ / sizeof *open_ && n < max; k++)
		if (s->gs[open_[k].st] == 1) w[n++] = open_[k].word;
	return n;
}
/* The arrival as the clock shows it: the source's "1:54 AM" or "01:54" in the dash's own 12 or 24 hours. */
static void arrive_fmt(const char *in, char *out, size_t n)
{
	int h, m;
	out[0] = 0;
	if (!in[0]) return;
	if (sscanf(in, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) { snprintf(out, n, "%s", in); return; }
	bool pm = strpbrk(in, "Pp") != NULL, am = strpbrk(in, "Aa") != NULL;
	if (pm && h < 12) h += 12;
	if (am && h == 12) h = 0;
	if (ST.hour12) snprintf(out, n, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
	else snprintf(out, n, "%02d:%02d", h, m);
}
/* Time to go as a figure ("38 min", "1:05 h"), [after] it in 70 % white (the arrival), a traffic delay in amber. */
static int nav_minutes(const dash_state_t *s) /* the route's time to go, Bluetooth's (-1 none, or a sentinel) */
{
	float m = s->gs[BS_NAV_MIN];
	return !isnan(m) && m > 0 && m < 10000 ? (int)lroundf(m) : -1;
}
static void nav_time(lv_obj_t *r, const dash_state_t *s, float big, const char *after)
{
	char num[16] = "—", dl[16] = "", extra[48];
	const char *unit = "";
	int m = nav_minutes(s);
	if (m >= 60) snprintf(num, sizeof num, "%d:%02d", m / 60, m % 60), unit = "h";
	else if (m >= 0) snprintf(num, sizeof num, "%d", m), unit = "min";
	else big *= 0.6f; /* (none: a quiet dash) */
	float d = s->gs[BS_NAV_DELAY];
	if (m >= 0 && !isnan(d) && d >= 1) snprintf(dl, sizeof dl, "  +%.0f", d);
	snprintf(extra, sizeof extra, "%s%s", after, dl);
	float small = big * 0.35f, f = grun_scale(r, extra, num, unit, big, small);
	part_t pp[4];
	int n = 0;
	pp[n++] = TXT(gfig(big * f), m >= 0 ? WHITE : W38, num);
	if (unit[0]) pp[n] = TXT(gunit(small * f), W70, unit), pp[n++].gap = GG.ch * 0.03f * f;
	if (after[0]) pp[n++] = TXT(gf(REGULAR, big * 0.48f * f), W70, after);
	if (dl[0]) pp[n++] = TXT(gf(MEDIUM, big * 0.48f * f), WARN, dl);
	run_set(r, pp, n);
}
static void gw_set(int i, const dash_state_t *s)
{
	const gwid_t *g = &gw[i];
	g_cur = i;
	gsz_t z = {gv[i].w, gv[i].h};
	switch (g->type) {
	case GW_STAT: {
		int st = g->arg[0];
		float v = s->gs[st];
		if (!isnan(v)) gv[i].lo = fminf(gv[i].lo, v), gv[i].hi = fmaxf(gv[i].hi, v);
		set_text(gv[i].t[0], "%s", z.w == 1 ? bt_stats[st].label : z.w >= 4 && z.h == 2 ? bt_stats[st].name : gupper(bt_stats[st].name));
		if (z.w >= 4 && gv[i].t[3]) {
			float big = 0.5f, lh = 0.38f;
			grun_fig(gv[i].t[3], st, v, big, big * 0.34f);
			grun_fig(gv[i].t[1], st, isfinite(gv[i].lo) ? gv[i].lo : NAN, lh, lh * 0.37f);
			grun_fig(gv[i].t[2], st, isfinite(gv[i].hi) ? gv[i].hi : NAN, lh, lh * 0.37f);
		} else {
			grun_fig(gv[i].t[1], st, v, z.w == 1 ? 0.48f : z.h == 4 ? 1.0f : z.h == 2 ? 0.5f : 0.52f, z.w == 1 ? 0.16f : z.h == 4 ? 0.3f : 0.17f);
		}
		uint32_t col = flow(st) && v < 0 ? REGEN : binary(st) ? (bt_stats[st].unit == BU_OPEN ? WARN : REGEN) : ACCENT;
		garc_set(gv[i].arc, v, col, flow(st)); /* (raw: its range is in °C / bar; a temperature below 0 as it is) */
		gbar_set(gv[i].bar, isnan(v) ? NAN : v, 1, col, flow(st));
		break;
	}
	case GW_ACT: { /* its state under its icon: the dash grey (off) or blue (on); a word in blue for one of more states;
	               * a choice's word blue at the car's; its press out: the accent edge. No fill: nothing bright at night */
		const cmdr_car_act *a = &cmdr_car_acts[g->arg[0]];
		int r = gv[i].rule;
		gv[i].pend = s->press_pending >= ACT_COUNT + a->first && s->press_pending < ACT_COUNT + a->first + a->n;
		if (gv[i].pend && !gv[i].t[7]) { /* its press out: a small spinner where its state shows, until the answer (made and
		                                  * gone with it: no animation running for a button at rest) */
			lv_obj_t *sp = gv[i].t[7] = lv_spinner_create(gv[i].card);
			float d = GG.ch * 0.16f, p = gpad(), dash = fmaxf(GG.ch * 0.035f, 3);
			lv_obj_set_size(sp, ri(d), ri(d));
			lv_spinner_set_anim_params(sp, 900, 240);
			lv_obj_set_style_arc_width(sp, ri(fmaxf(d * 0.14f, 2)), LV_PART_MAIN);
			lv_obj_set_style_arc_width(sp, ri(fmaxf(d * 0.14f, 2)), LV_PART_INDICATOR);
			lv_obj_set_style_arc_opa(sp, LV_OPA_TRANSP, LV_PART_MAIN);
			lv_obj_set_style_arc_color(sp, rgb(ACCENT), LV_PART_INDICATOR);
			lv_obj_set_clickable(sp, false);
			/* (as the dash: centred under the icon; its middle on the dash's) */
			float y = (gv[i].t[2] ? p * 1.6f + GG.ch * 0.45f : p * 1.1f) - (d - dash) / 2;
			align(sp, LV_ALIGN_BOTTOM_MID, 0, -ri(y));
		} else if (!gv[i].pend && gv[i].t[7]) {
			lv_obj_delete(gv[i].t[7]), gv[i].t[7] = NULL;
		}
		if (gv[i].t[6]) show(gv[i].t[6], !gv[i].pend); /* (the spinner in its place meanwhile) */
		int on = -1; /* the choice the car is at (-1 none) */
		for (int j = 0; j < a->n && on < 0; j++)
			if (act_lit(r, g->arg[0], j, s)) on = j;
		if (gv[i].t[6] && act_multi(r)) {
			const char *w = on >= 0 ? cmdr_car_words[a->first + on] : NULL, *colon = w ? strstr(w, ": ") : NULL;
			bool massage = act_rules[r].how != AR_OPT;
			if (gv[i].t[2] && on < 4) w = NULL; /* (a 2x2: its choices show it; the word only for one past the four shown) */
			set_text(gv[i].t[6], "%s", w ? (colon ? colon + 2 : w) : massage && s->live && !gv[i].t[2] ? "Off" : "");
			text_color(gv[i].t[6], w ? ACCENT : W54);
		} else if (gv[i].t[6]) {
			fill(gv[i].t[6], act_lit(r, g->arg[0], -1, s) ? ACCENT : W38);
		}
		for (int j = 0; j < 4 && gv[i].t[2 + j]; j++)
			text_color(lv_obj_get_child(gv[i].t[2 + j], 0), j == on ? ACCENT : WHITE);
		break;
	}
	case GW_COMBO:
	{
		float big = z.h == 1 ? 0.4f : 0.42f, f = 1;   /* the three at one size: the smallest any of them needs */
		for (int k = 0; k < 3; k++) f = fminf(f, gfig_scale(gv[i].t[3 + k], g->arg[k], s->gs[g->arg[k]], big, big * 0.35f));
		for (int k = 0; k < 3; k++) {
			int st = g->arg[k];
			set_text(gv[i].t[k], "%s", st == BS_LV_V ? "LV BATT" : bt_stats[st].label); /* ("12 V" by a figure in V) */
			grun_fig_at(gv[i].t[3 + k], st, s->gs[st], big, big * 0.35f, f);
		}
	}
		break;
	case GW_NAV: {
		/* (Bluetooth's alone: the destination (its field 6), time to go, distance and charge at arrival the Commander pushes) */
		const char *dest = s->dest;
		int mins = nav_minutes(s);
		float pct = mins >= 0 ? s->gs[BS_NAV_PCT] : NAN;
		bool route = dest[0] || mins >= 0;
		set_text(gv[i].t[0], "%s", dest[0] ? dest : route ? "Route" : "No route");
		text_color(gv[i].t[0], !route ? W38 : z.w >= 4 ? WHITE : W70);
		char at[16] = "", d[24] = "", pc[24] = "";
		if (mins >= 0) { /* the arrival: now and the time to go, in the dash's 12 or 24 hours */
			time_t t = time(NULL) + (time_t)mins * 60;
			struct tm lt;
			localtime_r(&t, &lt);
			char hm[8];
			snprintf(hm, sizeof hm, "%d:%02d", lt.tm_hour, lt.tm_min);
			arrive_fmt(hm, at, sizeof at);
		}
		if (mins >= 0 && !isnan(s->gs[BS_NAV_DIST])) snprintf(d, sizeof d, "%.0f %s", s->gs[BS_NAV_DIST], s->kph ? "km" : "mi");
		if (!isnan(pct)) snprintf(pc, sizeof pc, "%.0f %%%s", pct, z.h == 2 ? " at arrival" : "");
		if (z.h == 2) { /* time to go and the arrival; the distance and the charge left (amber under 10 %) */
			char after[24] = "";
			if (at[0]) snprintf(after, sizeof after, "  ·  %s", at);
			nav_time(gv[i].t[1], s, 0.46f, after);
			set_text(gv[i].t[2], "%s%s%s", d, d[0] && pc[0] ? "  ·  " : "", pc);
			text_color(gv[i].t[2], !isnan(pct) && pct < 10 ? WARN : W70);
		} else {
			nav_time(gv[i].t[1], s, z.w >= 4 ? 0.32f : 0.3f, "");
			if (gv[i].t[2]) {
				const char *w[3] = {at, d, pc};
				char line[80] = "";
				for (int k = 0; k < 3; k++)
					if (w[k][0]) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? "  ·  " : "", w[k]);
				set_text(gv[i].t[2], "%s", line);
			}
		}
		break;
	}
	case GW_MEDIA: {
		const char *title = s->gtxt[DS_TITLE][0] ? s->gtxt[DS_TITLE] : s->gtxt[DS_STATION];
		set_text(gv[i].t[0], "%s", title[0] ? title : "Nothing playing");
		text_color(gv[i].t[0], title[0] ? WHITE : W38);
		const char *src = s->gtxt[DS_SOURCE][0] ? s->gtxt[DS_SOURCE] : s->gtxt[DS_A2DP];
		char vol[24] = "";
		if (!isnan(s->gs[BS_VOLUME])) snprintf(vol, sizeof vol, "Volume %.0f", s->gs[BS_VOLUME]);
		if (z.h == 2) { /* one line: the artist, the source, the volume */
			const char *w[3] = {s->gtxt[DS_ARTIST], src, vol};
			char line[200] = "";
			for (int k = 0; k < 3; k++)
				if (w[k][0]) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? "  ·  " : "", w[k]);
			set_text(gv[i].t[1], "%s", line);
		} else {
			set_text(gv[i].t[1], "%s", s->gtxt[DS_ARTIST]);
		}
		if (gv[i].t[2]) set_text(gv[i].t[2], "%s%s%s", src, src[0] && vol[0] ? "  ·  " : "", vol);
		float len = s->gs[BS_TRACK_LEN], pos = s->gs[BS_TRACK_AT];
		gbar_set(gv[i].bar, len > 0 && !isnan(pos) ? 100 * pos / len : 0, 1, ACCENT, false);
		break;
	}
	case GW_SPEED: {
		float v = s->gs[BS_SPEED]; /* (Bluetooth's alone, as every figure of the grid) */
		char n[12] = "—";
		if (!isnan(v)) snprintf(n, sizeof n, "%d", (int)lroundf(v));
		float lim = s->gs[BS_SPEED_LIMIT];
		bool over = !isnan(v) && !isnan(lim) && lim > 0 && v > lim + 3; /* over the limit: amber */
		grun_text(gv[i].t[1], n, "", isnan(v) ? W38 : over ? WARN : WHITE, (z.h == 4 ? 1.15f : z.w == 1 ? 0.44f : z.h == 2 ? 0.62f : 0.5f) * (isnan(v) ? 0.6f : 1), 0.15f);
		set_text(gv[i].t[0], "%s", s->kph ? "km/h" : "mph");
		garc_set(gv[i].arc, v, over ? WARN : ACCENT, true);
		gbar_set(gv[i].bar, v, 1, over ? WARN : ACCENT, true);
		if (gv[i].t[2]) {
			gside(i, 2, "LIMIT", BS_SPEED_LIMIT, s->gs[BS_SPEED_LIMIT], 0.3f);
			gside(i, 3, "GEAR", BS_GEAR, s->gs[BS_GEAR], 0.3f);
			gside(i, 4, "PEDAL", BS_PEDAL, s->gs[BS_PEDAL], 0.3f);
			gside(i, 5, "ASSIST", BS_AUTOPILOT, s->gs[BS_AUTOPILOT], 0.3f);
		}
		break;
	}
	case GW_POWER: {
		float v = s->gs[BS_POWER];
		grun_fig(gv[i].t[1], BS_POWER, v, z.h == 4 ? 1.0f : z.w == 1 ? 0.4f : z.h == 2 ? 0.52f : 0.46f, z.h == 4 ? 0.26f : 0.16f);
		set_text(gv[i].t[0], "POWER");
		garc_set(gv[i].arc, v, !isnan(v) && v < 0 ? REGEN : ACCENT, true);
		gbar_set(gv[i].bar, v, 1, !isnan(v) && v < 0 ? REGEN : ACCENT, true);
		if (gv[i].t[2]) {
			gside(i, 2, "FRONT", BS_FRONT_KW, s->gs[BS_FRONT_KW], 0.3f);
			gside(i, 3, "REAR", BS_REAR_KW, s->gs[BS_REAR_KW], 0.3f);
			gside(i, 4, "MAX OUT", BS_MAX_DISCHARGE, s->gs[BS_MAX_DISCHARGE], 0.3f);
			gside(i, 5, "MAX REGEN", BS_MAX_REGEN, s->gs[BS_MAX_REGEN], 0.3f);
		}
		break;
	}
	case GW_BATTERY: {
		grun_fig(gv[i].t[1], BS_SOC, s->gs[BS_SOC], z.h == 4 ? 1.0f : z.w == 1 && z.h == 2 ? 0.4f : z.h == 2 ? 0.52f : 0.46f, z.h == 4 ? 0.28f : 0.17f);
		char num[24];
		const char *unit;
		uint32_t col;
		gs_fmt(BS_RANGE, s->gs[BS_RANGE], num, sizeof num, &unit, &col);
		set_text(gv[i].t[0], "%s %s", num, unit);
		float soc = s->gs[BS_SOC]; /* low: amber at 20 %, red at 10 % */
		uint32_t sc = !isnan(soc) && soc <= 10 ? ALERT : !isnan(soc) && soc <= 20 ? WARN : REGEN;
		garc_set(gv[i].arc, soc, sc, false);
		gbar_set(gv[i].bar, soc, 1, sc, false);
		if (gv[i].t[2]) {
			gside(i, 2, "LEFT", BS_PACK_LEFT, s->gs[BS_PACK_LEFT], 0.3f);
			gside(i, 3, "CELLS", BS_CELL_TMIN, s->gs[BS_CELL_TMIN], 0.3f);
			gside(i, 4, "IMBALANCE", BS_IMBALANCE, s->gs[BS_IMBALANCE], 0.3f);
			gside(i, 5, "HEATING", BS_HEATING, s->gs[BS_HEATING], 0.3f);
		}
		break;
	}
	case GW_TYRES:
		if (z.w == 1) {
			float low = NAN;
			int at = BS_TYRE_FL;
			for (int k = 0; k < 4; k++)
				if (!isnan(s->gs[BS_TYRE_FL + k]) && (isnan(low) || s->gs[BS_TYRE_FL + k] < low)) low = s->gs[BS_TYRE_FL + k], at = BS_TYRE_FL + k;
			grun_fig(gv[i].t[1], at, low, 0.46f, 0.16f);
			static const char *const pos[4] = {"TYRES · FL", "TYRES · FR", "TYRES · RL", "TYRES · RR"}; /* (which one) */
			set_text(gv[i].t[0], "%s", isnan(low) ? "TYRES" : pos[at - BS_TYRE_FL]);
		} else {
			for (int k = 0; k < 4; k++) grun_fig(gv[i].t[k], BS_TYRE_FL + k, s->gs[BS_TYRE_FL + k], 0.4f, 0.14f);
		}
		break;
	case GW_WARN: {
		const char *w[8];
		int crit, n = warnings(s, w, 8, &crit), shown = z.h == 2 ? (n < 6 ? n : 6) : (n ? 1 : 0);
		char a[256] = "", b[256] = "";
		for (int k = 0; k < shown; k++) {
			char *o = k < crit ? a : b;
			snprintf(o + strlen(o), 256 - strlen(o), "%s%s", o[0] ? "\n" : "", w[k]);
		}
		if (n > 1) set_text(gv[i].t[0], "WARNINGS · %d", n); /* (how many: the 2x1 shows one, the 4x2 six) */
		else set_text(gv[i].t[0], "WARNINGS");
		bool moved = set_text(gv[i].t[1], "%s", a);
		text_color(gv[i].t[1], ALERT);
		moved |= set_text(gv[i].t[2], "%s", b);
		if (z.h == 2) { /* the amber ones under the red ones (worked out when the words change) */
			if (moved) {
				lv_obj_update_layout(gv[i].t[1]);
				int32_t y = a[0] ? lv_obj_get_y(gv[i].t[1]) + lv_obj_get_height(gv[i].t[1]) : ri(gpad() + GG.ch * 0.18f);
				if (lv_obj_get_y(gv[i].t[2]) != y) lv_obj_set_pos(gv[i].t[2], ri(gpad()), y);
			}
		} else if (lv_obj_get_y(gv[i].t[2]) != ri(gpad() + GG.ch * 0.18f)) {
			lv_obj_set_pos(gv[i].t[2], ri(gpad()), ri(gpad() + GG.ch * 0.18f));
		}
		show(gv[i].t[3], !n);
		break;
	}
	case GW_CLOCK: {
		time_t t = time(NULL);
		struct tm lt;
		localtime_r(&t, &lt);
		char b[16];
		strftime(b, sizeof b, ST.hour12 ? "%l:%M" : "%H:%M", &lt);
		grun_text(gv[i].t[0], b[0] == ' ' ? b + 1 : b, ST.hour12 ? (lt.tm_hour < 12 ? "AM" : "PM") : "", WHITE, z.w == 1 ? 0.36f : 0.5f, 0.14f);
		if (gv[i].t[1]) {
			char wd[8], mo[8];
			strftime(wd, sizeof wd, "%a", &lt), strftime(mo, sizeof mo, "%b", &lt);
			set_text(gv[i].t[1], "%s %d %s", wd, lt.tm_mday, mo);
		}
		break;
	}
	case GW_PROJ: {
		bool cert, aa, x;
		aa_look(&cert, &aa, &x);
		if (gv[i].h >= 3) {
			if (!gv[i].t[0]) return; /* the phone's picture: nothing drawn over it */
			bool up = access(dash_ui_aa_up, F_OK) == 0 && !x, session = access(PJ_AA_SESSION, F_OK) == 0;
			const char *w, *h = "";
			if (!cert && !x_btn) w = "No certificate", h = "Tap to set it up in Settings";
			else if (x) w = "Projection on";
			else if (aa_stopping) w = "Stopping";
			else if (session) w = "Connected", h = "Tap to show Android Auto";
			else if (aa_pending) w = "Starting";
			else if (up) w = "Ready for your phone", h = "Open Android Auto on a paired phone";
			else w = "Android Auto off", h = cert ? "Tap to start" : "";
			icon_color(gv[i].t[0], !cert ? W38 : aa ? AA_BLUE : WHITE);
			set_text(gv[i].t[2], "%s", w);
			set_text(gv[i].t[3], "%s", h);
			align(gv[i].t[2], LV_ALIGN_CENTER, 0, ri(GG.ch * 0.22f));
			align(gv[i].t[3], LV_ALIGN_CENTER, 0, ri(GG.ch * 0.52f));
			show(gv[i].t[4], up && !aa_stopping);
			break;
		}
		icon_color(gv[i].t[0], !cert ? W38 : aa ? AA_BLUE : WHITE); /* (no certificate: dim, and its tap does nothing) */
		if (gv[i].t[1]) icon_color(gv[i].t[1], x ? AA_BLUE : WHITE);
		if (gv[i].t[2]) set_text(gv[i].t[2], "%s", !cert && !x_btn ? "SET UP ›" : x_btn ? "PROJECTION" : "ANDROID AUTO");
		break;
	}
	case GW_LINKS: {
		uint32_t bc;
		const char *b = bt_word(s->bt, &bc, NULL); /* the dash's own words and colours */
		if (gv[i].t[0] && !lv_obj_check_type(gv[i].t[0], &lv_obj_class)) { /* the 1x1's icons */
			icon_color(gv[i].t[0], s->wifi_live ? REGEN : W38);
			icon_color(gv[i].t[1], bc == W54 ? W38 : bc);
			break;
		}
		char bt[32], lo[16];
		size_t k = 0;
		for (; b[k] && k + 1 < sizeof lo; k++) lo[k] = (char)tolower((unsigned char)b[k]);
		lo[k] = 0;
		snprintf(bt, sizeof bt, "Bluetooth: %s", lo);
		grun_text(gv[i].t[0], s->wifi_live ? "Wi-Fi: live" : "Wi-Fi: not connected", "", s->wifi_live ? REGEN : W54, 0.17f, 0.1f);
		grun_text(gv[i].t[1], bt, "", bc, 0.17f, 0.1f);
		break;
	}
	case GW_TRIP: {
		int k = g->arg[0] >= 0 && g->arg[0] < TRIPS ? g->arg[0] : 0;
		set_text(gv[i].t[0], k == TRIP_A || k == TRIP_B ? "%s" : "TRIP · %s", trip_name[k]);
		char d[16], e[16], wh[16] = "", av[16] = "", tm[16];
		double dist = s->kph ? trip[k].dist : trip[k].dist / 1.609344; /* (kept in km) */
		snprintf(d, sizeof d, "%.1f", dist);
		snprintf(e, sizeof e, "%.1f", trip[k].kwh);
		if (dist > 0.5) snprintf(wh, sizeof wh, "%.0f", trip[k].kwh * 1000 / dist);
		if (trip[k].moving > 30) snprintf(av, sizeof av, "%.0f", dist / (trip[k].moving / 3600));
		snprintf(tm, sizeof tm, "%d:%02d", (int)(trip[k].moving / 3600), (int)trip[k].moving / 60 % 60);
		const char *du = s->kph ? "km" : "mi", *whu = s->kph ? "Wh/km" : "Wh/mi";
		float big = z.h == 1 ? 0.36f : z.w >= 4 ? 0.46f : 0.34f, small = z.w >= 4 ? 0.3f : big;
		/* (none yet: a quiet dash, smaller) */
#define TRIP_FIG(t, v, u, b) grun_text(t, (v)[0] ? (v) : "—", u, (v)[0] ? WHITE : W38, (v)[0] ? (b) : (b) * 0.6f, 0.13f)
		if (z.h == 1 && wh[0]) TRIP_FIG(gv[i].t[2], wh, whu, big); /* (the 2x1: Wh/km, the figure for driving, once there is one) */
		else if (gv[i].t[2]) TRIP_FIG(gv[i].t[2], e, "kWh", big);
		if (gv[i].t[1]) TRIP_FIG(gv[i].t[1], d, du, big);
		if (gv[i].t[3]) TRIP_FIG(gv[i].t[3], wh, whu, big);
		if (gv[i].t[4]) TRIP_FIG(gv[i].t[4], av, s->kph ? "km/h avg" : "mph avg", small);
		if (gv[i].t[5]) TRIP_FIG(gv[i].t[5], tm, "driven", small);
#undef TRIP_FIG
		break;
	}
	}
	gedge(i);
}
/* a card's edge: the edit mode's outline (the accent on the card being dragged and the one it would drop on); a button's
 * hairline; none */
static void gedge(int i)
{
	if (!gv[i].card) return;
	if (grid_edit && (i == drop_i || i == resize_i || (drag_on && i == drag_i))) border(gv[i].card, ACCENT, px(2));
	else if (grid_edit) border(gv[i].card, W38, px(1.5f));
	else if (gw[i].type == GW_ACT && gv[i].pend) border(gv[i].card, ACCENT, px(2)); /* (its press out) */
	else if (gw[i].type == GW_ACT) border(gv[i].card, W12, 1);
	else border(gv[i].card, 0x00000000u, 0);
}

/* ---- pages, building, showing ---- */
static int sit_pg; /* the page automation's page, waiting to be shown (1..8; 0 none) */
static uint32_t sit_pg_at;
static void gw_set(int i, const dash_state_t *s);
/* A page's cards: built as it is first shown, or in a quiet frame after the layout's build (grid_set). All the pages at
 * once were every widget of the layout deleted and made again in one frame (the default's ~115, twice the objects in
 * the edit mode): a freeze at each drop, resize and menu pick there, and as the mode starts and ends. */
static bool page_built[GRID_PAGES];
static bool grid_rebuilt; /* the layout built again in this frame (grid_rebuild): no other page's build beside it */
static void grid_build_page(int p)
{
	if (p < 0 || p >= GRID_PAGES || !grid_page[p] || page_built[p]) return;
	page_built[p] = true;
	/* its hundreds of style sets each looked for the part of the screen to redraw: the page whole, once, after them
	 * (none for a page not shown). What was waiting to be laid out elsewhere goes first, its own redraws still asked for
	 * (a scaled image lays the whole screen out as it is made) */
	lv_obj_update_layout(grid_page[p]);
	lv_display_t *d = lv_obj_get_display(grid_page[p]);
	lv_display_enable_invalidation(d, false); /* (a count in LVGL: off and on in a pair, whatever it was) */
	for (int i = 0; i < gw_n; i++)
		if (gv[i].page == p && !gv[i].card) gw_build(i);
	lv_obj_update_layout(grid_page[p]); /* its cards in their places at once (a page built in a swipe's event: looked at before any frame) */
	lv_display_enable_invalidation(d, true);
	if (!lv_obj_is_hidden(grid_page[p])) lv_obj_invalidate(grid_page[p]);
}
static void grid_show_page(int p)
{
	int was = grid_at;
	grid_at = p < 0 ? 0 : p >= grid_pages ? grid_pages - 1 : p;
	grid_build_page(grid_at);
	if (grid_at != was && grid_built[0]) /* its widgets as they are now (the frames update only the page shown) */
		for (int i = 0; i < gw_n; i++) if (gv[i].card && gv[i].page == grid_at) gw_set(i, &S);
	/* the page dots: 8 px, the page shown a 20 px pill, 12 px apart, in the foot's margin (none while editing: the toolbar's) */
	float d = 8, pill = 20, gap = 12, x = (G.W - ((grid_pages - 1) * (d + gap) + pill)) / 2;
	for (int k = 0; k < GRID_PAGES; k++) {
		if (grid_page[k]) show(grid_page[k], k == grid_at);
		if (grid_dots[k]) {
			show(grid_dots[k], grid_pages > 1 && k < grid_pages && !gpj && !grid_edit); /* (the Dash's picture covers the foot) */
			fill(grid_dots[k], k == grid_at ? WHITE : W38);
			place(grid_dots[k], x, G.H - GG.y0 / 2 - d / 2, k == grid_at ? pill : d, d);
			x += (k == grid_at ? pill : d) + gap;
		}
	}
}
/* what the grid is built from: a change rebuilds it */
static char grid_laid[sizeof ST.grid + 1] = "\001"; /* the layout last built: the same, each figure's lowest and highest kept */
static void grid_key(char *k, size_t n) { snprintf(k, n, "%d|%d|%d|%d|%d|%s", GG.cols, S.kph, ST.grid_bg, gpj, grid_edit, ST.grid); }
static void grid_rebuild(void)
{
	if (drag_i >= 0 || resize_i >= 0) return; /* a finger on a card or its handle: built again once it lifts */
	if (grid_lifted) lv_obj_delete(grid_lifted), grid_lifted = NULL; /* (the dragged card: off the pages, its own) */
	grid_geom();
	char key[sizeof grid_built];
	grid_key(key, sizeof key);
	if (!strcmp(key, grid_built)) return;
	snprintf(grid_built, sizeof grid_built, "%s", key);
	bool same = !strcmp(grid_laid, ST.grid);
	snprintf(grid_laid, sizeof grid_laid, "%s", ST.grid);
	if (ST.grid[0]) grid_parse(ST.grid);
	if (!ST.grid[0] || !gw_n) grid_default();
	grid_pack();
	gpj_i = -1;
	for (int i = 0; gpj && i < gw_n && gpj_i < 0; i++) { /* the widget the session's picture is on: its page shown */
		int r[4];
		if (!gw_pic(i)) continue;
		pic_rect(i, r);
		if (!memcmp(r, gpj_r, sizeof r)) gpj_i = i, grid_at = gv[i].page;
	} /* ponytail: none (the layout changed between the offer and the session): the page as it is, the picture over it */
	for (int k = 0; k < GRID_PAGES; k++) {
		if (grid_page[k]) lv_obj_delete(grid_page[k]), grid_page[k] = NULL;
		if (k < grid_pages) {
			grid_page[k] = box(grid_root);
			place(grid_page[k], 0, 0, G.W, G.H);
			lv_obj_set_gesture_bubble(grid_page[k], true);
		}
	}
	for (int i = 0; i < GRID_MAX; i++) { /* no card yet: each page's are built as it shows (grid_build_page) */
		gv[i].card = gv[i].arc = gv[i].bar = NULL, memset(gv[i].t, 0, sizeof gv[i].t);
		if (!same || i >= gw_n) gv[i].lo = INFINITY, gv[i].hi = -INFINITY; /* (the same layout: each figure's kept) */
	}
	memset(page_built, 0, sizeof page_built);
	for (int k = 0; k < GRID_PAGES; k++)
		if (!grid_dots[k]) {
			grid_dots[k] = box(grid_root);
			lv_obj_set_style_radius(grid_dots[k], LV_RADIUS_CIRCLE, 0);
		}
	if (gp_scrim && !lv_obj_is_hidden(gp_scrim)) lv_obj_move_foreground(gp_scrim); /* (built under an open picker: the new pages under it) */
	grid_show_page(grid_at);
	for (int i = 0; i < gw_n; i++) /* its cards filled at once (held behind the settings, no frame's update follows) */
		if (gv[i].card && gv[i].page == grid_at) gw_set(i, &S);
	grid_rebuilt = true;
}
/* the layout changed (edited): kept, saved, and built again at the next frame (never from inside a card's own event:
 * a drop's, whose card the rebuild deletes) */
static char grid_undo[sizeof ST.grid]; /* the layout before the edit mode's last change (Undo), while it lasts */
static bool grid_can_undo;
static void grid_commit(void)
{
	/* the list by page, then place, row by row (written with "|" between pages) */
#define GW_KEY(g) ((g).page * 1024 + ((g).row < 0 ? 4 : (g).row) * 64 + ((g).col < 0 ? 63 : (g).col))
	for (int i = 1; i < gw_n; i++)
		for (int j = i; j > 0 && GW_KEY(gw[j - 1]) > GW_KEY(gw[j]); j--) {
			gwid_t t = gw[j];
			gw[j] = gw[j - 1], gw[j - 1] = t;
		}
	char now[sizeof ST.grid];
	grid_text(now, sizeof now);
	if (!now[0] && gw_n) { gw_fix = -1; grid_built[0] = 0; grid_full(); return; } /* (past the line: the layout as saved, built again) */
	if (strcmp(now, ST.grid)) memcpy(grid_undo, ST.grid, sizeof grid_undo), grid_can_undo = true; /* (no change: Undo kept) */
	memcpy(ST.grid, now, sizeof ST.grid);
	save(DASH_SETTINGS_SAVE);
	grid_built[0] = 0;
	gw_fix = -1;
}
static void grid_swipe(lv_event_t *e)
{
	(void)e;
	if (grid_edit && (drag_i >= 0 || resize_i >= 0)) return; /* the edit mode: a finger on a card or its handle turns no page */
	if (gpj) return;                      /* the phone's picture on this page: kept in view (a swipe over it is the phone's) */
	lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
	if (d == LV_DIR_LEFT || d == LV_DIR_RIGHT) grid_swiped_at = lv_tick_get() | 1, sit_pg = 0; /* (the driver's page: the
	                                                                                            * automation's waiting one dropped) */
	if (d == LV_DIR_LEFT && grid_at + 1 < grid_pages) grid_show_page(grid_at + 1);
	else if (d == LV_DIR_RIGHT && grid_at > 0) grid_show_page(grid_at - 1);
}

/* ---- touch ---- */
#define GP_RED "\002" /* a picker's word in red (its first byte, not shown) */
static int grid_sel = -1;   /* the widget the edit menu is for */
static int grid_pick_t = -1, grid_pick_g = -1, grid_pick_slot = -1; /* adding or changing: the type, the group, the
                                                                       * combo's slot (-1: a new widget) */
static int pick_list[200];
static const char *pick_words[200];
static const lv_image_dsc_t *pick_ic[200]; /* a row's icon beside its word (the buttons' list): grid_picker clears it */
static char pick_buf[200][64];
static void grid_toolbar(bool on);
static void pick_group(int t);
static void grid_menu(int i);
static void grid_picker(const char *title, int n, const char *const *words, void (*cb)(int));
static bool grid_room(void);
/* The edit mode pauses Android Auto / the second projection (its picture's place may change, the toolbar would be under
 * the picture): down as it starts, the same mode up again once it has ended and the stop has gone through */
static int edit_resume; /* 0 none, 1 Android Auto, 2 the second projection */
static void edit_pause(void)
{
	if (aa_stopping) return; /* (stopped already, by STOP or the button: not started again after the edit) */
	bool up = access(dash_ui_aa_up, F_OK) == 0;
	if (!up && !(aa_pending && aa_start_running())) return;
	edit_resume = (up ? extra_up() : aa_pending_x) ? 2 : 1;
	aa_pending = false, aa_stopping = true, aa_stop_at = lv_tick_get();
	save(DASH_AA_STOP);
}
static void edit_resume_tick(void) /* each frame, the grid shown or not */
{
	if (!edit_resume || grid_edit) return;
	bool cert, aa, x;
	aa_look(&cert, &aa, &x); /* (settles a stop that has gone through) */
	if (aa_stopping || access(dash_ui_aa_up, F_OK) == 0) return;
	save(edit_resume == 2 ? DASH_EXTRA_START : DASH_AA_START);
	aa_pending = true, aa_pending_x = edit_resume == 2, aa_pending_at = lv_tick_get();
	edit_resume = 0;
}
/* the picture widget's STOP: Android Auto down (as the split's Exit), until it is started again or the widget comes back */
static void gw_stop_tap(lv_event_t *e)
{
	(void)e;
	if (FRESH(dash_at, 700) || grid_edit || pic_hit()) return; /* (its own target: a finger sliding off is a lost press) */
	if ((aa_pending && aa_start_running()) || (aa_stopping && lv_tick_elaps(aa_stop_at) < AA_STOP_MS)) return;
	aa_pending = false, aa_stopping = true, aa_stop_at = lv_tick_get();
	save(DASH_AA_STOP);
}
static void gw_tap(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	if (FRESH(dash_at, 700) || i < 0 || i >= gw_n) return;
	if (pic_hit()) return; /* the picture over the cards (no widget took it): a tap on it is the phone's */
	if (grid_swiped_at && lv_tick_elaps(grid_swiped_at) < 400) return; /* the end of a swipe, not a tap */
	if (press_moved()) return; /* a flick that began on it (up, down, anywhere): no press */
	if (grid_edit) {
		grid_menu(i);
		return;
	}
	const gwid_t *g = &gw[i];
	switch (g->type) {
	case GW_ACT: run_car_act(gv[i].card, g->arg[0]); break;
	case GW_PROJ: {
		bool cert, aa, x;
		aa_look(&cert, &aa, &x);
		/* the picture's widget: a start, or the map back after AA's own Exit; never a stop (its STOP does that) */
		if (cert && (gv[i].h < 3 || access(PJ_AA_SESSION, F_OK) == 0 || (!aa && !x))) aa_tap(e);
		else if (!cert && !x_btn) dash_ui_show(DASH_VIEW_SETTINGS); /* (no certificate: where to set it up) */
		break;
	}
	case GW_LINKS: dash_ui_show(DASH_VIEW_SETTINGS); break;
	case GW_TRIP: /* the next period (kept, not rebuilt; a rebuild pending left so) */
		gw[i].arg[0] = (int16_t)((gw[i].arg[0] + 1) % TRIPS);
		grid_text(ST.grid, sizeof ST.grid), save(DASH_SETTINGS_SAVE);
		if (grid_built[0]) grid_key(grid_built, sizeof grid_built);
		snprintf(grid_laid, sizeof grid_laid, "%s", ST.grid);
		break;
	default: break;
	}
}
static void gw_opt_tap(lv_event_t *e)
{
	int a = (int)(intptr_t)lv_event_get_user_data(e), i = a >> 8, j = a & 255;
	if (grid_swiped_at && lv_tick_elaps(grid_swiped_at) < 400) return;
	if (pic_hit()) return; /* (as gw_tap) */
	if (FRESH(dash_at, 700) || i < 0 || i >= gw_n || grid_edit) {
		if (grid_edit && i >= 0 && i < gw_n) grid_menu(i);
		return;
	}
	if (gw[i].type == GW_ACT) {
		const cmdr_car_act *c = &cmdr_car_acts[gw[i].arg[0]];
		if (c->confirm) confirm_press(ACT_COUNT + c->first + j);
		else press(ACT_COUNT + c->first + j);
	} else if (gw[i].type == GW_MEDIA) {
		static const char *const ctl[3] = {"Previous Song", "Play/Pause/Mute", "Next song"};
		int k = act_find("Media", ctl[j]);
		if (k >= 0) press(ACT_COUNT + cmdr_car_acts[k].first);
	}
}
/* The edit mode's corner handle: dragged, the card takes the size of its own nearest the finger (shown as it goes);
 * lifted, it keeps it (refused when the grid has no room: as it was). */
static void gw_resize(lv_event_t *e)
{
	int ud = (int)(intptr_t)lv_event_get_user_data(e), i = ud >> 1, tl = ud & 1; /* (tl: the top-left handle) */
	lv_event_code_t code = lv_event_get_code(e);
	if (i < 0 || i >= gw_n || !gv[i].card) return;
	static int pick;
	static lv_area_t at; /* the card as the handle was taken: the corner held still is the other one */
	const gwid_t *g = &gw[i];
	if (code == LV_EVENT_PRESSED) {
		resize_i = i, pick = g->size, edit_touch_at = lv_tick_get();
		lv_indev_get_point(lv_indev_active(), &press_from);
		lv_obj_get_coords(gv[i].card, &at);
		return;
	}
	if (resize_i != i) return;
	if (code == LV_EVENT_PRESSING) {
		lv_point_t p;
		lv_indev_get_point(lv_indev_active(), &p);
		/* the cells from the corner held still to the finger */
		float dw = ((tl ? at.x2 - p.x : p.x - at.x1) + GG.gap) / (GG.cw + GG.gap);
		float dh = ((tl ? at.y2 - p.y : p.y - at.y1) + GG.gap) / (GG.ch + GG.gap);
		float best = 1e9f;
		for (int k = 0; k < gw_type[g->type].n; k++) { /* its size nearest the finger (the smaller on a tie) */
			gsz_t z = gw_type[g->type].sz[k];
			float d = fabsf(z.w - dw) + fabsf(z.h - dh) + (z.w * z.h) * 0.001f;
			if (z.w <= GG.cols && d < best) best = d, pick = k;
		}
		gsz_t z = gw_type[g->type].sz[pick];
		int32_t w = ri(z.w * GG.cw + (z.w - 1) * GG.gap), h = ri(z.h * GG.ch + (z.h - 1) * GG.gap);
		lv_obj_move_foreground(gv[i].card);
		lv_obj_set_size(gv[i].card, w, h);
		if (tl) lv_obj_set_pos(gv[i].card, at.x2 + 1 - w, at.y2 + 1 - h); /* (its bottom-right corner where it was) */
		border(gv[i].card, ACCENT, px(2));
		edit_touch_at = lv_tick_get();
		return;
	}
	resize_i = -1;
	grid_swiped_at = lv_tick_get() | 1; /* (the release is no tap) */
	if (code != LV_EVENT_RELEASED || !grid_edit || !grid_shown) { grid_built[0] = 0; return; } /* (as it was, built again) */
	if (pick == g->size) { /* no size change: a tap on the corner, the widget's menu (the handles cover much of a 1x1) */
		grid_built[0] = 0;
		lv_point_t q;
		lv_indev_get_point(lv_indev_active(), &q);
		if (abs(q.x - press_from.x) + abs(q.y - press_from.y) < GG.ch * 0.15f) grid_menu(i);
		return;
	}
	gwid_t was[GRID_MAX];
	memcpy(was, gw, sizeof was);
	gsz_t o = {gv[i].w, gv[i].h}, z = gw_type[g->type].sz[pick];
	gw[i].size = (uint8_t)pick;
	if (tl) { /* from the top-left: its bottom-right corner stays, its place moves */
		int c = gv[i].col + o.w - (z.w < GG.cols ? z.w : GG.cols), r = gv[i].row + o.h - z.h;
		gw[i].col = (int8_t)(c < 0 ? 0 : c), gw[i].row = (int8_t)(r < 0 ? 0 : r);
	}
	gw_fix = i; /* (it keeps its place; the others make room, or keep theirs when it shrinks) */
	if (!grid_room()) { memcpy(gw, was, sizeof was); gw_fix = -1; grid_pack(); grid_built[0] = 0; grid_full(); return; }
	grid_commit();
}
/* The edit mode's drag and drop: a card follows the finger once it has moved a little, over every page; held at the
 * screen's left or right edge the page turns under it. Let go, it takes the cells under its corner (those there make
 * room; one of its size swaps with it). A drag is no tap. */
static void gw_drag(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	if (i < 0 || i >= gw_n || !gv[i].card) return;
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);
	static lv_point_t grab;
	lv_point_t from = press_from;
	if (code == LV_EVENT_PRESSED) {
		lv_area_t a;
		lv_obj_get_coords(gv[i].card, &a);
		drag_i = i, drag_on = false, press_from = p, grab = (lv_point_t){p.x - a.x1, p.y - a.y1};
		if (grid_edit) edit_touch_at = lv_tick_get();
		return;
	}
	if (drag_i != i) return;
	if (code == LV_EVENT_PRESSING) {
		if (!grid_edit) return;
		if (!drag_on && abs(p.x - from.x) + abs(p.y - from.y) < GG.ch * 0.15f) return;
		static uint32_t edge_at;
		static int edge_dir;
		if (!drag_on) { /* lifted: lighter, a shadow, a little see-through; onto the root, over every page */
			drag_on = true, edge_dir = 0, drag_new_page = false;
			lv_obj_set_parent(gv[i].card, grid_root), grid_lifted = gv[i].card;
			lv_obj_move_foreground(gv[i].card), fill(gv[i].card, 0x33FFFFFF);
			lv_obj_set_style_shadow_width(gv[i].card, ri(GG.ch * 0.2f), 0);
			lv_obj_set_style_shadow_color(gv[i].card, rgb(BLACK), 0);
			lv_obj_set_style_shadow_opa(gv[i].card, LV_OPA_70, 0);
			lv_obj_set_style_opa(gv[i].card, LV_OPA_90, 0);
		}
		lv_obj_set_pos(gv[i].card, p.x - grab.x, p.y - grab.y);
		/* held at the screen's left or right edge (0.6 s): the page before or after; past the last, a new one */
		int dir = p.x < G.W * 0.06f ? -1 : p.x > G.W * 0.94f ? 1 : 0;
		if (dir != edge_dir) edge_dir = dir, edge_at = lv_tick_get(), drag_new_page = false;
		else if (dir && lv_tick_elaps(edge_at) > 600) {
			edge_at = lv_tick_get();
			if (dir < 0 && grid_at > 0) grid_show_page(grid_at - 1), drag_new_page = false;
			else if (dir > 0 && grid_at + 1 < grid_pages) grid_show_page(grid_at + 1);
			else if (dir > 0 && grid_pages < GRID_PAGES) drag_new_page = true; /* (dropped now: a page of its own) */
		}
		drop_i = -1; /* the widget at the cells it would land on (its corner's): outlined */
		gsz_t dz = gw_type[gw[i].type].sz[gw[i].size];
		int dw = dz.w < GG.cols ? dz.w : GG.cols, dh = dz.h;
		int dc = (int)lroundf((p.x - grab.x - GG.x0) / (GG.cw + GG.gap)), dr = (int)lroundf((p.y - grab.y - GG.y0) / (GG.ch + GG.gap));
		dc = dc < 0 ? 0 : dc + dw > GG.cols ? GG.cols - dw : dc, dr = dr < 0 ? 0 : dr + dh > 4 ? 4 - dh : dr;
		for (int j = 0; j < gw_n && !drag_new_page; j++)
			if (j != i && gv[j].page == grid_at && gv[j].card && gv[j].col < dc + dw && dc < gv[j].col + gv[j].w &&
			    gv[j].row < dr + dh && dr < gv[j].row + gv[j].h)
				drop_i = j;
		for (int j = 0; j < gw_n; j++) gedge(j);
		return;
	}
	bool moved = drag_on, dropped = drag_on && code == LV_EVENT_RELEASED;
	drag_i = -1, drag_on = false, drop_i = -1;
	if (!dropped) {
		if (moved) grid_built[0] = 0; /* a drag cut short: the card back in its place at the next frame */
		return;
	}
	grid_swiped_at = lv_tick_get() | 1; /* (the release is no tap) */
	/* where it goes: the cells under the card as it was let go (its corner to the nearest cell, kept inside the grid),
	 * on the page shown (turned to by holding at an edge), or a new one past the last; whatever is there makes room */
	gsz_t z = gw_type[gw[i].type].sz[gw[i].size];
	int w = z.w < GG.cols ? z.w : GG.cols, h = z.h;
	int c = (int)lroundf((p.x - grab.x - GG.x0) / (GG.cw + GG.gap)), r = (int)lroundf((p.y - grab.y - GG.y0) / (GG.ch + GG.gap));
	c = c < 0 ? 0 : c + w > GG.cols ? GG.cols - w : c, r = r < 0 ? 0 : r + h > 4 ? 4 - h : r;
	if (!grid_edit || !grid_shown) { grid_built[0] = 0; return; } /* (the edit mode or the grid gone mid-drag) */
	if (drag_new_page) c = r = 0;                                   /* a new page: its first cells, and shown */
	gwid_t was[GRID_MAX];
	memcpy(was, gw, sizeof was);
	int npg = drag_new_page ? grid_pages : grid_at;
	if (drag_new_page) grid_at = npg;
	for (int j = 0; j < gw_n; j++) /* onto a widget of its size, at its place: the two swap places */
		if (j != i && gv[j].page == npg && gv[j].col == c && gv[j].row == r && gv[j].w == w && gv[j].h == h) {
			gw[j].page = gw[i].page, gw[j].col = gw[i].col, gw[j].row = gw[i].row;
			break;
		}
	gw[i].page = (uint8_t)npg, gw[i].col = (int8_t)c, gw[i].row = (int8_t)r;
	gw_fix = i;
	if (!grid_room()) { memcpy(gw, was, sizeof was); gw_fix = -1; grid_pack(); grid_built[0] = 0; grid_full(); return; }
	grid_commit();
}
/* the projection widget's second button (its own tap target: AA's is the card's) */
static void gw_x_tap(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	if (grid_edit) { if (i >= 0 && i < gw_n) grid_menu(i); return; }
	x_tap(e);
}
/* the edit mode: a long press that stays put, not on the move (no editing while driving) */
static void gw_long(lv_event_t *e)
{
	(void)e;
	if (grid_edit || gpj || press_moved()) return; /* (the phone's picture up: a hold on it is the phone's, no edit mode) */
	float v = !isnan(S.gs[BS_SPEED]) ? S.gs[BS_SPEED] : S.live ? S.speed : NAN; /* (the guard takes WiFi's speed too) */
	if (!isnan(v) && v > 3) return;
	grid_edit = true, edit_touch_at = lv_tick_get();
	grid_toolbar(true);
	edit_pause();
}
static void grid_bg_long(lv_event_t *e) { gw_long(e); }

/* the edit menu of a widget: its sizes (the one it has ticked), what it shows, earlier, later, remove */
static void grid_menu_pick(int k);
/* the edit mode's remove button (a card's top-right corner): the widget gone, at once (Undo brings it back) */
static void gw_remove_tap(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	if (!grid_edit || i < 0 || i >= gw_n || gw_n <= 1) return; /* (none left would be the default set again) */
	edit_touch_at = lv_tick_get(); /* (a touch: the edit mode a minute more) */
	if (grid_swiped_at && lv_tick_elaps(grid_swiped_at) < 400) return;
	memmove(&gw[i], &gw[i + 1], (gw_n - i - 1) * sizeof gw[0]);
	gw_n--, gw_fix = -1;
	grid_commit();
}
static void grid_menu(int i)
{
	grid_sel = i;
	const gwid_t *g = &gw[i];
	int n = 0;
	for (int z = 0; z < gw_type[g->type].n; z++) {
		snprintf(pick_buf[n], sizeof pick_buf[n], "%s%dx%d", z == g->size ? "• " : "   ", gw_type[g->type].sz[z].w, gw_type[g->type].sz[z].h);
		pick_words[n] = pick_buf[n], pick_list[n++] = 100 + z;
	}
	if (g->type == GW_STAT || g->type == GW_ACT) pick_words[n] = "Show another", pick_list[n++] = 1;
	if (g->type == GW_COMBO)
		for (int k = 0; k < 3; k++) {
			snprintf(pick_buf[n], sizeof pick_buf[n], "Figure %d: %s", k + 1, bt_stats[g->arg[k]].name);
			pick_words[n] = pick_buf[n], pick_list[n++] = 10 + k;
		}
	if (g->type == GW_TRIP && (g->arg[0] == TRIP_A || g->arg[0] == TRIP_B)) pick_words[n] = "Reset", pick_list[n++] = 2;
	if (i > 0) pick_words[n] = "Move earlier", pick_list[n++] = 3;
	if (i + 1 < gw_n) pick_words[n] = "Move later", pick_list[n++] = 4;
	if (gw_n > 1) pick_words[n] = GP_RED "Remove", pick_list[n++] = 5; /* (none left would be the default set again) */
	char title[96];
	snprintf(title, sizeof title, "%s", g->type == GW_STAT ? bt_stats[g->arg[0]].name : g->type == GW_ACT ? cmdr_car_acts[g->arg[0]].name : gw_type[g->type].name);
	grid_picker(title, n, pick_words, grid_menu_pick);
}
static void grid_menu_pick(int k)
{
	int i = grid_sel, what = pick_list[k];
	if (i < 0 || i >= gw_n) return;
	gwid_t was[GRID_MAX];
	int was_n = gw_n;
	memcpy(was, gw, sizeof was);
	if (what >= 100) gw[i].size = (uint8_t)(what - 100), gw_fix = i;
	else if (what == 1) { grid_pick_slot = 0; pick_group(gw[i].type); return; }
	else if (what >= 10 && what < 13) { grid_pick_slot = what - 10; pick_group(GW_COMBO); return; }
	else if (what == 2) { memset(&trip[gw[i].arg[0]], 0, sizeof trip[0]); trip_store(); return; }
	else if (what == 3 || what == 4) { /* its place and the one before (after) it swapped; it keeps the new one */
		int j = what == 3 ? i - 1 : i + 1;
		uint8_t pg = gw[i].page;
		int8_t c = gw[i].col, r = gw[i].row;
		gw[i].page = gw[j].page, gw[i].col = gw[j].col, gw[i].row = gw[j].row;
		gw[j].page = pg, gw[j].col = c, gw[j].row = r;
		gw_fix = i;
	}
	else if (what == 5) { memmove(&gw[i], &gw[i + 1], (gw_n - i - 1) * sizeof gw[0]); gw_n--; }
	if (!grid_room()) { memcpy(gw, was, sizeof was), gw_n = was_n; gw_fix = -1; grid_pack(); grid_full(); return; } /* (past the last page) */
	grid_commit();
}
/* the layout's text still fits the settings' line (else an added widget would have cleared the whole layout) */
static bool grid_room(void)
{
	char t[sizeof ST.grid];
	grid_text(t, sizeof t);
	if (!t[0] && gw_n) return false;
	grid_pack(); /* (the next frame builds it again either way) */
	for (int i = 0; i < gw_n; i++)
		if (gv[i].page < 0) return false; /* past the last page */
	return true;
}
static void grid_full(void)
{
	static const char *const ok[1] = {"OK"};
	list_dialog("The grid is full: remove a widget first", 1, ok, NULL);
}
/* The catalogue's picker: a panel over the grid, in the grid's units. Its words are laid out side by side as the wide
 * screens take them: each LD_HEAD word starts a group, a column of its own (a heading, the rows under it); a list with
 * no headings flows in columns. [cb] gets the word's index; a tap off the rows closes it. */
static void (*gp_cb)(int);
/* away, and the edit mode's toolbar back (on the top layer, it was put away while the picker showed: over it otherwise) */
static void gp_hide(void)
{
	if (!gp_scrim || lv_obj_is_hidden(gp_scrim)) return;
	show(gp_scrim, false);
	if (grid_bar && grid_edit && grid_shown) show(grid_bar, true);
}
static void gp_pick(lv_event_t *e)
{
	if (FRESH(dash_at, 300)) return;
	gp_hide();
	edit_touch_at = lv_tick_get(); /* (a pick is the edit mode in use) */
	if (gp_cb) gp_cb((int)(intptr_t)lv_event_get_user_data(e));
}
static void gp_close(lv_event_t *e) { (void)e; gp_hide(); }
static void grid_picker(const char *title, int n, const char *const *words, void (*cb)(int))
{
	float m = GG.gap * 2, W = G.W - 2 * GG.x0, H = G.H - 2 * GG.y0, pad = GG.ch * 0.16f;
	float row = fmaxf(GG.ch * 0.3f, fminf(48, GG.ch * 0.45f)); /* a finger's size: 48 px on the Dash */
	float colw = fmaxf(GG.cw * 1.5f, px(140)), gap = GG.gap * 2;
	if (!gp_scrim) {
		/* on the grid, over its pages, not on the top layer: LVGL looks for an opaque cover only among the screen's own
		 * objects, so there each scrolled frame of its list drew the whole page under the panel first, cards, icons
		 * and all, then the scrim over it (as the Settings once: settings_build). Here the panel is that cover */
		gp_scrim = box(grid_root);
		lv_obj_set_gesture_bubble(gp_scrim, false); /* (a flick across the picker is not the grid's page turn under it) */
		place(gp_scrim, 0, 0, G.W, G.H);
		fill(gp_scrim, 0xB0000000);
		tappable(gp_scrim, gp_close, 0, 0);
	}
	static lv_obj_t *was; /* the panel before: away after this event (a row of it may be the one being tapped) */
	if (was) show(was, false), lv_obj_delete_async(was);
	lv_obj_t *p = was = box(gp_scrim);
	place(p, GG.x0, GG.y0, W, H);
	fill(p, M3_DIALOG);
	lv_obj_set_style_radius(p, ri(GG.ch * 0.12f), 0);
	lv_obj_set_clickable(p, true); /* a tap on it, off its rows, keeps it open */
	lv_obj_t *t = label(p, gf(REGULAR, 0.2f), M3_ON_SURFACE);
	lv_label_set_text(t, title);
	lv_obj_set_pos(t, ri(pad), ri(pad * 0.8f));
	lv_obj_update_layout(t);
	float top = pad * 0.8f + lv_obj_get_height(t) + pad * 0.5f;
	lv_obj_t *body = box(p);
	place(body, pad, top, W - 2 * pad, H - top - pad * 0.5f);
	lv_obj_set_height(body, LV_SIZE_CONTENT); /* (the panel as tall as its rows, the grid's height at most: then it scrolls) */
	lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_column(body, ri(gap), 0);
	lv_obj_set_style_pad_row(body, ri(m), 0);
	lv_obj_set_scroll_dir(body, LV_DIR_VER);
	lv_obj_set_scrollable(body, true);
	lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
	lv_obj_t *col = NULL;
	for (int k = 0; k < n; k++) {
		bool head = words[k][0] == LD_HEAD[0];
		if (head || !col) { /* a group's column (a list with no headings: each row a cell of the flow) */
			col = box(body);
			lv_obj_set_width(col, ri(colw));
			lv_obj_set_height(col, LV_SIZE_CONTENT);
			lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
			lv_obj_set_style_pad_row(col, ri(GG.gap * 0.6f), 0);
		}
		/* a row: a button (filled), a heading (none); a word starting with GP_RED in red (Remove) */
		bool red = words[k][0] == GP_RED[0];
		lv_obj_t *r = box(col);
		lv_obj_set_size(r, LV_PCT(100), ri(head ? row * 0.8f : row));
		lv_obj_t *l = label(r, head ? gf_min(MEDIUM, 0.13f, 15) : gf_min(REGULAR, 0.17f, 17), head ? M3_PRIMARY : red ? ALERT : M3_ON_SURFACE);
		lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
		const lv_image_dsc_t *ic = words == pick_words ? pick_ic[k] : NULL; /* (a button: its icon, then its name) */
		float lx = row * 0.3f + (ic ? row * 0.55f : 0);
		if (ic) align(icon_px(r, ic, M3_ON_SURFACE, row * 0.45f), LV_ALIGN_LEFT_MID, ri(row * 0.3f), 0);
		lv_obj_set_width(l, ri(colw - lx - row * 0.2f));
		lv_label_set_text(l, words[k] + (head || red));
		align(l, LV_ALIGN_LEFT_MID, ri(lx), 0);
		lv_obj_set_style_radius(r, ri(row * 0.25f), 0);
		if (!head) fill(r, 0xFF38363Eu), tappable(r, gp_pick, k, 0), pressed_look(r, 0x40E6E0E9);
		if (!head) lv_obj_add_event_cb(r, round_fill_draw, LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS, NULL); /* (its corners from pictures) */
		if (!head && words[0][0] != LD_HEAD[0]) col = NULL; /* (no headings: the next row is a cell of its own) */
	}
	gp_cb = cb;
	memset(pick_ic, 0, sizeof pick_ic); /* (the next list sets its own, or has none) */
	lv_obj_update_layout(body);
	float bh = fminf(lv_obj_get_height(body), H - top - pad * 0.5f), ph = top + bh + pad;
	lv_obj_set_height(body, ri(bh));
	place(p, GG.x0, GG.y0 + (H - ph) / 2, W, ph);
	lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
	lv_obj_move_foreground(gp_scrim);
	show(gp_scrim, true);
	if (grid_bar) show(grid_bar, false); /* (the toolbar, on the top layer: it would lie over the panel's foot) */
	dash_at = lv_tick_get(); /* (the tap that opened it presses none of its rows) */
}
/* adding (or changing what a widget shows): the type, then for a figure or a button its group, then the one */
static void pick_one(int k)
{
	int v = pick_list[k];
	if (grid_pick_slot >= 0 && grid_sel >= 0 && grid_sel < gw_n) { /* a change */
		gwid_t *g = &gw[grid_sel], was = *g;
		if (g->type == GW_COMBO) g->arg[grid_pick_slot] = (int16_t)v;
		else g->arg[0] = (int16_t)v;
		if (!grid_room()) { *g = was, grid_pick_slot = -1; grid_pack(); grid_full(); return; }
	} else if (gw_n < GRID_MAX) {
		gwid_t g = {(uint8_t)grid_pick_t, 0, (uint8_t)grid_at, {(int16_t)v, -1, -1}, -1, -1}; /* (the page shown, its first free place) */
		for (int z = 0; grid_pick_t == GW_STAT && z < gw_type[GW_STAT].n; z++) /* a figure: 2x1 at first */
			if (gw_type[GW_STAT].sz[z].w == 2 && gw_type[GW_STAT].sz[z].h == 1) g.size = (uint8_t)z;
		gw[gw_n++] = g;
		if (!grid_room()) { gw_n--, grid_pick_slot = -1; grid_pack(); grid_full(); return; }
	} else {
		grid_pick_slot = -1;
		grid_full();
		return;
	}
	grid_pick_slot = -1;
	grid_commit();
}
static void pick_in_group(int k)
{
	int grp = pick_list[k], n = 0;
	bool stats = grid_pick_t == GW_STAT || grid_pick_t == GW_COMBO;
	if (stats) {
		for (int s = 0; s < BS_COUNT && n < 200; s++)
			if (bt_stats[s].group == grp) pick_words[n] = bt_stats[s].name, pick_list[n++] = s;
		grid_picker(bt_group_name[grp], n, pick_words, pick_one);
	} else {
		const char *gname = cmdr_car_acts[grp].group;
		for (int a = 0; a < cmdr_car_act_count && n < 200; a++)
			if (!strcmp(cmdr_car_acts[a].group, gname)) pick_ic[n] = car_act_icon[a], pick_words[n] = cmdr_car_acts[a].name, pick_list[n++] = a;
		grid_picker(act_group(grp), n, pick_words, pick_one);
	}
}
static void pick_group(int t)
{
	grid_pick_t = t;
	int n = 0;
	if (t == GW_STAT || t == GW_COMBO) {
		for (int g = 0; g < BG_GROUPS; g++) pick_words[n] = bt_group_name[g], pick_list[n++] = g;
		grid_picker("Figures", n, pick_words, pick_in_group);
	} else { /* the car panel's groups, in its order (each by its first action) */
		for (int a = 0; a < cmdr_car_act_count && n < 200; a++)
			if (!a || strcmp(cmdr_car_acts[a].group, cmdr_car_acts[a - 1].group)) pick_words[n] = act_group(a), pick_list[n++] = a;
		grid_picker("Buttons", n, pick_words, pick_in_group);
	}
}
static void pick_type(int k)
{
	int t = pick_list[k];
	grid_pick_slot = -1, grid_sel = -1;
	if (t == GW_STAT || t == GW_ACT) { pick_group(t); return; }
	if (gw_n >= GRID_MAX) { grid_full(); return; }
	gwid_t g = {(uint8_t)t, 0, (uint8_t)grid_at, {-1, -1, -1}, -1, -1}; /* (the page shown, its first free place) */
	if (t == GW_COMBO) g.arg[0] = BS_OUTSIDE, g.arg[1] = BS_CABIN, g.arg[2] = BS_LV_V;
	if (t == GW_TRIP) g.arg[0] = TRIP_TODAY;
	gw[gw_n++] = g;
	if (!grid_room()) { gw_n--; grid_pack(); grid_full(); return; }
	grid_commit();
}
/* The catalogue by group: each figure group's heading, its special widgets, then its figures; the car's buttons last */
enum { PICK_FIGS = 1000, PICK_BUTTONS = 2000, PICK_HEAD = -1 };
static const struct { uint8_t group; int8_t types[3]; } add_groups[] = {
	{BG_BATTERY, {GW_BATTERY, -1, -1}}, {BG_ENERGY, {GW_POWER, -1, -1}},       {BG_DRIVE, {GW_SPEED, GW_TRIP, -1}},
	{BG_ROUTE, {GW_NAV, -1, -1}},       {BG_MEDIA, {GW_MEDIA, GW_PROJ, -1}},   {BG_CLIMATE, {-1, -1, -1}},
	{BG_ASSIST, {-1, -1, -1}},          {BG_BODY, {GW_WARN, -1, -1}},          {BG_WHEELS, {GW_TYRES, -1, -1}},
	{BG_CAR, {GW_CLOCK, GW_LINKS, GW_COMBO}},
};
_Static_assert(sizeof add_groups / sizeof *add_groups == BG_GROUPS, "each figure group in the add list once");
static void grid_add_pick(int k)
{
	int v = pick_list[k];
	if (v >= PICK_BUTTONS) { pick_group(GW_ACT); return; }
	if (v >= PICK_FIGS) {
		grid_pick_t = GW_STAT, grid_pick_slot = -1, grid_sel = -1;
		pick_list[0] = v - PICK_FIGS;
		pick_in_group(0);
		return;
	}
	if (v >= 0) pick_list[k] = v, pick_type(k);
}
static void grid_add(lv_event_t *e)
{
	(void)e;
	int n = 0;
	grid_pick_slot = -1, grid_sel = -1, edit_touch_at = lv_tick_get(); /* (an addition: no menu's change left over) */
	static char head[BG_GROUPS + 1][40];
	for (size_t a = 0; a < sizeof add_groups / sizeof *add_groups; a++) {
		int g = add_groups[a].group;
		snprintf(head[a], sizeof head[a], LD_HEAD "%s", bt_group_name[g]);
		pick_words[n] = head[a], pick_list[n++] = PICK_HEAD;
		for (int j = 0; j < 3; j++)
			if (add_groups[a].types[j] >= 0) pick_words[n] = gw_type[add_groups[a].types[j]].name, pick_list[n++] = add_groups[a].types[j];
		pick_words[n] = "Figures…", pick_list[n++] = PICK_FIGS + g;
	}
	snprintf(head[BG_GROUPS], sizeof head[BG_GROUPS], LD_HEAD "Car controls");
	pick_words[n] = head[BG_GROUPS], pick_list[n++] = PICK_HEAD;
	pick_words[n] = "Buttons…", pick_list[n++] = PICK_BUTTONS;
	grid_picker("Add a widget", n, pick_words, grid_add_pick);
}
static void grid_undo_tap(lv_event_t *e) /* the last change of this edit back (once) */
{
	(void)e;
	if (!grid_can_undo) return;
	memcpy(ST.grid, grid_undo, sizeof ST.grid), grid_can_undo = false;
	save(DASH_SETTINGS_SAVE);
	grid_built[0] = 0;
	edit_touch_at = lv_tick_get();
}
static void grid_done(lv_event_t *e) { (void)e; grid_edit = false, grid_toolbar(false); }
static void grid_settings(lv_event_t *e) { (void)e; grid_edit = false, grid_toolbar(false); dash_ui_show(DASH_VIEW_SETTINGS); }
static void grid_panel(lv_event_t *e) { (void)e; grid_edit = false, grid_toolbar(false); dash_ui_show(DASH_VIEW_CAR_PANEL); }
static void grid_reset_yes(int k)
{
	if (k != 0) return;
	memcpy(grid_undo, ST.grid, sizeof grid_undo), grid_can_undo = true;
	ST.grid[0] = 0;
	save(DASH_SETTINGS_SAVE);
	grid_built[0] = 0;
}
static void grid_reset(lv_event_t *e)
{
	(void)e;
	static const char *const w[2] = {"Restore the default widgets", "Cancel"};
	list_dialog("Restore the default widgets?", 2, w, grid_reset_yes);
}
static lv_obj_t *grid_undo_l; /* the toolbar's Undo: dim while there is nothing to undo */
static void grid_toolbar(bool on)
{
	grid_can_undo = false; /* (an edit's own changes only: called as the edit mode starts and as it ends) */
	if (!on && gpic_auto >= 0) gpic_auto = -2; /* the picture widget seen before the edit: still seen (grid_aa_auto) */
	if (!grid_bar) {
		grid_bar = box(lv_layer_top());
		static const char *const word[6] = {"Add widget", "Undo", "Car controls", "Default set", "Settings", "Done"};
		static void (*const cb[6])(lv_event_t *) = {grid_add, grid_undo_tap, grid_panel, grid_reset, grid_settings, grid_done};
		/* the edit mode's buttons in the strip under the grid (GG.bar tall), each about 1.6 cells wide */
		float bw = fminf(GG.cw * 1.6f, (G.W - 2 * GG.x0) / 6.4f), bh = GG.bar, gap = GG.gap, w = 6 * bw + 5 * gap;
		place(grid_bar, (G.W - w) / 2, G.H - bh - GG.y0, w, bh);
		for (int k = 0; k < 6; k++) {
			lv_obj_t *b = box(grid_bar);
			place(b, k * (bw + gap), 0, bw, bh);
			fill(b, k == 5 ? GRID_LIT_OPT : M3_DIALOG);
			lv_obj_set_style_radius(b, ri(bh / 2), 0);
			pressed_look(b, 0x40FFFFFF);
			tappable(b, cb[k], 0, 0);
			lv_obj_t *l = label(b, gf_min(MEDIUM, 0.13f, 16), k == 5 ? LIT : M3_ON_SURFACE);
			if (k == 1) grid_undo_l = l;
			lv_label_set_text(l, word[k]);
			lv_obj_center(l);
		}
	}
	lv_obj_move_to_index(grid_bar, 0); /* under the dialogs and menus it opens (they share the top layer) */
	show(grid_bar, on);
	lv_obj_invalidate(grid_root); /* (every card's edge changes: one redraw of the whole, not a strip for each card) */
	for (int i = 0; i < gw_n; i++)
		gedge(i);
}

/* ---- the dash's side: made at the start, shown in place of the dash while it is on ---- */
lv_obj_t *dash_ui_grid(void) { return grid_root; }
static void grid_init(lv_obj_t *scr)
{
	grid_geom();
	grid_root = box(scr);
	place(grid_root, 0, 0, G.W, G.H);
	fill(grid_root, BLACK);
	lv_obj_set_clickable(grid_root, true);
	lv_obj_set_gesture_bubble(grid_root, false); /* the gestures stop here (each card and page passes them up) */
	lv_obj_add_event_cb(grid_root, grid_swipe, LV_EVENT_GESTURE, NULL);
	lv_obj_add_event_cb(grid_root, grid_bg_long, LV_EVENT_LONG_PRESSED, NULL);
	show(grid_root, false);
}
static bool grid_on(const dash_state_t *s)
{
	if (view != DASH_VIEW_DASH) return false;
	if (grid_edit || gpj) return true; /* (the phone's picture in a widget: the grid stays while it shows) */
	(void)s;
	return ST.grid_mode == DASH_GRID_ALWAYS; /* a layout of its own (Settings, Layout) */
}
/* the glows and the snackbar: the dash's (in its root, under the grid while it shows), over the grid's widgets */
static void grid_parts(bool over)
{
	lv_obj_t *const parts[4] = {glow_l, glow_r, glow_b, snack};
	for (int k = 0; k < 4; k++) {
		if (!parts[k]) continue;
		if (over) {
			lv_obj_set_parent(parts[k], grid_root);
			lv_obj_move_foreground(parts[k]);
		} else if (lv_obj_get_parent(parts[k]) == grid_root) { /* (left alone if the split has taken it) */
			lv_obj_set_parent(parts[k], root);
			if (k < 3) lv_obj_move_to_index(parts[k], k); /* under everything, as made */
		}
	}
}
/* The picture widget on the page in view (the first; -1 none), while the grid shows outside its edit mode */
static int grid_pic(void)
{
	if (!grid_shown || grid_edit || view != DASH_VIEW_DASH) return -1;
	for (int i = 0; i < gw_n; i++)
		if (gv[i].page == grid_at && gw_pic(i)) return i;
	return -1;
}
/* PJ_REGION: the picture widget's region while it is in view (a session starting then takes it), none otherwise (the
 * split's); left as it is while a session shows in the grid. Written only as it changes, whole (renamed over). */
static void grid_region(void)
{
	if (gpj) return;
	char want[48] = "";
	int i = grid_pic(), r[4];
	if (i >= 0) pic_rect(i, r), snprintf(want, sizeof want, "%d %d %d %d\n", r[0], r[1], r[2], r[3]);
	if (!strcmp(want, gpic_said)) return;
	if (!want[0]) { unlink(dash_ui_pj_region), gpic_said[0] = 0; return; }
	char tmp[600];
	snprintf(tmp, sizeof tmp, "%s.new", dash_ui_pj_region);
	FILE *f = fopen(tmp, "w");
	if (!f) return; /* (tried again at the next frame) */
	bool ok = fputs(want, f) >= 0;
	if (fclose(f) == 0 && ok && rename(tmp, dash_ui_pj_region) == 0) snprintf(gpic_said, sizeof gpic_said, "%s", want);
}
/* Android Auto made ready as the picture widget comes into view (each time; a STOP holds until then), as its button
 * would: not while WiFi is live or joining (Android Auto's AP takes the radio), nor without its certificate */
static void grid_aa_auto(const dash_state_t *s)
{
	if (grid_edit) return; /* (the widget stays in view through the edit mode: leaving it is no new arrival) */
	int i = grid_pic();
	if (gpic_auto == -2) { gpic_auto = i; return; } /* (after an edit: as it is now, no start) */
	if (i == gpic_auto) return;
	gpic_auto = i;
	if (i < 0 || s->wifi_live || s->wifi == WIFI_JOINING || s->wifi == WIFI_HELLO) return;
	bool cert, aa, x;
	aa_look(&cert, &aa, &x);
	if (!cert || aa || x || aa_stopping || access(dash_ui_aa_up, F_OK) == 0) return;
	save(DASH_AA_START);
	aa_pending = true, aa_pending_x = false, aa_pending_at = lv_tick_get();
}
static bool overlay_open(void)
{
	return (mm_scrim && !lv_obj_is_hidden(mm_scrim)) || (cf_scrim && !lv_obj_is_hidden(cf_scrim)) ||
	       (ld_scrim && !lv_obj_is_hidden(ld_scrim)) || (gp_scrim && !lv_obj_is_hidden(gp_scrim));
}
/* PJ_VISIBLE while the grid shows the session's picture with nothing over it (a dialog: the decoder holds, the touches
 * stay LVGL's); only the grid's own raise is dropped here (the split keeps its own) */
static void grid_pj_visible(void)
{
	bool want = gpj && grid_shown && !grid_edit && view == DASH_VIEW_DASH && !overlay_open(); /* (the edit mode: AA going) */
	if (want == gpj_vis) return;
	gpj_vis = want;
	if (want) close(open(PJ_VISIBLE, O_CREAT | O_WRONLY | O_CLOEXEC, 0644));
	else unlink(PJ_VISIBLE);
}
static void grid_glows_cut(bool cut);
/* The AA receiver's marker as it comes or goes: its region (the grid widget's), or empty (the split's) */
static void grid_pj_marker(bool up)
{
	bool was = gpj;
	gpj = false;
	if (up) {
		FILE *f = fopen(dash_ui_pj_marker, "r");
		if (f) gpj = fscanf(f, "%d %d %d %d", &gpj_r[0], &gpj_r[1], &gpj_r[2], &gpj_r[3]) == 4, fclose(f);
	}
	if (gpj == was) return;
	if (gpj) grid_edit = false, grid_toolbar(false), overlays_close();
	grid_glows_cut(gpj);
	grid_built[0] = 0; /* built again: the picture's card bare, or back */
	lv_obj_invalidate(lv_screen_active());
	if (!gpj) lv_timer_create(pj_repaint_cb, 600, NULL); /* (as the split's: what a late picture left) */
}
/* Which of the dash's edge glows the decoder draws over the session's picture (bit 0 the left, 1 the right): those the
 * picture reaches into */
static int grid_pj_glows(void)
{
	if (!gpj || !grid_shown) return 0;
	int end = gpj_r[0] + gpj_r[2];
	return (gpj_r[0] < (int)glow_dsc[0].header.w) | (end > G.W - glow_dsc[1].header.w) << 1;
}
/* ... and the dash's own cut to the picture's edge meanwhile (each image's bright edge kept), whole again after */
static void grid_glows_cut(bool cut)
{
	int l = (int)glow_dsc[0].header.w, r = (int)glow_dsc[1].header.w, end = gpj_r[0] + gpj_r[2];
	lv_image_set_inner_align(glow_r, LV_IMAGE_ALIGN_TOP_RIGHT);
	if (!cut) {
		lv_obj_set_size(glow_l, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		lv_obj_set_size(glow_r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		lv_obj_set_x(glow_r, ri(G.W - r));
		return;
	}
	lv_obj_set_width(glow_l, gpj_r[0] < l ? gpj_r[0] : l);
	lv_obj_set_x(glow_r, end > G.W - r ? end : ri(G.W - r));
	lv_obj_set_width(glow_r, end > G.W - r ? ri(G.W) - end : r);
}
static bool overlay_open(void);
/* a finger on the screen now (the page automation waits for none) */
static bool finger_down(void)
{
	for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in))
		if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) return true;
	return false;
}
static void grid_set(const dash_state_t *s)
{
	if (!grid_shown) { /* over the dash (left as it is under it: covered, LVGL draws none of it) */
		grid_shown = true;
		overlays_close();
		dash_at = lv_tick_get(); /* the tap aimed at the dash as the grid came presses nothing of it */
		show(grid_root, true);
		grid_parts(true);
	}
	if (grid_edit && lv_tick_elaps(edit_touch_at) > 60000) grid_edit = false, grid_toolbar(false); /* left on: it ends */
	grid_rebuild();
	{ /* the page for what the car is doing (Settings: Page when driving, parked, charging), as it starts doing it; left
	   * to the driver in between, and never under a finger or while editing */
		static bt_sit_t sit;
		static bool sit_ready;
		if (!sit_ready) bt_sit_init(&sit), sit_ready = true;
		int now_sit = bt_situation(&sit, s->gs, s->live, lv_tick_get());
		/* the page waits (10 s at most) for no finger and no menu; dropped as the driver turns a page (grid_swipe), in the
		 * edit mode, or with the phone's picture in a widget (its page held, as a swipe is) */
		if (now_sit >= 0) sit_pg = ST.grid_auto[now_sit], sit_pg_at = lv_tick_get();
		if (sit_pg && (gpj || grid_edit || lv_tick_elaps(sit_pg_at) > 10000)) sit_pg = 0;
		if (sit_pg >= 1 && drag_i < 0 && resize_i < 0 && !overlay_open() && !finger_down()) {
			if (sit_pg <= grid_pages && sit_pg - 1 != grid_at) grid_show_page(sit_pg - 1);
			sit_pg = 0;
		}
	}
	if (grid_undo_l) text_color(grid_undo_l, grid_can_undo ? M3_ON_SURFACE : W38);
	/* the pages not shown yet: one built and filled a frame, with no finger down and not in the frame that rebuilt the
	 * layout (a page turned to before its turn is built then; filled here, its first turn draws it and no more) */
	for (int k = 0; k < GRID_PAGES && grid_built[0] && !grid_rebuilt && drag_i < 0 && resize_i < 0 && !finger_down(); k++)
		if (grid_page[k] && !page_built[k]) {
			grid_build_page(k);
			for (int i = 0; i < gw_n; i++)
				if (gv[i].card && gv[i].page == k) gw_set(i, s);
			break;
		}
	grid_rebuilt = false;
	for (int i = 0; i < gw_n && grid_built[0]; i++) { /* (a layout committed, not built yet: its list over the old cards) */
		/* the page shown alone (its words, figures and arcs: the others draw nothing, and the default has four pages); a
		 * figure's lowest and highest kept on every page, built or not; the picture widget always (its session), and
		 * the card being dragged (across the pages). A page shown gets its own at once (grid_show_page) */
		if (gv[i].page != grid_at && gw[i].type != GW_PROJ && !(drag_on && i == drag_i)) {
			float v = gw[i].type == GW_STAT ? s->gs[gw[i].arg[0]] : NAN;
			if (!isnan(v)) gv[i].lo = fminf(gv[i].lo, v), gv[i].hi = fmaxf(gv[i].hi, v);
			continue;
		}
		if (gv[i].card) gw_set(i, s);
	}
	grid_region();
	edit_resume_tick(); /* (before the picture widget's own start: one start, the mode paused) */
	grid_aa_auto(s);
	grid_pj_visible();
}
static void grid_hide(void)
{
	if (grid_shown) {
		grid_shown = false, grid_edit = false;
		if (grid_bar) show(grid_bar, false);
		overlays_close();
		dash_at = lv_tick_get();
		grid_parts(false);
		show(grid_root, false);
		first = true; /* the dash set whole again */
	}
	gpic_auto = -1;
	grid_region();
	edit_resume_tick();
	grid_pj_visible();
}

/* ---- what the grid asks the Commander for: the fields of the widgets on the page shown, a trip's while any trip
 * widget is in the grid (it counts across pages), and the gear (a door or the trunk opens in P only) ---- */
static void gfield_add(uint8_t *has, const uint8_t *f, int n)
{
	for (int k = 0; k < n && f[k]; k++) has[f[k] >> 3] |= (uint8_t)(1 << (f[k] & 7));
}
#define GF(...) gfield_add(has, (const uint8_t[]){__VA_ARGS__}, (int)sizeof((const uint8_t[]){__VA_ARGS__}))
int dash_ui_bt_fields(uint8_t *out, int cap)
{
	if (!grid_shown || !gw_n) return 0;
	uint8_t has[256 / 8] = {0};
	/* always: the gear; the glows over the grid (indicators, brake, blind spots); the trips, counted whatever shows
	 * (speed, power; the charge, for since-charge) */
	GF(66, 63, 64, 65, 106, 107, 61, 28, 29, 35, 36, 37, 111, 24); /* (24: the car's screen, for follow-car brightness) */
	for (int i = 0; i < gw_n; i++) {
		const gwid_t *g = &gw[i];
		if (gv[i].page != grid_at) continue;
		bool big = gv[i].w >= 4;
		switch (g->type) {
		case GW_STAT: gfield_add(has, bt_stat_fields[g->arg[0]], 5); break;
		case GW_COMBO:
			for (int k = 0; k < 3; k++) gfield_add(has, bt_stat_fields[g->arg[k]], 5);
			break;
		case GW_NAV: GF(6, 7, 8, 9, 10); break;
		case GW_MEDIA: GF(11, 12, 13, 14, 15, 17, 18, 19, 20, 21); break;
		case GW_SPEED: GF(61); if (big) GF(110, 62, 105); break;
		case GW_POWER: GF(28, 29); if (big) GF(51, 53, 33, 32); break;
		case GW_BATTERY: GF(35, 36, 37, 111, 112); if (big) GF(42, 43, 44, 49); break;
		case GW_TYRES: GF(132, 133, 134, 135); break;
		case GW_ACT: { /* its state's fields */
			int r = act_rule(g->arg[0]); /* (not gv[].rule: between an edit and the rebuild, the card is the last layout's) */
			if (r >= 0 && act_rules[r].how == AR_MASSAGE_L) GF(130);
			else if (r >= 0 && act_rules[r].how == AR_MASSAGE_R) GF(131);
			else if (r >= 0) gfield_add(has, bt_stat_fields[act_rules[r].stat], 5);
			break;
		}
		case GW_WARN: GF(113, 114, 115, 116, 117, 118, 106, 107, 132, 133, 134, 135); break;
		default: break;
		}
	}
	int n = 0;
	for (int f = 1; f < 256 && n < cap; f++)
		if (has[f >> 3] >> (f & 7) & 1) out[n++] = (uint8_t)f;
	return n;
}
#undef GF
