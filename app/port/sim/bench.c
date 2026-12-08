/* Host frame benchmark: the real dash UI (ui/dash_ui.c, grid.c, the scenes) driven frame by frame at a 16 ms tick through
 * fixed scenarios, with the device's draw buffer (partial strips: LV_LINUX_FBDEV_BUFFER_SIZE rows of the turned panel's
 * width, the profile's DASH_FB_ROWS). Per scenario: frames, frames that redrew, the area flushed per frame (px and % of
 * the canvas), the flushes (strips, each a pass over the widget tree), the draw tasks by type, the layers (opacity,
 * transform, blend: each an extra buffer), objects laid out again, and the host's ms (an arm64 Mac: a reference only).
 * Numbers that do not depend on the CPU: area, strips, tasks, layers. Each scenario's top invalidators (the deepest object
 * covering each invalidated area, named by its nearest named ancestor) are printed under the table.
 * usage: dash-bench [out.json]          make -f ui.mk bench BUILD=build/bench   (DEVICE=f133 for the other profile)
 * BENCH_TRACE=1: every invalidated area and each frame's strips printed. BENCH_TIME=1: for comparing ms (the tasks are
 * then only counted: naming each one costs time, most where the drawing is done in event handlers). */
#include "../../ui/dash_ui.c" /* its statics: the settings' pages, the dialog, the grid's state */
#include "../../ui/scenes.h"
#include "src/draw/lv_draw_private.h"
#include "src/core/lv_obj_private.h"
#include "src/core/lv_obj_class_private.h"
#include "src/indev/lv_indev_private.h"
#include "src/misc/lv_area_private.h"
#include "src/core/lv_obj_draw_private.h"

#ifndef LV_LINUX_FBDEV_BUFFER_SIZE
#define LV_LINUX_FBDEV_BUFFER_SIZE 60
#endif

static int W, H;
static uint32_t clock_ms = 1;
static uint32_t tick(void) { return clock_ms; }
static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* ---- one frame's counts ---- */
enum { NT = 16 };
static const char *const tname[NT] = {"none", "fill", "border", "shadow", "letter", "label", "image", "layer", "line", "arc",
				      "tri", "maskr", "maskb", "blur", "vec", "3d"};
typedef struct {
	long px, flush, tasks[NT], layers, layer_px, relayout, objs;
	double ms;
} fr_t;
static fr_t BF;

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
	BF.px += lv_area_get_size(a), BF.flush++;
	lv_display_flush_ready(d);
}

