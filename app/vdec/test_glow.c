// SPDX-License-Identifier: MIT
// test_glow: spike-vdec's edge glows against what the framebuffer should hold, worked out apart from its code: random
// steps (a glow named, changed or taken away on either side, in the old two-field form too; a picture shown; one
// refused; a still picture's turn; the UI painting its own pixels beside the picture again, a gap's among them; the
// picture away and back through show_next, the UI painting all of it meanwhile, some of it or nothing, a glow changing
// meanwhile) over a stand-in framebuffer, for the Dash's regions (the split's, CarPlay's four columns further in, a
// grid widget's at either end) unscaled and scaled. After each look of the decoder's the whole framebuffer is the last
// picture with each glow asked for blended over it, and over the UI's pixels of a gap as they are now, the UI's other
// pixels as it painted them.
// The F133's regions when built for RISC-V (run under qemu-riscv64). -ffp-contract=off: a compiler that fuses a
// multiply and an add (ARM64's, RISC-V's) rounds a strength one apart between the code's sum and this file's.
//   cc -O2 -Wall -ffp-contract=off -fsanitize=address,undefined -o /tmp/test_glow app/vdec/test_glow.c -lpthread &&
//   ASAN_OPTIONS=detect_leaks=0 /tmp/test_glow
#define PJ_GLOW "/tmp/wattline-test-glow-l"
#define PJ_GLOW_R "/tmp/wattline-test-glow-r"
#define main vdec_main
#include <unistd.h>
static int test_access(const char *p, int m);
#define access test_access   /* show_next asks whether the picture is on screen (PJ_VISIBLE): answered here */
#include "spike-vdec.c"
#undef main
#undef access
static int vis_now = 1;
static int test_access(const char *p, int m) { return strcmp(p, PJ_VISIBLE) ? access(p, m) : vis_now ? 0 : -1; }

static uint8_t *U;         /* the UI's pixels (whole fb) */
static uint8_t *P;         /* the last picture drawn whole, no glow (whole fb incl. UI around) */
static uint8_t *E;         /* expected */
static size_t FBN;
static uint32_t rs = 12345;
static uint32_t rnd(void) { rs = rs * 1103515245 + 12345; return rs >> 8; }

typedef struct { int on; unsigned rgb; int w, a, ux, fmt; } gp_t;
static gp_t cur[2];

static void write_glow(int s, gp_t g)
{
	const char *p = s ? PJ_GLOW_R : PJ_GLOW;
	cur[s] = g;
	if (!g.on) { unlink(p); return; }
	FILE *f = fopen(p, "w");
	if (g.fmt == 0) fprintf(f, "%06X %d %d %d\n", g.rgb, g.w, g.a, g.ux);
	else fprintf(f, "%06X %d\n", g.rgb, g.w);
	fclose(f);
}

#if VDEC_F133
#define RY rgn_y
#else
#define RY 0
#endif
/* framebuffer address of canvas column c, canvas row y */
static size_t at(int c, int y) { return (size_t)c * fb_line + (size_t)(cv_h - 1 - y) * 4; }

static void expect(void)
{
	memcpy(E, P, FBN);
	for (int s = 0; s < 2; s++) {
		gp_t g = cur[s];
		if (!g.on) continue;
		int a = g.fmt ? 0 : g.a, ux = g.fmt ? -1 : g.ux;
		if (g.w <= 0 || g.w > 512 || a < 0 || a > 512) continue;
		int d0 = s ? cv_w - rgn_x - rgn_w : rgn_x;
		int gap = ux >= 0 && ux < d0 && d0 - ux <= 16 ? d0 - ux : 0;
		int cap = rgn_w / 2 & ~15;
		/* does the glow reach the picture at all (the code's nr > 0): any strength > 0 at dist >= d0 in the picture rows */
		int any = a + g.w - a * (2 * RY + 1) / (2 * cv_h) - d0 > 0;   /* the code's own rule (nr > 0) */
		if (!any) continue;
		int b = g.rgb & 255, gg = g.rgb >> 8 & 255, r = g.rgb >> 16 & 255;
		for (int dist = d0 - gap; dist < d0 + cap; dist++) {
			int c = s ? cv_w - 1 - dist : dist;
			for (int y = RY; y < RY + rgn_h; y++) {
				float edge = a * (1 - (y + 0.5f) / cv_h);
				float t = (dist + 0.5f - edge) / g.w;
				int al = (uint8_t)(t <= 0 ? 192 : t >= 1 ? 0 : 192 * (1 - t) + 0.5f), na = 256 - al;
				if (!al) continue;
				uint8_t *d = E + at(c, y);
				d[0] = (uint8_t)((d[0] * na + b * al) >> 8), d[1] = (uint8_t)((d[1] * na + gg * al) >> 8), d[2] = (uint8_t)((d[2] * na + r * al) >> 8);
			}
		}
	}
}

static int fails;
static void check(const char *what, int step)
{
	expect();
	if (memcmp(fb_mem, E, FBN)) {
		size_t q = 0; while (fb_mem[q] == E[q]) q++;
		int c = (int)(q / fb_line), y = cv_h - 1 - (int)(q % fb_line) / 4;
		int ndiff = 0; for (size_t k = 0; k < FBN; k++) ndiff += fb_mem[k] != E[k];
		printf("FAIL step %d after %s: first diff canvas col %d row %d (got %d want %d, P %d) ndiff=%d; L on=%d R on=%d\n", step, what, c, y,
		       fb_mem[q], E[q], P[q], ndiff, cur[0].on, cur[1].on);
		fails++;
		memcpy(fb_mem, E, FBN);   /* resync: keep going (keep buffers may still be stale) */
	}
}

static uint8_t *pic; static int PST, PAH;
static dec_t D;
static void new_picture(void)
{
	for (int q = 0; q < PST * PAH * 3 / 2; q++) pic[q] = (uint8_t)rnd();
}
/* the whole picture, no glow, as fb_show draws it: into P (from U) */
static void draw_ref(void)
{
	uint8_t *save = fb_mem, *saverg = fb_rgn;
	memcpy(P, fb_mem, FBN);
	/* the UI outside the picture as it is now in the real fb (minus our gap blends): use U */
	memcpy(P, U, FBN);
	fb_rgn = P + (fb_rgn - fb_mem); fb_mem = P;
	int fd = fb_fd; fb_fd = -1;   /* no glow_sync */
	D.last_ci = 0; int sh = D.shown; fb_show(&D); D.shown = sh;
	fb_fd = fd; fb_mem = save; fb_rgn = saverg;
}

static gp_t rand_glow(int s)
{
	gp_t g = {0};
	g.on = rnd() % 3 != 0;
	g.rgb = rnd() & 0xFFFFFF;
	if (rnd() % 2) g.rgb = s ? 0xE23D3D : 0x3DDC97;
	int ws[] = {88, 105, 1, 16, 70, 200, 512};
	g.w = ws[rnd() % 7];
	int as[] = {0, 115, 0, 300};
	g.a = as[rnd() % 4];
	int d0 = s ? cv_w - rgn_x - rgn_w : rgn_x;
	int uxs[] = {-1, d0, d0 - 1, d0 - 4, d0 - 16, d0 - 17, d0 + 3, 0};
	g.ux = uxs[rnd() % 8];
	g.fmt = rnd() % 8 == 0;
	return g;
}