/* ---- naming objects: the UI's statics (nearest named ancestor) ---- */
typedef struct { lv_obj_t **p; const char *n; } nm_t;
#define N1(x) {&x, #x}
static nm_t names[256];
static int nnames;
static void name_add(lv_obj_t **p, const char *n) { if (nnames < 256) names[nnames++] = (nm_t){p, n}; }
static void names_init(void)
{
	static const nm_t one[] = {N1(steer), N1(root), N1(glow_l), N1(glow_r), N1(glow_b), N1(pedal), N1(pedal_fill), N1(pedal_name),
		N1(pedal_val), N1(car_panel), N1(aa_btn), N1(x_btn), N1(lights_row), N1(dest_card), N1(dest_head), N1(dest_name),
		N1(no_route), N1(ring), N1(speed_l), N1(unit_l), N1(gear_l), N1(cue), N1(limit_sign), N1(limit_l), N1(rear_v),
		N1(rear_u), N1(front_v), N1(front_u), N1(ap_disc), N1(ap_glyph), N1(ap_ring), N1(outside_l), N1(dial), N1(dial_temp),
		N1(dial_pct), N1(dial_range), N1(charge_box), N1(stats_box), N1(gball), N1(g_val), N1(g_peak), N1(pdial), N1(brake_car),
		N1(brake_temps), N1(tip), N1(snack), N1(project), N1(panel), N1(panel_msg), N1(settings), N1(set_dlg), N1(set_status),
		N1(set_step), N1(set_wheel), N1(set_slider), N1(net_list), N1(near_list), N1(net_edit), N1(mm_scrim), N1(cf_scrim),
		N1(ld_scrim), N1(ld_box), N1(ld_list), N1(gp_scrim), N1(grid_root), N1(grid_bar), N1(grid_lifted), N1(pair_view)};
	for (size_t i = 0; i < sizeof one / sizeof one[0]; i++) name_add(one[i].p, one[i].n);
	static char buf[64][24];
	int b = 0;
	for (int i = 0; i < SET_TABS && b < 64; i++) snprintf(buf[b], 24, "set_page[%d]", i), name_add(&set_page[i], buf[b++]);
	for (int i = 0; i < GRID_PAGES && b < 64; i++) snprintf(buf[b], 24, "grid_page[%d]", i), name_add(&grid_page[i], buf[b++]);
	for (int i = 0; i < 5 && b < 64; i++) snprintf(buf[b], 24, "stat_val[%d]", i), name_add(&stat_val[i], buf[b++]);
	name_add(&link_w.box, "link_w.box"), name_add(&link_b.box, "link_b.box");
}
static const char *name_of(const lv_obj_t *o)
{
	for (int i = 0; i < nnames; i++)
		if (*names[i].p && *names[i].p == o) return names[i].n;
	return NULL;
}
static const char *first_text(const lv_obj_t *o, int depth)
{
	if (lv_obj_check_type(o, &lv_label_class)) return lv_label_get_text(o);
	for (uint32_t i = 0; depth && i < lv_obj_get_child_count(o); i++) {
		const char *t = first_text(lv_obj_get_child(o, i), depth - 1);
		if (t && *t) return t;
	}
	return NULL;
}
static void describe(const lv_obj_t *o, char *out, size_t n)
{
	const lv_obj_t *a = o;
	const char *nm = NULL;
	while (a && !(nm = name_of(a))) a = lv_obj_get_parent(a);
	const char *t = first_text(o, 2);
	snprintf(out, n, "%s%s%s %dx%d@%d,%d%s%.24s%s", nm ? nm : "?", a == o ? "" : " > ", a == o ? "" : o->class_p->name,
		 (int)lv_obj_get_width(o), (int)lv_obj_get_height(o), (int)o->coords.x1, (int)o->coords.y1, t ? " \"" : "", t ? t : "",
		 t ? "\"" : "");
}
/* the smallest shown object whose drawn area holds [a] */
static const lv_obj_t *held;
static long held_d;
static void holder(const lv_obj_t *o, const lv_area_t *a, int depth)
{
	if (lv_obj_is_hidden(o)) return;
	lv_area_t c = o->coords;
	int32_t e = lv_obj_get_ext_draw_size(o);
	lv_area_increase(&c, e, e);
	if (!lv_area_is_in(a, &c, 0)) return;
	long sz = lv_area_get_size(&c); /* the smallest that holds it (the topmost of equals): most often the invalidator itself */
	if (sz <= held_d) held = o, held_d = sz;
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) holder(lv_obj_get_child(o, i), a, depth + 1);
}

/* ---- per scenario ---- */
typedef struct {
	char who[120];
	long hits, px;
} inv_t;
static const char *trace_as = ""; /* BENCH_TRACE=1: each invalidated area printed, with its scenario */
static inv_t inv[64];
static int ninv;
static bool counting;
static void inv_note(const lv_area_t *a)
{
	held = NULL, held_d = LONG_MAX; /* (a layer itself holds everything: only its children count) */
	if (getenv("BENCH_TRACE")) printf("%s: %dx%d@%d,%d\n", trace_as, (int)lv_area_get_width(a), (int)lv_area_get_height(a), (int)a->x1, (int)a->y1);
	lv_obj_t *scr[] = {lv_screen_active(), lv_layer_top()};
	for (int i = 0; i < 2; i++)
		for (uint32_t k = 0; k < lv_obj_get_child_count(scr[i]); k++) holder(lv_obj_get_child(scr[i], k), a, 1);
	const lv_obj_t *h = held;
	char d[120];
	if (h) describe(h, d, sizeof d);
	else snprintf(d, sizeof d, "(the screen: no single child holds it) %dx%d@%d,%d", (int)lv_area_get_width(a), (int)lv_area_get_height(a), (int)a->x1, (int)a->y1);
	int k = 0;
	while (k < ninv && strcmp(inv[k].who, d)) k++;
	if (k == ninv) {
		if (ninv == 64) return;
		inv[ninv] = (inv_t){0}, snprintf(inv[ninv++].who, sizeof inv[0].who, "%s", d);
	}
	inv[k].hits++, inv[k].px += lv_area_get_size(a);
}
static void on_invalidate(lv_event_t *e)
{
	lv_display_t *d = lv_event_get_target(e); /* (not get_max_row's probes while it draws: no real area) */
	if (counting && !d->rendering_in_progress) inv_note(lv_event_get_param(e));
}
/* layers: the objects that ask for one, gathered each frame */
static lv_obj_t *lay_obj[64];
static int nlay;
static inv_t lays[32];
static int nlays;
static void lay_walk(lv_obj_t *o)
{
	if (lv_obj_is_hidden(o)) return;
	if (o->spec_attr && o->spec_attr->layer_type != LV_LAYER_TYPE_NONE && nlay < 64) lay_obj[nlay++] = o;
	if (o->layout_inv) BF.relayout++;
	BF.objs++;
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) lay_walk(lv_obj_get_child(o, i));
}
static void on_refr_start(lv_event_t *e)
{
	nlay = 0;
	lay_walk(lv_screen_active()), lay_walk(lv_layer_top());
}
static inv_t tks[64]; /* draw tasks by the object that asked for them */
static int ntks;
static int32_t eval_cb(lv_draw_unit_t *u, lv_draw_task_t *t)
{
	if (t->type < NT) BF.tasks[t->type]++;
	static int timing = -1; /* BENCH_TIME=1: the tasks counted, not named (naming one drawn in an event walks the whole
				 * tree: it weighs on the frame's ms, and most on what draws from events) */
	if (timing < 0) timing = getenv("BENCH_TIME") != NULL;
	if (timing) return 0;
	if (counting && t->type != LV_DRAW_TASK_TYPE_LAYER) {
		const lv_obj_t *o = ((lv_draw_dsc_base_t *)t->draw_dsc)->obj;
		char d[120] = "";
		if (o) describe(o, d, sizeof d);
		else { /* drawn in an event (no object in the task): the smallest object holding its box, marked ~ */
			lv_area_t a = t->area, scr = {0, 0, W - 1, H - 1};
			held = NULL, held_d = LONG_MAX;
			if (lv_area_intersect(&a, &a, &scr)) {
				lv_obj_t *s2[] = {lv_screen_active(), lv_layer_top()};
				for (int i = 0; i < 2; i++)
					for (uint32_t k = 0; k < lv_obj_get_child_count(s2[i]); k++) holder(lv_obj_get_child(s2[i], k), &a, 1);
			}
			d[0] = '~';
			if (held) describe(held, d + 1, sizeof d - 1);
			else snprintf(d + 1, sizeof d - 1, "(no object holds it)");
		}
		int k = 0;
		while (k < ntks && strcmp(tks[k].who, d)) k++;
		if (k == ntks && ntks < 64) tks[ntks] = (inv_t){0}, snprintf(tks[ntks++].who, sizeof tks[0].who, "%s", d);
		if (k < ntks) tks[k].hits++, tks[k].px += lv_area_get_size(&t->area);
	}
	if (t->type != LV_DRAW_TASK_TYPE_LAYER) return 0;
	BF.layers++, BF.layer_px += lv_area_get_size(&t->area);
	if (!counting) return 0;
	char d[120] = "(unknown)";
	for (int i = nlay - 1; i >= 0; i--)
		if (lv_area_is_on(&lay_obj[i]->coords, &t->area)) { describe(lay_obj[i], d, sizeof d); break; }
	int k = 0;
	while (k < nlays && strcmp(lays[k].who, d)) k++;
	if (k == nlays && nlays < 32) lays[nlays] = (inv_t){0}, snprintf(lays[nlays++].who, sizeof lays[0].who, "%s", d);
	if (k < nlays) lays[k].hits++, lays[k].px += lv_area_get_size(&t->area);
	return 0;
}
static int32_t idle_cb(lv_draw_unit_t *u, lv_layer_t *l) { return LV_DRAW_UNIT_IDLE; }

typedef struct {
	char name[48], note[40];
	int frames, drawn;
	double px, px_max, fl, fl_max, tasks[NT], layers, layers_max, layer_px, relayout, relayout_max, objs, ms, ms_max;
} sc_t;
static sc_t sc[64];
static int nsc;
static sc_t *cur;
static FILE *detail;