static void run(int x, int y, int w, int h, int scaled, int steps)
{
	(void)y; (void)h;
	rgn_x = x, rgn_w = w;
#if VDEC_F133
	rgn_y = y, rgn_h = h;
#endif
	memset(glow, 0, sizeof glow);
	fb_line = (long)cv_h * 4;
	FBN = (size_t)cv_w * fb_line;
	fb_mem = malloc(FBN); U = malloc(FBN); P = malloc(FBN); E = malloc(FBN);
	fb_rgn = fb_mem + (size_t)rgn_x * fb_line + (size_t)(cv_h - RY - rgn_h) * 4;
	fb_fd = 99;
	for (size_t q = 0; q < FBN; q++) U[q] = (uint8_t)rnd();
	memcpy(fb_mem, U, FBN);
	if (scaled) { crop_w = 800 & ~3; crop_h = 452; } else { crop_w = rgn_w + 64; crop_h = rgn_h + 16; }
	crop_x = crop_y = 0;
	PST = (crop_w + 63) & ~63; PAH = (crop_h + 15) & ~15;
	pic = malloc((size_t)PST * PAH * 3 / 2);
	free(fb_scaled); fb_scaled = malloc((size_t)rgn_w * rgn_h * 3 / 2);
	memset(&D, 0, sizeof D);
	D.stride = PST, D.ah = PAH, D.cached = 1, D.ncap = 1, D.cap[0].p = pic, D.last_ci = -1;
	write_glow(0, (gp_t){0}); write_glow(1, (gp_t){0});
	int shown = 0, vis = 1;
	for (int st = 0; st < steps; st++) {
		int op = rnd() % 12;
		if (op < 3) write_glow(rnd() % 2, rand_glow(rnd() % 2 ? 0 : 1));
		else if (op < 6 && vis) { new_picture(); draw_ref(); D.last_ci = 0; fb_show(&D); shown = 1; check("fb_show", st); }
		else if (op == 8 && vis && shown) {   /* a picture fb_show refuses (out of its bounds): the glows as they were */
			int ah0 = D.ah; D.ah = 2; D.last_ci = 0; int sh0 = D.shown; fb_show(&D); D.ah = ah0;
			if (D.shown != sh0) printf("FAIL step %d: a picture out of its bounds was drawn\n", st), fails++;
			glow_sync(0); check("refused fb_show + glow_sync(0)", st);
		}
		else if (op < 9 && vis && shown) { glow_sync(0); check("glow_sync(0)", st); }
		else if (op == 9) {   /* the picture away and back, as the stream's loop sees it (show_next): the UI paints all of
		                       * the screen meanwhile, or (one time in three) nothing: nothing is then blended twice */
			double last = 0, reshow = 0; int v = 1;
			vis_now = 0, D.pend[0] = 0, D.npend = 1;
			show_next(&D, &last, &v, &reshow);
			if (v || D.npend) printf("FAIL step %d: a picture kept waiting while off the screen\n", st), fails++;
			if (rnd() % 3) {
				for (size_t q = 0; q < FBN; q++) U[q] = (uint8_t)rnd();
				memcpy(fb_mem, U, FBN);
			}
			if (rnd() % 2) write_glow(rnd() % 2, rand_glow(rnd() % 2 ? 0 : 1));   /* a glow comes, changes or goes meanwhile */
			if (rnd() % 3 == 0) {   /* and the UI paints only some of the pixels beside the picture */
				int s = rnd() % 2, d0 = s ? cv_w - rgn_x - rgn_w : rgn_x;
				for (int dist = d0 - 8 < 0 ? 0 : d0 - 8; dist < d0; dist += 2)
					for (int y = 0; y < cv_h; y += 3) {
						size_t q = at(s ? cv_w - 1 - dist : dist, y);
						for (int k = 0; k < 4; k++) U[q + k] = fb_mem[q + k] = (uint8_t)rnd();
					}
			}
			vis_now = 1;
			if (shown) {
				if (rnd() % 2) new_picture();
				draw_ref(); D.pend[0] = 0, D.npend = 1, last = 0;
				show_next(&D, &last, &v, &reshow); check("away and back", st);
			}
		}
		else if (op >= 10) {   /* the UI paints some of its pixels beside the picture again: checked at the decoder's next look
		                        * (now, half the time; else whatever comes next: a picture, another glow) */
			int s = rnd() % 2, d0 = s ? cv_w - rgn_x - rgn_w : rgn_x, n = 1 + rnd() % 20;
			int y0 = rnd() % cv_h, y1 = y0 + 1 + rnd() % (cv_h - y0);
			if (rnd() % 2) y0 = 0, y1 = cv_h;
			for (int dist = d0 - n < 0 ? 0 : d0 - n; dist < d0; dist++)
				for (int y = y0; y < y1; y++) {
					size_t q = at(s ? cv_w - 1 - dist : dist, y);
					for (int k = 0; k < 4; k++) U[q + k] = P[q + k] = fb_mem[q + k] = (uint8_t)rnd();
				}
			if (shown && rnd() % 2) { glow_sync(0); check("the UI's paint beside the picture + glow_sync(0)", st); }
		}
	}
	/* glows off at the end: everything back */
	write_glow(0, (gp_t){0}); write_glow(1, (gp_t){0});
	if (shown) { glow_sync(0); check("final off", -1); }
	free(fb_mem); free(U); free(P); free(E); free(pic);
}

int main(int argc, char **argv)
{
	int steps = argc > 1 ? atoi(argv[1]) : 150;
#if VDEC_F133
	cv_w = 1920, cv_h = 720;
	int R[][4] = {{0, 180, 960, 540}, {960, 0, 960, 720}, {100, 100, 800, 400}, {4, 0, 1916 & ~3, 720}, {1280, 0, 640, 720}};
#else
	cv_w = 1920, cv_h = 480;
	int R[][4] = {{120, 0, 1160, 480}, {124, 0, 1152, 480}, {1280, 0, 640, 480}, {4, 0, 640, 480}, {0, 0, 1920, 480}, {16, 0, 1902, 480}};
#endif
	for (size_t k = 0; k < sizeof R / sizeof R[0]; k++)
		for (int scaled = 0; scaled < 2; scaled++) {
			int f0 = fails;
			run(R[k][0], R[k][1], R[k][2], R[k][3], scaled, steps);
			printf("region %d %d %d %d %s: %d fails\n", R[k][0], R[k][1], R[k][2], R[k][3], scaled ? "scaled" : "unscaled", fails - f0);
		}
	unlink(PJ_GLOW), unlink(PJ_GLOW_R);
	printf(fails ? "test_glow: %d steps FAILED\n" : "test_glow: every step's framebuffer as expected\n", fails);
	return fails != 0;
}