static void begin(const char *name)
{
	cur = &sc[nsc++];
	memset(cur, 0, sizeof *cur);
	snprintf(cur->name, sizeof cur->name, "%s", name);
	trace_as = cur->name;
	ninv = nlays = ntks = 0;
	counting = true;
}
static int by_hits(const void *a, const void *b) { long d = ((const inv_t *)b)->hits - ((const inv_t *)a)->hits; return d > 0 ? 1 : d < 0 ? -1 : 0; }
static int by_px(const void *a, const void *b) { long d = ((const inv_t *)b)->px - ((const inv_t *)a)->px; return d > 0 ? 1 : d < 0 ? -1 : 0; }
static void end(void)
{
	counting = false;
	qsort(inv, ninv, sizeof inv[0], by_px), qsort(lays, nlays, sizeof lays[0], by_px);
	qsort(tks, ntks, sizeof tks[0], by_hits);
	fprintf(detail, "%s\n", cur->name);
	for (int k = 0; k < ninv && k < 6; k++)
		fprintf(detail, "  inv   %7.0f px/fr %4ld x  %s\n", (double)inv[k].px / (cur->frames ? cur->frames : 1), inv[k].hits, inv[k].who);
	for (int k = 0; k < ntks && k < 5; k++)
		fprintf(detail, "  tasks %7.1f /fr   %8.0f px/fr  %s\n", (double)tks[k].hits / (cur->frames ? cur->frames : 1), (double)tks[k].px / (cur->frames ? cur->frames : 1), tks[k].who);
	for (int k = 0; k < nlays && k < 4; k++)
		fprintf(detail, "  layer %7.0f px/fr %4ld x  %s\n", (double)lays[k].px / (cur->frames ? cur->frames : 1), lays[k].hits, lays[k].who);
	cur = NULL;
}

/* ---- the device's frame: the state handed over, then LVGL's timers (touch read, animations, redraw) ---- */
static lv_indev_t *finger;
static lv_point_t bf_at;
static bool bf_down;
static void bf_read(lv_indev_t *in, lv_indev_data_t *d)
{
	d->point = bf_at;
	d->state = bf_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static void frame(const dash_state_t *s)
{
	memset(&BF, 0, sizeof BF);
	clock_ms += 16;
	double t0 = now_ms();
	if (s) dash_ui_set(s);
	lv_timer_handler();
	BF.ms = now_ms() - t0;
	if (!cur) return;
	if (getenv("BENCH_TRACE") && BF.flush) printf("%s: frame %d: %ld strips, %.0f px, %.2f ms\n", trace_as, cur->frames, (long)BF.flush, (double)BF.px, BF.ms);
	cur->frames++;
	cur->drawn += BF.flush > 0;
	cur->px += BF.px, cur->px_max = fmax(cur->px_max, BF.px);
	cur->fl += BF.flush, cur->fl_max = fmax(cur->fl_max, BF.flush);
	for (int i = 0; i < NT; i++) cur->tasks[i] += BF.tasks[i];
	cur->layers += BF.layers, cur->layers_max = fmax(cur->layers_max, BF.layers), cur->layer_px += BF.layer_px;
	cur->objs = fmax(cur->objs, BF.objs);
	cur->relayout += BF.relayout, cur->relayout_max = fmax(cur->relayout_max, BF.relayout);
	cur->ms += BF.ms, cur->ms_max = fmax(cur->ms_max, BF.ms);
}
static void frames(int n, const dash_state_t *s) { while (n-- > 0) frame(s); }
/* a finger from x0,y0 to x1,y1 over [steps] frames, then lifted */
static void drag(int x0, int y0, int x1, int y1, int steps, const dash_state_t *s)
{
	bf_at = (lv_point_t){x0, y0}, bf_down = true;
	frame(s);
	for (int k = 1; k <= steps; k++) bf_at = (lv_point_t){x0 + (x1 - x0) * k / steps, y0 + (y1 - y0) * k / steps}, frame(s);
	bf_down = false;
	frame(s);
}
static void hold(int x, int y, int ms, const dash_state_t *s)
{
	bf_at = (lv_point_t){x, y}, bf_down = true;
	for (int t = 0; t < ms; t += 16) frame(s);
	bf_down = false;
	frame(s);
}
/* a scrollable page: dragged down and back up slowly, each let settle, then flung both ways */
static void scroll_test(lv_obj_t *pg, const dash_state_t *s)
{
	lv_obj_update_layout(pg);
	lv_area_t c;
	lv_obj_get_coords(pg, &c);
	int x = c.x1 + 2, y0 = c.y1 + (c.y2 - c.y1) / 8, y1 = c.y2 - (c.y2 - c.y1) / 8;
	for (; x < c.x2; x += 8) { /* off sliders and switches: a press there would move them, not the page */
		lv_obj_t *o = lv_indev_search_obj(lv_screen_active(), &(lv_point_t){x, (y0 + y1) / 2});
		if (!o || !(lv_obj_check_type(o, &lv_slider_class) || lv_obj_check_type(o, &lv_switch_class) ||
			    lv_obj_check_type(o, &lv_textarea_class))) break;
	}
	int range = (int)lv_obj_get_scroll_bottom(pg) + (int)lv_obj_get_scroll_y(pg);
	snprintf(cur->note, sizeof cur->note, "scroll range %d px", range);
	drag(x, y1, x, y0, 20, s), frames(40, s);
	drag(x, y0, x, y1, 20, s), frames(40, s);
	drag(x, y1, x, y0, 4, s), frames(60, s);
	drag(x, y0, x, y1, 4, s), frames(60, s);
}
static lv_obj_t *biggest_scroller(lv_obj_t *o, int *best)
{
	lv_obj_t *r = NULL;
	if (lv_obj_is_hidden(o)) return NULL;
	int sb = (int)lv_obj_get_scroll_bottom(o) + (int)lv_obj_get_scroll_y(o);
	if (lv_obj_is_scrollable(o) && sb > *best) *best = sb, r = o;
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
		lv_obj_t *c = biggest_scroller(lv_obj_get_child(o, i), best);
		if (c) r = c;
	}
	return r;
}
static int tap_label(lv_obj_t *o, const char *text) /* (shots.c's) */
{
	if (lv_obj_is_hidden(o)) return 0;
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
		lv_obj_t *c = lv_obj_get_child(o, i);
		if (lv_obj_check_type(c, &lv_label_class) && !strcmp(lv_label_get_text(c), text)) {
			lv_obj_send_event(o, LV_EVENT_SHORT_CLICKED, NULL);
			return 1;
		}
		if (tap_label(c, text)) return 1;
	}
	return 0;
}
static lv_obj_t *find_shown_label(lv_obj_t *o, const char *text)
{
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
		lv_obj_t *c = lv_obj_get_child(o, i), *f;
		if (lv_obj_is_hidden(c)) continue;
		if (lv_obj_check_type(c, &lv_label_class) && !strcmp(lv_label_get_text(c), text)) return c;
		if ((f = find_shown_label(c, text))) return f;
	}
	return NULL;
}
static void scene(const char *name, dash_state_t *s)
{
	for (int i = 0; i < scene_count; i++)
		if (!strcmp(scenes[i].name, name)) scenes[i].fill(s);
}

int main(int argc, char **argv)
{
	const char *json = argc > 1 ? argv[1] : "build/bench/bench.json";
	W = PJ_PANEL_W, H = PJ_PANEL_H;
	lv_init();
	lv_tick_set_cb(tick);
	lv_display_t *d = lv_display_create(W, H);
	lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
	/* the device's strip: LV_LINUX_FBDEV_BUFFER_SIZE rows of the panel's own width (the canvas turned: its height) */
	size_t bs = (size_t)H * 4 * LV_LINUX_FBDEV_BUFFER_SIZE;
	lv_display_set_buffers(d, malloc(bs), NULL, bs, LV_DISPLAY_RENDER_MODE_PARTIAL);
	lv_display_set_flush_cb(d, flush);
	lv_display_add_event_cb(d, on_invalidate, LV_EVENT_INVALIDATE_AREA, NULL);
	lv_display_add_event_cb(d, on_refr_start, LV_EVENT_REFR_START, NULL);
	lv_draw_unit_t *u = lv_draw_create_unit(sizeof(lv_draw_unit_t)); /* counts every task; takes none */
	u->evaluate_cb = eval_cb, u->dispatch_cb = idle_cb, u->name = "bench";
	finger = lv_indev_create();
	lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(finger, bf_read);
	char dpath[600];
	snprintf(dpath, sizeof dpath, "%.*s.txt", (int)(strlen(json) > 5 ? strlen(json) - 5 : strlen(json)), json);
	detail = fopen(dpath, "w");
	if (!detail) detail = stdout;

	dash_ui_init(lv_screen_active());
	names_init();
	/* as main.c's frame_ms(16): LVGL's timers at half the frame */
	lv_timer_set_period(lv_display_get_refr_timer(d), 8);
	lv_timer_set_period(lv_indev_get_read_timer(finger), 8);
	if (lv_anim_get_timer()) lv_timer_set_period(lv_anim_get_timer(), 8);

	dash_settings_t st = {.minor_figures = true, .brightness_pct = 70, .follow_car = true, .car = 4, .wifi_first = true, .net_count = 3,
			      .net = {{"S3XY_OBD", ""}, {"Home WiFi", ""}, {"Phone hotspot", ""}},
			      .tz = "CET-1CEST,M3.5.0,M10.5.0/3", .panda_host = "192.168.4.1", .panda_port = 1338,
			      .unit_miles = -1, .unit_f = -1, .unit_psi = -1, .frames60 = true,
			      .cards = {DASH_CARD_BUTTONS, DASH_CARD_CAR, DASH_CARD_ENERGY, DASH_CARD_G}};
	dash_ui_settings(&st);
	dash_state_t s;

	/* (1) driving, values stepping a little each frame */
	scene("highway-cruise", &s);
	dash_ui_show(DASH_VIEW_DASH);
	frames(30, &s);
	begin("drive-changing");
	for (int k = 0; k < 240; k++) {
		float p = k / 240.0f * 6.2832f;
		s.speed = 108 + 6 * sinf(p);
		s.rear_kw = 40 + 30 * sinf(p * 3), s.front_kw = 10 + 8 * sinf(p * 2);
		s.steer_deg = 8 * sinf(p * 2), s.pedal_pct = 30 + 10 * sinf(p * 3);
		s.g_lat = 0.1f * sinf(p * 2), s.g_long = 0.05f * sinf(p * 3);
		frame(&s);
	}
	end();
	/* (2) the same, nothing changing */
	scene("highway-cruise", &s);
	frames(30, &s);
	begin("drive-static");
	frames(240, &s);
	end();
	/* the city scene (steering lines, turn lamps) still, and Bluetooth-only's dash */
	scene("city-turn", &s), frames(30, &s);
	begin("city-static"), frames(120, &s), end();
	scene("charging", &s), frames(30, &s);
	begin("charging-static"), frames(120, &s), end();

	/* (6) the Settings panel opened and closed, a dialog over the dash, the car panel */
	scene("highway-cruise", &s);
	s.nearby_n = 6; /* the Network page's Nearby list full */
	static const char *const nb[] = {"Cafe guest", "Neighbour 5G", "Office", "DIRECT-printer", "Phone hotspot 2", "Shop free WiFi"};
	for (int k = 0; k < 6; k++) snprintf(s.nearby[k], sizeof s.nearby[k], "%s", nb[k]);
	snprintf(s.wifi_line, sizeof s.wifi_line, "WiFi: live, 48 speed frames/s, 612 frames/s in all, from 192.168.4.1:1338");
	frames(30, &s);
	begin("settings-open");
	dash_ui_settings_tab(DASH_SET_DISPLAY);
	dash_ui_show(DASH_VIEW_SETTINGS);
	frames(30, &s);
	end();
	begin("settings-close");
	dash_ui_show(DASH_VIEW_DASH);
	frames(30, &s);
	end();
	begin("dialog-open-close");
	{
		static const char *const w[] = {"Cancel", "Restore"};
		list_dialog("Restore the default widgets?", 2, w, NULL);
		frames(20, &s);
		overlays_close();
		frames(20, &s);
	}
	end();
	begin("car-panel-open-close");
	dash_ui_show(DASH_VIEW_CAR_PANEL), frames(20, &s);
	dash_ui_show(DASH_VIEW_DASH), frames(20, &s);
	end();
	/* the car panel's list scrolled */
	dash_ui_show(DASH_VIEW_CAR_PANEL), frames(40, &s);
	{
		int best = 0;
		lv_obj_t *l = biggest_scroller(panel, &best);
		begin("car-panel-list-scroll");
		if (l) scroll_test(l, &s);
		else snprintf(cur->note, sizeof cur->note, "no scrollable list");
		end();
	}
	dash_ui_show(DASH_VIEW_DASH), frames(40, &s);

	/* (3) + (4) each Settings page scrolled (the Network page: its saved and Nearby lists) */
	static const char *const tabs[DASH_SET_TABS] = {"display", "layout", "units", "car", "commander", "network", "aa", "system"};
	dash_ui_show(DASH_VIEW_SETTINGS);
	frames(10, &s);
	for (int t = 0; t < DASH_SET_TABS; t++) {
		dash_ui_settings_tab(t);
		frames(10, &s);
		char nm[48];
		snprintf(nm, sizeof nm, "settings-scroll-%s", tabs[t]);
		begin(nm);
		scroll_test(set_page[t], &s);
		end();
	}
	begin("settings-tab-switch");
	for (int t = 0; t < DASH_SET_TABS; t++) dash_ui_settings_tab(t), frames(5, &s);
	end();
	dash_ui_show(DASH_VIEW_DASH), frames(40, &s);

	/* (5) the Bluetooth-only grid: values stepping, still, page swipes, the edit mode's drag */
	scene("bluetooth-only", &s);
	st.grid_mode = DASH_GRID_ALWAYS, st.grid_bg = 5, st.grid[0] = 0; /* the default set: driving, parked, charging, comfort */
	dash_ui_settings(&st);
	frames(60, &s);
	begin("grid-changing");
	for (int k = 0; k < 240; k++) {
		float p = k / 240.0f * 6.2832f;
		s.speed = s.gs[BS_SPEED] = 72 + 6 * sinf(p);
		s.gs[BS_POWER] = 30 + 20 * sinf(p * 3), s.gs[BS_REAR_KW] = 25 + 15 * sinf(p * 3);
		frame(&s);
	}
	end();
	scene("bluetooth-only", &s), frames(30, &s);
	begin("grid-static"), frames(240, &s), end();
	begin("grid-page-swipes");
	for (int k = 0; k < 3; k++) drag(W * 3 / 4, H / 2, W / 4, H / 2, 8, &s), frames(20, &s);
	for (int k = 0; k < 3; k++) drag(W / 4, H / 2, W * 3 / 4, H / 2, 8, &s), frames(20, &s);
	snprintf(cur->note, sizeof cur->note, "page %d of %d at the end", grid_at + 1, grid_pages);
	end();
	s.gs[BS_SPEED] = 0, s.speed = 0; /* parked: the edit mode */
	frames(60, &s);
	lv_obj_t *sp = find_shown_label(dash_ui_grid(), "km/h");
	lv_area_t a = {0};
	if (sp) lv_obj_get_coords(lv_obj_get_parent(sp), &a);
	int sx = (a.x1 + a.x2) / 2, sy = (a.y1 + a.y2) / 2;
	begin("grid-edit-enter");
	hold(sx, sy, 900, &s), frames(20, &s);
	snprintf(cur->note, sizeof cur->note, "%s", find_shown_label(lv_layer_top(), "Done") ? "edit mode on" : "NO edit mode");
	end();
	begin("grid-edit-drag");
	bf_at = (lv_point_t){sx, sy}, bf_down = true;
	frame(&s);
	for (int k = 1; k <= 40; k++) bf_at.x = sx + (W / 2 - sx) * k / 40, bf_at.y = sy + (H / 4) * k / 40, frame(&s);
	for (int k = 1; k <= 40; k++) bf_at.x = W / 2 - (W / 2 - sx) * k / 40, bf_at.y = sy + (H / 4) * (40 - k) / 40, frame(&s);
	bf_down = false;
	frames(30, &s);
	end();
	{ /* the edit mode's picker with a long list (every car button), scrolled: what lies under its panel must not draw */
		static const char *words[200];
		int n = 0;
		for (int k = 0; k < cmdr_car_act_count && n < 200; k++) pick_ic[n] = car_act_icon[k], words[n++] = cmdr_car_acts[k].name;
		memcpy(pick_words, words, sizeof words);
		grid_picker("Buttons", n, pick_words, NULL);
		frames(20, &s);
		int best = 0;
		lv_obj_t *body = gp_scrim ? biggest_scroller(gp_scrim, &best) : NULL;
		begin("grid-picker-scroll");
		if (body) scroll_test(body, &s);
		else snprintf(cur->note, sizeof cur->note, "NO picker");
		end();
		overlays_close(), frames(20, &s);
	}
	begin("grid-edit-done");
	tap_label(lv_layer_top(), "Done"), frames(30, &s);
	end();
	/* the Settings opened from the grid, and closed: the grid stays behind the dialog */
	begin("grid-settings-open");
	dash_ui_show(DASH_VIEW_SETTINGS), frames(30, &s);
	end();
	begin("grid-settings-close");
	dash_ui_show(DASH_VIEW_DASH), frames(30, &s);
	end();
	if (!sp) printf("note: no speedometer card found on the grid: the edit scenarios pressed at 0,0\n");

	/* a reference: the whole canvas redrawn (the grid), on this host; and proof the strips were really drawn */
	lv_obj_invalidate(lv_screen_active());
	frame(&s);
	long lit = 0;
	for (size_t i = 0; i < bs; i += 4) lit += ((uint32_t *)lv_display_get_buf_active(d)->data)[i / 4] != 0;
	printf("whole-canvas redraw on this host: %.2f ms in %ld strips (last strip: %ld of %zu pixels drawn non-black)\n\n", BF.ms, BF.flush, lit, bs / 4);
	/* ---- the table, and the JSON ---- */
	static const int show_t[] = {1, 2, 3, 5, 6, 9, 8, 11};
	printf("%-28s %6s %5s %10s %6s %10s %6s %6s %5s", "scenario (16 ms frames)", "frames", "drawn", "avg px/fr", "avg %", "max px",
	       "max %", "strips", "max");
	for (size_t i = 0; i < sizeof show_t / sizeof show_t[0]; i++) printf(" %6s", tname[show_t[i]]);
	printf(" %6s %5s %8s %5s %5s %7s %7s  %s\n", "layers", "max", "layer kpx", "relay", "objs", "ms avg", "ms max", "note");
	FILE *j = fopen(json, "w");
	if (j) fprintf(j, "{\"canvas\":[%d,%d],\"strip_bytes\":%zu,\"scenarios\":[\n", W, H, bs);
	for (int i = 0; i < nsc; i++) {
		sc_t *c = &sc[i];
		double n = c->frames ? c->frames : 1, area = (double)W * H;
		printf("%-28s %6d %5d %10.0f %6.2f %10.0f %6.1f %6.2f %5.0f", c->name, c->frames, c->drawn, c->px / n, 100 * c->px / n / area,
		       c->px_max, 100 * c->px_max / area, c->fl / n, c->fl_max);
		for (size_t k = 0; k < sizeof show_t / sizeof show_t[0]; k++) printf(" %6.1f", c->tasks[show_t[k]] / n);
		printf(" %6.2f %5.0f %8.1f %5.1f %5.0f %7.2f %7.2f  %s\n", c->layers / n, c->layers_max, c->layer_px / n / 1000, c->relayout / n, c->objs,
		       c->ms / n, c->ms_max, c->note);
		if (!j) continue;
		fprintf(j, " {\"name\":\"%s\",\"frames\":%d,\"drawn\":%d,\"px_avg\":%.0f,\"px_max\":%.0f,\"pct_avg\":%.3f,\"pct_max\":%.2f,"
			   "\"strips_avg\":%.2f,\"strips_max\":%.0f,\"tasks_avg\":{", c->name, c->frames, c->drawn, c->px / n, c->px_max,
			100 * c->px / n / area, 100 * c->px_max / area, c->fl / n, c->fl_max);
		for (int k = 1; k < NT; k++) fprintf(j, "%s\"%s\":%.2f", k > 1 ? "," : "", tname[k], c->tasks[k] / n);
		fprintf(j, "},\"layers_avg\":%.2f,\"layers_max\":%.0f,\"layer_px_avg\":%.0f,\"relayout_avg\":%.2f,\"relayout_max\":%.0f,"
			   "\"objs\":%.0f,\"host_ms_avg\":%.3f,\"host_ms_max\":%.3f,\"note\":\"%s\"}%s\n", c->layers / n, c->layers_max, c->layer_px / n,
			c->relayout / n, c->relayout_max, c->objs, c->ms / n, c->ms_max, c->note, i + 1 < nsc ? "," : "");
	}
	if (j) fprintf(j, "]}\n"), fclose(j);
	printf("(tasks per frame; layer kpx: layer pixels per frame; relay: objects laid out again per frame; objs: shown objects in the tree, each strip a walk over them; ms: the host's)\n");
	printf("json: %s   invalidators and layers per scenario: %s\n", json, detail == stdout ? "above" : dpath);
	if (detail != stdout) fclose(detail);
	return 0;
}
