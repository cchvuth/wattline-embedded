// SPDX-License-Identifier: MIT
// spike-vdec: R4 hardware spike. H.264 decode on the video engine through the V4L2 stateless (request) API
// (cedrus), with frame rate, CPU use and a bit-exact check against a software decode made at build time;
// plus a CPU estimate of the projection's rotate (NV12 1280x480 -> the portrait panel's BGRA, 90 degrees).
//
// Not a general decoder (Phase 1 needs one): one slice per picture, I and P only (no B), frames only, no
// weighted prediction, no scaling matrices, POC types 0 and 2. Long-term references, their MMCOs (all but 5) and
// list modifications are in (some phones' encoders use them for error resilience). The spike clips are encoded to
// fit (br-r4.sh). Anything else is refused with a message, never decoded wrongly.
//
//   spike-vdec                   every /usr/share/spike/*.h264: timed decode, verify, then the rotate estimate
//   spike-vdec FILE.h264 ...     the same for these clips (FILE.crc next to it: per-frame CRC-32 reference)
//   spike-vdec --info            the V4L2 video/media devices, their formats (stands in for v4l2-ctl/media-ctl)
//   spike-vdec --parse FILE      parse only (no device): per-slice header facts; runs on a build host too
//   spike-vdec --rotate          the show path's rotate, checked against the plain C and timed (malloc'd memory)
//   spike-vdec --fb [FILE]       decode a clip straight to /dev/fb0 (the panel's projection region), looping
//   spike-vdec --fb-stream [--region X W]
//                                decode a live Annex-B H.264 stream from stdin to the panel (the AA video sink). With
//                                --region, the frame's middle W x H window is shown unscaled at landscape X, Y (X W:
//                                Y 0 and H 480, the Dash's full height) (a smaller frame: its middle window of that
//                                shape, scaled up to fill it) (the AA receiver asks the phone for a frame whose margins
//                                leave exactly that window).
// The F133 screen's build also takes:
//   spike-vdec --stream-test     decode an Annex-B stream from stdin as --fb-stream does, shown nowhere (/dev/fb0 never
//                                opened): the engine's rate in the live path's memory (a 1 MB buffer, no clip in RAM)
//   (any mode) --region X W | --region X Y W H
//                                the projection region, after any mode (the clip modes time the rotate of its window)
//
// One source for two screens, told apart by the build's architecture (VDEC_F133, below):
//  - the S3XY Dash (T113-S4: two Cortex-A7 cores with NEON): the panel is 480x1920 portrait, shown as a 1920x480
//    landscape canvas; the show path is rotate_neon. A build for any other architecture (a build host's, for --parse)
//    is this one too.
//  - the F133 screen (SRNUBI T313D, the RISC-V build): one C906 core, no NEON (its vector unit is not relied on); the
//    panel is 720x1920 portrait, shown as a 1920x720 landscape canvas turned 270 degrees as the dash's LVGL does:
//    landscape (x, y) is panel (719 - y, x). Its picture is --region 0 180 960 540; the show path there is
//    rotate_lanes (plain C). Also one input buffer (its CMA is small), the two bands in turn (one core), --stream-test.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/media.h>
#include <linux/videodev2.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

/* the F133 screen's build (a RISC-V target, as above): its differences are under #if VDEC_F133, the rest is shared */
#if defined(__riscv)
#define VDEC_F133 1
#else
#define VDEC_F133 0
#endif

#define die(...) do { fprintf(stderr, "spike-vdec: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)

/* ---- bit reader over the RBSP (emulation prevention bytes removed) ---- */
typedef struct { const uint8_t *p; size_t n, pos; } br_t;
static unsigned u(br_t *b, int k)
{
	unsigned v = 0;
	while (k--) {
		v <<= 1;
		if (b->pos < b->n * 8) v |= (b->p[b->pos >> 3] >> (7 - (b->pos & 7))) & 1;
		b->pos++;
	}
	return v;
}
static unsigned ue(br_t *b)
{
	int z = 0;
	while (!u(b, 1)) if (++z > 31) die("bad exp-Golomb code");
	return ((1u << z) - 1) + u(b, z);
}
static int se(br_t *b) { unsigned k = ue(b); return k & 1 ? (int)((k + 1) / 2) : -(int)(k / 2); }
static int more_rbsp_data(br_t *b)
{
	size_t last = b->n * 8;
	while (last > 0 && !((b->p[(last - 1) >> 3] >> (7 - ((last - 1) & 7))) & 1)) last--;
	return b->pos + 1 < last;	/* the last 1 is the stop bit */
}
static size_t unescape(const uint8_t *s, size_t n, uint8_t *d, size_t max)
{
	size_t o = 0, z = 0;
	for (size_t i = 0; i < n && o < max; i++) {
		if (z >= 2 && s[i] == 3) { z = 0; continue; }
		z = s[i] ? 0 : z + 1;
		d[o++] = s[i];
	}
	return o;
}

/* ---- parameter sets and slice headers ---- */
static struct v4l2_ctrl_h264_sps sps;
static struct v4l2_ctrl_h264_pps pps;
static int have_sps, have_pps, crop_w, crop_h, crop_x, crop_y;

/* YUV -> RGB in 8.8 fixed point, R = cy (Y - oy) + crv V', G = cy (Y - oy) - cgu U' - cgv V', B = cy (Y - oy) + cbu U':
 * as the SPS's VUI says (limited range and BT.601 when it says nothing; some phones send full-range BT.601) */
static int cy = 298, oy = 16, crv = 409, cgu = 100, cgv = 208, cbu = 516;
static void yuv_coef(int full, int bt709)
{
	static const int k[4][6] = {
		{ 298, 16, 409, 100, 208, 516 },	/* BT.601, limited */
		{ 256,  0, 359,  88, 183, 454 },	/* BT.601, full */
		{ 298, 16, 459,  55, 136, 541 },	/* BT.709, limited */
		{ 256,  0, 403,  48, 120, 475 },	/* BT.709, full */
	};
	const int *c = k[2 * !!bt709 + !!full];
	cy = c[0], oy = c[1], crv = c[2], cgu = c[3], cgv = c[4], cbu = c[5];
}

static void parse_sps(br_t *b)
{
	memset(&sps, 0, sizeof sps);
	sps.profile_idc = u(b, 8); sps.constraint_set_flags = u(b, 8); sps.level_idc = u(b, 8);
	unsigned id = ue(b);	/* each value range-checked before a narrow field holds it (stored, 256 would read as 0) */
	if (id > 31) die("SPS id %u > 31", id);
	sps.seq_parameter_set_id = id;
	sps.chroma_format_idc = 1;
	switch (sps.profile_idc) {
	case 100: case 110: case 122: case 244: case 44: case 83: case 86: case 118: case 128: case 138: case 139: case 134: case 135:
		if (ue(b) != 1) die("only 4:2:0");	/* (chroma_format_idc 1 as set above) */
		if (ue(b) || ue(b)) die("only 8-bit");	/* bit_depth_luma_minus8, bit_depth_chroma_minus8 (left 0) */
		if (u(b, 1)) die("lossless coding (transform bypass): not in this spike decoder");   /* cedrus never sets it */
		if (u(b, 1)) die("SPS scaling matrices: not in this spike decoder");
	}
	/* The stream comes from the phone (or whoever reached the AA socket): every value is checked against the
	 * H.264 limits and our buffers before it is used, and a bad one ends the decoder (aa then ends the session). */
	unsigned v;
	if ((v = ue(b)) > 12) die("SPS log2_max_frame_num_minus4 %u > 12", v);
	sps.log2_max_frame_num_minus4 = v;
	if ((v = ue(b)) > 2) die("SPS pic_order_cnt_type %u", v);
	sps.pic_order_cnt_type = v;
	if (sps.pic_order_cnt_type == 0) {
		if ((v = ue(b)) > 12) die("SPS log2_max_pic_order_cnt_lsb_minus4 %u > 12", v);
		sps.log2_max_pic_order_cnt_lsb_minus4 = v;
	} else if (sps.pic_order_cnt_type == 1) die("POC type 1: not in this spike decoder");
	else if (sps.pic_order_cnt_type != 2) die("SPS pic_order_cnt_type %u", sps.pic_order_cnt_type);
	if ((v = ue(b)) > 16) die("SPS max_num_ref_frames %u > 16", v);   /* refs[] and the DPB hold 16 */
	sps.max_num_ref_frames = v;
	if (u(b, 1)) sps.flags |= V4L2_H264_SPS_FLAG_GAPS_IN_FRAME_NUM_VALUE_ALLOWED;
	unsigned wm = ue(b), hm = ue(b);
	if (wm >= 1920 / 16 || hm >= 1088 / 16) die("SPS %ux%u macroblocks: larger than 1920x1088", wm + 1, hm + 1);
	sps.pic_width_in_mbs_minus1 = wm; sps.pic_height_in_map_units_minus1 = hm;
	if (!u(b, 1)) die("interlaced: not in this spike decoder");
	sps.flags |= V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY;
	if (u(b, 1)) sps.flags |= V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE;
	unsigned cl = 0, cr = 0, ct = 0, cb = 0, fw = 16 * (wm + 1), fh = 16 * (hm + 1);
	if (u(b, 1)) { cl = ue(b); cr = ue(b); ct = ue(b); cb = ue(b); }
	/* each offset alone below the frame first (no overflow in the sum), then the window non-empty */
	if (cl >= fw || cr >= fw || ct >= fh || cb >= fh || 2 * (cl + cr) >= fw || 2 * (ct + cb) >= fh) die("SPS crop outside the frame");
	crop_x = (int)(2 * cl); crop_y = (int)(2 * ct);
	crop_w = (int)(fw - 2 * (cl + cr)); crop_h = (int)(fh - 2 * (ct + cb));
	int full = 0, bt709 = 0;
	if (u(b, 1)) {	/* vui_parameters_present_flag: read up to the video signal type */
		if (u(b, 1) && u(b, 8) == 255) u(b, 16), u(b, 16);	/* aspect_ratio_idc, Extended_SAR's width and height */
		if (u(b, 1)) u(b, 1);					/* overscan_appropriate_flag */
		if (u(b, 1)) {						/* video_signal_type_present_flag */
			u(b, 3); full = u(b, 1);			/* video_format, video_full_range_flag */
			if (u(b, 1)) { u(b, 8); u(b, 8); bt709 = u(b, 8) == 1; }	/* primaries, transfer, matrix_coefficients */
		}
	}
	yuv_coef(full, bt709);
	have_sps = 1;
}

static void parse_pps(br_t *b)
{
	memset(&pps, 0, sizeof pps);
	unsigned pid = ue(b), sid = ue(b), v, l0, l1;	/* range-checked before the narrow fields hold them */
	if (pid > 255 || sid > 31) die("PPS id %u / SPS id %u out of range", pid, sid);
	pps.pic_parameter_set_id = pid; pps.seq_parameter_set_id = sid;
	if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE;
	if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_BOTTOM_FIELD_PIC_ORDER_IN_FRAME_PRESENT;
	if ((v = ue(b))) die("slice groups: not in this spike decoder");
	l0 = ue(b); l1 = ue(b);
	if (l0 > 31 || l1 > 31) die("PPS num_ref_idx > 32");
	pps.num_ref_idx_l0_default_active_minus1 = l0; pps.num_ref_idx_l1_default_active_minus1 = l1;
	if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_WEIGHTED_PRED;
	if ((pps.weighted_bipred_idc = u(b, 2)) > 2) die("PPS weighted_bipred_idc 3");
	int qp = se(b), qs = se(b), cq = se(b);	/* the spec's ranges, checked before the narrow fields hold them */
	if (qp < -26 || qp > 25 || qs < -26 || qs > 25 || cq < -12 || cq > 12) die("PPS QP %d / %d / %d out of range", qp, qs, cq);
	pps.pic_init_qp_minus26 = qp; pps.pic_init_qs_minus26 = qs; pps.chroma_qp_index_offset = cq;
	if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT;
	if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_CONSTRAINED_INTRA_PRED;
	if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT;
	pps.second_chroma_qp_index_offset = pps.chroma_qp_index_offset;
	if (more_rbsp_data(b)) {
		if (u(b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_TRANSFORM_8X8_MODE;
		if (u(b, 1)) die("PPS scaling matrices: not in this spike decoder");
		if ((cq = se(b)) < -12 || cq > 12) die("PPS second_chroma_qp_index_offset %d out of range", cq);
		pps.second_chroma_qp_index_offset = cq;
	}
	have_pps = 1;
}

typedef struct {
	struct v4l2_ctrl_h264_slice_params sl;
	struct v4l2_ctrl_h264_decode_params dp;
	int idr, ref, redundant;	/* redundant: a copy (redundant_pic_cnt > 0), skipped */
	int lt;				/* an IDR's long_term_reference_flag */
	int adaptive, nmmco;		/* adaptive_ref_pic_marking_mode_flag and its operations (5 is refused) */
	struct { unsigned op, a, c; } mmco[32];	/* a: difference_of_pic_nums_minus1, long_term_pic_num or
						 * max_long_term_frame_idx_plus1; c: long_term_frame_idx */
	int nmod;			/* ref_pic_list_modification, list 0 */
	struct { unsigned idc, v; } mod[33];	/* v: abs_diff_pic_num_minus1 (idc 0, 1) or long_term_pic_num (2) */
} pic_t;

static void parse_slice(br_t *b, int nal_type, int ref_idc, pic_t *p)
{
	memset(p, 0, sizeof *p);
	p->idr = nal_type == 5; p->ref = ref_idc != 0;
	if (p->idr && !p->ref) die("an IDR with nal_ref_idc 0");
	b->pos = 8;	/* header_bit_size counts from the NAL header byte (the buffer starts there: START_CODE_NONE) */
	if ((p->sl.first_mb_in_slice = ue(b))) die("several slices per picture: not in this spike decoder");
	unsigned t = ue(b);
	if (t > 9) die("slice_type %u", t);
	t %= 5;
	if (t != V4L2_H264_SLICE_TYPE_P && t != V4L2_H264_SLICE_TYPE_I) die("slice type %u: only I and P here", t);
	p->sl.slice_type = t;
	if (ue(b) != pps.pic_parameter_set_id) die("a second PPS: not in this spike decoder");
	if (pps.seq_parameter_set_id != sps.seq_parameter_set_id) die("the PPS names SPS %u, the stream's is %u: not in this spike decoder",
		pps.seq_parameter_set_id, sps.seq_parameter_set_id);
	p->dp.frame_num = u(b, sps.log2_max_frame_num_minus4 + 4);
	if (p->idr) { unsigned id = ue(b); if (id > 65535) die("idr_pic_id %u > 65535", id); p->dp.idr_pic_id = id; }
	size_t poc0 = b->pos;
	if (sps.pic_order_cnt_type == 0) {
		p->dp.pic_order_cnt_lsb = u(b, sps.log2_max_pic_order_cnt_lsb_minus4 + 4);
		if (pps.flags & V4L2_H264_PPS_FLAG_BOTTOM_FIELD_PIC_ORDER_IN_FRAME_PRESENT) p->dp.delta_pic_order_cnt_bottom = se(b);
	}
	p->dp.pic_order_cnt_bit_size = b->pos - poc0;
	if ((pps.flags & V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT) && ue(b)) {	/* a redundant copy: the primary picture */
		p->redundant = 1; return;	/* never goes missing over TCP, so the copy is skipped, as the spec allows */
	}
	p->sl.num_ref_idx_l0_active_minus1 = pps.num_ref_idx_l0_default_active_minus1;
	if (t == V4L2_H264_SLICE_TYPE_P) {
		if (u(b, 1)) { unsigned n = ue(b); if (n > 31) die("slice num_ref_idx > 32"); p->sl.num_ref_idx_l0_active_minus1 = n; }
		if (p->sl.num_ref_idx_l0_active_minus1 > 15) die("slice num_ref_idx %u > 16: frames take 16 at most", p->sl.num_ref_idx_l0_active_minus1 + 1);
		if (u(b, 1)) for (;;) {	/* ref_pic_list_modification_flag_l0: at most one per active reference */
			unsigned idc = ue(b);
			if (idc == 3) break;
			if (idc > 2) die("modification_of_pic_nums_idc %u", idc);
			if (p->nmod > (int)p->sl.num_ref_idx_l0_active_minus1) die("more list modifications than references");
			unsigned v = ue(b);	/* abs_diff_pic_num_minus1 < MaxPicNum; a frame's LongTermPicNum <= 15 */
			if (idc < 2 ? v >= 1u << (sps.log2_max_frame_num_minus4 + 4) : v > 15) die("list modification %u: %u out of range", idc, v);
			p->mod[p->nmod].idc = idc, p->mod[p->nmod++].v = v;
		}
		if (pps.flags & V4L2_H264_PPS_FLAG_WEIGHTED_PRED) die("weighted prediction: not in this spike decoder");
	}
	if (p->ref) {
		size_t m0 = b->pos;
		if (p->idr) { u(b, 1); p->lt = u(b, 1); }	/* no_output_of_prior_pics_flag, long_term_reference_flag */
		else if ((p->adaptive = u(b, 1))) for (;;) {
			unsigned op = ue(b), a = 0, c = 0;
			if (!op) break;
			if (op == 5) die("MMCO 5: not in this spike decoder");
			if (op > 6) die("MMCO %u", op);
			if (p->nmmco == 32) die("more than 32 MMCOs in a slice");
			if (op != 6) a = ue(b);			/* 1, 3: difference_of_pic_nums_minus1; 2: long_term_pic_num; 4: max + 1 */
			if (op == 3 || op == 6) c = ue(b);	/* long_term_frame_idx */
			if ((op == 1 || op == 3) && a >= 1u << (sps.log2_max_frame_num_minus4 + 4)) die("MMCO %u: difference %u out of range", op, a);
			if ((op == 2 && a > 15) || (op == 4 && a > 16) || c > 15) die("MMCO %u: %u/%u out of range", op, a, c);
			p->mmco[p->nmmco].op = op, p->mmco[p->nmmco].a = a, p->mmco[p->nmmco++].c = c;
		}
		p->dp.dec_ref_pic_marking_bit_size = b->pos - m0;
	}
	if ((pps.flags & V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE) && t != V4L2_H264_SLICE_TYPE_I) {
		unsigned ci = ue(b);
		if (ci > 2) die("cabac_init_idc %u > 2", ci);
		p->sl.cabac_init_idc = ci;
	}
	int qd = se(b);
	/* SliceQPY 0..51; the delta's own bound first, so the sum cannot overflow */
	if (qd < -51 || qd > 51 || 26 + pps.pic_init_qp_minus26 + qd < 0 || 26 + pps.pic_init_qp_minus26 + qd > 51)
		die("slice_qp_delta %d out of range", qd);
	p->sl.slice_qp_delta = qd;
	if (pps.flags & V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT) {
		unsigned dd = ue(b);
		if (dd > 2) die("disable_deblocking_filter_idc %u > 2", dd);
		p->sl.disable_deblocking_filter_idc = dd;
		if (p->sl.disable_deblocking_filter_idc != 1) {
			int al = se(b), be = se(b);
			if (al < -6 || al > 6 || be < -6 || be > 6) die("deblocking offsets %d / %d out of range", al, be);
			p->sl.slice_alpha_c0_offset_div2 = al; p->sl.slice_beta_offset_div2 = be;
		}
	}
	if (b->pos >= b->n * 8) die("slice header runs past the slice's data");	/* the engine would skip bits that are not there */
	p->sl.header_bit_size = b->pos;
	p->dp.nal_ref_idc = ref_idc;
	if (p->idr) p->dp.flags |= V4L2_H264_DECODE_PARAM_FLAG_IDR_PIC;
	if (t == V4L2_H264_SLICE_TYPE_P) p->dp.flags |= V4L2_H264_DECODE_PARAM_FLAG_PFRAME;
}

/* ---- POC and the reference frames: short-term and long-term (8.2.4, 8.2.5; frames only) ---- */
typedef struct { uint64_t ts; int frame_num, poc, cap, lt, ltfi; } ref_t;	/* lt: long-term, at LongTermFrameIdx ltfi */
static ref_t refs[17];	/* up to 16, and the picture just decoded until the list is trimmed */
static int nrefs, max_ltfi = -1, prev_frame_num, frame_num_offset, prev_poc_msb, prev_poc_lsb;	/* max_ltfi -1: none */
static int prev_ref_fn = -1;	/* PrevRefFrameNum; -1 before the stream's first reference picture */

static void gap_frames(int fn);
static int calc_poc(pic_t *p)
{
	int max_fn = 1 << (sps.log2_max_frame_num_minus4 + 4);
	if (p->idr) { prev_frame_num = 0; frame_num_offset = 0; prev_poc_msb = prev_poc_lsb = 0; nrefs = 0; }
	/* frames only, MMCO 5 refused: each picture after a reference one carries its frame_num + 1 (a non-reference one
	 * repeats it for the next). A gap the SPS allows gets its "non-existing" frames (gap_frames); a gap it does not
	 * allow is a picture lost, and a repeat is wrong: both refused rather than decoded wrongly */
	if (!p->idr && prev_ref_fn >= 0 && p->dp.frame_num != (unsigned)((prev_ref_fn + 1) % max_fn)) {
		if (p->dp.frame_num == (unsigned)prev_ref_fn || !(sps.flags & V4L2_H264_SPS_FLAG_GAPS_IN_FRAME_NUM_VALUE_ALLOWED))
			die("frame_num %u after %d: a repeat, or a gap the SPS does not allow", p->dp.frame_num, prev_ref_fn);
		gap_frames((int)p->dp.frame_num);
	}
	if (p->ref) prev_ref_fn = p->dp.frame_num;
	if (sps.pic_order_cnt_type == 0) {
		int max_lsb = 1 << (sps.log2_max_pic_order_cnt_lsb_minus4 + 4), lsb = p->dp.pic_order_cnt_lsb, msb;
		if (lsb < prev_poc_lsb && prev_poc_lsb - lsb >= max_lsb / 2) msb = prev_poc_msb + max_lsb;
		else if (lsb > prev_poc_lsb && lsb - prev_poc_lsb > max_lsb / 2) msb = prev_poc_msb - max_lsb;
		else msb = prev_poc_msb;
		if (msb > (1 << 28) || msb < -(1 << 28)) die("POC past 2^28 (no IDR for that long): not in this spike decoder");
		if (p->ref) { prev_poc_msb = msb; prev_poc_lsb = lsb; }
		prev_frame_num = p->dp.frame_num;
		return msb + lsb;
	}
	if (!p->idr && prev_frame_num > p->dp.frame_num) frame_num_offset += max_fn;
	if (frame_num_offset > (1 << 28)) die("POC past 2^28 (no IDR for that long): not in this spike decoder");
	prev_frame_num = p->dp.frame_num;
	return p->idr ? 0 : 2 * (frame_num_offset + p->dp.frame_num) - !p->ref;
}

/* PicNum (FrameNumWrap) of a short-term frame, or LongTermPicNum (= LongTermFrameIdx) of a long-term one, as seen
 * from the picture with frame_num cur */
static int pic_num(const ref_t *r, int cur)
{
	int max_fn = 1 << (sps.log2_max_frame_num_minus4 + 4);
	return r->lt ? r->ltfi : r->frame_num > cur ? r->frame_num - max_fn : r->frame_num;
}
static int find_ref(int lt, int num, int cur) { for (int i = 0; i < nrefs; i++) if (refs[i].lt == lt && pic_num(&refs[i], cur) == num) return i; return -1; }
static void unmark(int i) { if (i >= 0) refs[i] = refs[--nrefs]; }

/* the sliding window (8.2.5.3), once a frame joined the list: while it holds more than max_num_ref_frames, the oldest
 * short-term frame (the smallest FrameNumWrap, seen from frame_num cur) goes; with none, a long-term one */
static void slide(int cur)
{
	int max = sps.max_num_ref_frames ? sps.max_num_ref_frames : 1;
	if (max > 16) max = 16;
	while (nrefs > max) {
		int lo = -1;
		for (int i = 0; i < nrefs; i++) if (!refs[i].lt && (lo < 0 || pic_num(&refs[i], cur) < pic_num(&refs[lo], cur))) lo = i;
		if (lo < 0) for (int i = 0; i < nrefs; i++) if (lo < 0 || refs[i].ltfi < refs[lo].ltfi) lo = i;
		unmark(lo);
	}
}

/* A frame_num gap the SPS allows (8.2.5.2): the frames it skipped are "non-existing", with no picture, yet each takes
 * its place in the sliding window as in the encoder, so the frames kept, and their places in the list, stay the
 * encoder's (one that drops pictures goes on from a long-term frame). In the DPB they are not valid, so the engine
 * skips them; a conforming stream never refers to one. */
static void gap_frames(int fn)
{
	int max_fn = 1 << (sps.log2_max_frame_num_minus4 + 4);
	for (int f = (prev_ref_fn + 1) % max_fn; f != fn; f = (f + 1) % max_fn) {
		for (int i = 0; i < nrefs; i++)	/* a stream breaking the spec: two short-term frames would share the number */
			if (!refs[i].lt && refs[i].frame_num == f) die("a frame_num gap over a short-term frame still held (%d)", f);
		refs[nrefs++] = (ref_t){ 0, f, 0, -1, 0, 0 };	/* cap -1: no picture */
		slide(f);
		prev_ref_fn = f;
	}
}

/* fills dpb[] and ref_pic_list0 for this picture: the initial list (8.2.4.2.1: short-term by PicNum descending, then
 * long-term by LongTermPicNum ascending), then the slice's modifications (8.2.4.3) */
static void fill_refs(pic_t *p)
{
	int max_fn = 1 << (sps.log2_max_frame_num_minus4 + 4), cur = p->dp.frame_num, list[34], n = 0;
	int real = 0;	/* the frames with a picture (not "non-existing" ones) */
	for (int i = 0; i < nrefs; i++) {
		if (!refs[i].lt && refs[i].frame_num == cur) die("a short-term frame already has frame_num %d (kept for MaxFrameNum pictures)", cur);
		real += refs[i].cap >= 0;
		struct v4l2_h264_dpb_entry *e = &p->dp.dpb[i];
		e->reference_ts = refs[i].ts;
		e->frame_num = refs[i].lt ? refs[i].ltfi : refs[i].frame_num;	/* V4L2: long_term_frame_idx for a long-term one */
		e->pic_num = pic_num(&refs[i], cur);
		e->fields = V4L2_H264_FRAME_REF; e->top_field_order_cnt = e->bottom_field_order_cnt = refs[i].poc;
		e->flags = refs[i].cap < 0 ? 0 : V4L2_H264_DPB_ENTRY_FLAG_VALID | V4L2_H264_DPB_ENTRY_FLAG_ACTIVE |	/* non-existing: */
			   (refs[i].lt ? V4L2_H264_DPB_ENTRY_FLAG_LONG_TERM : 0);	/* not valid, it has no picture */
		int k = n++, pn = pic_num(&refs[i], cur);
		while (k > 0) {	/* before list[k - 1]? short-term first, by PicNum down; then long-term, by number up */
			const ref_t *o = &refs[list[k - 1]];
			if (!(refs[i].lt < o->lt || (refs[i].lt == o->lt && (refs[i].lt ? pn < pic_num(o, cur) : pn > pic_num(o, cur))))) break;
			list[k] = list[k - 1]; k--;
		}
		list[k] = i;
	}
	if (p->sl.slice_type != V4L2_H264_SLICE_TYPE_P) return;
	if (!real) die("P picture with no reference");
	int first = -1;	/* the first frame in the list with a picture: what an empty or "non-existing" place names, so the */
	for (int k = 0; k < n && first < 0; k++) if (refs[list[k]].cap >= 0) first = list[k];	/* engine never reads none */
	int num = p->sl.num_ref_idx_l0_active_minus1 + 1, pred = cur;	/* picNumL0Pred starts at CurrPicNum */
	for (int k = n; k <= num; k++) list[k] = -1;	/* "no reference picture" */
	for (int m = 0; m < p->nmod; m++) {
		int want;
		if (p->mod[m].idc < 2) {	/* a short-term frame, by its PicNum's difference to the previous one */
			int d = (int)p->mod[m].v + 1;
			if (d > max_fn) die("abs_diff_pic_num_minus1 %u past MaxPicNum", p->mod[m].v);
			pred = p->mod[m].idc == 0 ? (pred - d < 0 ? pred - d + max_fn : pred - d) : (pred + d >= max_fn ? pred + d - max_fn : pred + d);
			want = find_ref(0, pred > cur ? pred - max_fn : pred, cur);
		} else want = find_ref(1, (int)p->mod[m].v, cur);	/* a long-term frame, by its LongTermPicNum */
		if (want < 0) die("list modification names a frame not held (a picture lost before this one)");
		for (int k = num; k > m; k--) list[k] = list[k - 1];	/* in at m, the rest one down, its later copy out */
		list[m] = want;
		int w = m + 1;
		for (int k = m + 1; k <= num; k++) if (list[k] != want) list[w++] = list[k];
	}
	for (int k = 0; k < num; k++) {
		p->sl.ref_pic_list0[k].index = list[k] >= 0 && refs[list[k]].cap >= 0 ? list[k] : first;
		p->sl.ref_pic_list0[k].fields = V4L2_H264_FRAME_REF;
	}
}

/* the reference marking after a picture (8.2.5): an IDR as short- or long-term; otherwise the slice's MMCOs, or the
 * sliding window. The window runs after adding the picture here (the same frame goes: the new one has the largest
 * FrameNumWrap), so a stream that marks more than max_num_ref_frames loses its oldest short-term frame, as in ffmpeg */
static void add_ref(pic_t *p, uint64_t ts, int poc, int cap)
{
	int cur = p->dp.frame_num;
	ref_t me = { ts, cur, poc, cap, 0, 0 };
	int keep = 1;	/* the picture stays a reference (an MMCO after its own MMCO 6 may unmark it) */
	if (p->idr) {	/* calc_poc emptied the list */
		if (p->lt) me.lt = 1, max_ltfi = 0; else max_ltfi = -1;
	} else for (int m = 0; m < p->nmmco; m++) {
		int a = (int)p->mmco[m].a, c = (int)p->mmco[m].c, x = cur - (a + 1);	/* x: picNumX (8-39) */
		switch (p->mmco[m].op) {	/* (MMCO 3 and 6 take an index past MaxLongTermFrameIdx, as ffmpeg does: within 15) */
		case 1: unmark(find_ref(0, x, cur)); break;
		case 2:
			if (me.lt && me.ltfi == a) keep = 0, me.lt = 0;	/* this picture, made long-term by an MMCO 6 before */
			else unmark(find_ref(1, a, cur));
			break;
		case 3: {
			if (me.lt && me.ltfi == c) keep = 0, me.lt = 0;	/* the index held by this picture (an MMCO 6 before) */
			else unmark(find_ref(1, c, cur));
			int s = find_ref(0, x, cur);	/* looked up after the unmark, which moves entries */
			if (s >= 0) refs[s].lt = 1, refs[s].ltfi = c;
			break;
		}
		case 4:
			max_ltfi = a - 1;
			for (int i = 0; i < nrefs;) if (refs[i].lt && refs[i].ltfi > max_ltfi) unmark(i); else i++;
			if (me.lt && me.ltfi > max_ltfi) keep = 0, me.lt = 0;
			break;
		case 6:
			unmark(find_ref(1, c, cur));
			me.lt = 1, me.ltfi = c, keep = 1;
			break;
		}
	}
	if (!keep) return;	/* unmarked by its own MMCOs: not a reference after all */
	refs[nrefs++] = me;
	slide(cur);
}

/* ---- the clip ---- */
typedef struct { const uint8_t *p; size_t n; } nal_t;
static nal_t *nals; static int nnals;
static uint8_t *load(const char *f, size_t *n)
{
	FILE *fp = fopen(f, "rb"); if (!fp) die("%s: %s", f, strerror(errno));
	fseek(fp, 0, SEEK_END); *n = ftell(fp); rewind(fp);
	uint8_t *d = malloc(*n); if (!d || fread(d, 1, *n, fp) != *n) die("%s: read failed", f);
	fclose(fp); return d;
}
static void split(const uint8_t *d, size_t n)
{
	nnals = 0;
	for (size_t i = 0; i + 3 <= n; i++) {
		if (d[i] || d[i + 1] || d[i + 2] != 1) continue;
		if (nnals) { size_t e = i; while (e > 0 && !d[e - 1]) e--; nals[nnals - 1].n = e - (nals[nnals - 1].p - d); }
		nals = realloc(nals, (nnals + 1) * sizeof *nals);
		nals[nnals++] = (nal_t){ d + i + 3, n - (i + 3) };
		i += 2;
	}
}

/* walks the clip: SPS/PPS kept, each slice parsed into *p; returns the next index or -1 at the end */
static uint8_t rbsp[4096];
static int next_pic(int i, pic_t *p, nal_t *out)
{
	for (; i < nnals; i++) {
		if (!nals[i].n) continue;	/* a clip that ends in a start code */
		int t = nals[i].p[0] & 0x1f, r = (nals[i].p[0] >> 5) & 3;
		size_t full = t == 7 || t == 8;
		br_t b = { rbsp, unescape(nals[i].p, nals[i].n, rbsp, full ? sizeof rbsp : 512), 8 };
		if (t == 7) parse_sps(&b);
		else if (t == 8) parse_pps(&b);
		else if (t == 1 || t == 5) {
			if (!have_sps || !have_pps) die("slice before SPS/PPS");
			parse_slice(&b, t, r, p); if (p->redundant) continue;
			*out = nals[i]; return i + 1;
		}
	}
	return -1;
}

static int parse_only(const char *f)
{
	size_t n; uint8_t *d = load(f, &n); split(d, n);
	pic_t p; nal_t s; int i = 0, k = 0;
	while ((i = next_pic(i, &p, &s)) >= 0) {
		int poc = calc_poc(&p);
		fill_refs(&p);
		printf("pic %d: %c%s frame_num %u poc %d header_bit_size %u qp_delta %d cabac_init %u refs %d bytes %zu\n", k++,
		       p.sl.slice_type == V4L2_H264_SLICE_TYPE_I ? 'I' : 'P', p.idr ? " IDR" : "", p.dp.frame_num, poc,
		       p.sl.header_bit_size, p.sl.slice_qp_delta, p.sl.cabac_init_idc, nrefs, s.n);
		if (p.ref) add_ref(&p, k, poc, 0);
	}
	printf("parsed %d pictures, %dx%d, profile %u level %u, %s, max refs %u\n", k, crop_w, crop_h, sps.profile_idc,
	       sps.level_idc, pps.flags & V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE ? "CABAC" : "CAVLC", sps.max_num_ref_frames);
	free(d); return 0;
}

/* ---- devices ---- */
static int find_dev(const char *pat, int media, char *name)
{
	glob_t g; int fd = -1;
	if (glob(pat, 0, NULL, &g)) return -1;
	for (size_t i = 0; i < g.gl_pathc && fd < 0; i++) {
		int f = open(g.gl_pathv[i], O_RDWR);
		if (f < 0) continue;
		if (media) {
			struct media_device_info mi = { 0 };
			if (!ioctl(f, MEDIA_IOC_DEVICE_INFO, &mi) && !strcmp(mi.driver, "cedrus")) fd = f;
		} else {
			struct v4l2_capability c = { 0 };
			if (!ioctl(f, VIDIOC_QUERYCAP, &c) && !strcmp((char *)c.driver, "cedrus")) fd = f;
		}
		if (fd < 0) close(f); else strcpy(name, g.gl_pathv[i]);
	}
	globfree(&g); return fd;
}

static int info(void)
{
	glob_t g; int any = 0;
	if (!glob("/dev/video*", 0, NULL, &g)) {
		for (size_t i = 0; i < g.gl_pathc; i++) {
			int f = open(g.gl_pathv[i], O_RDWR); struct v4l2_capability c = { 0 };
			if (f < 0 || ioctl(f, VIDIOC_QUERYCAP, &c)) { printf("%s: cannot query\n", g.gl_pathv[i]); if (f >= 0) close(f); continue; }
			any = 1;
			printf("%s: driver %s, card %s, bus %s, caps 0x%08x%s\n", g.gl_pathv[i], c.driver, c.card, c.bus_info,
			       c.device_caps, c.device_caps & V4L2_CAP_VIDEO_M2M ? " (m2m)" : "");
			for (int t = 0; t < 2; t++) {
				struct v4l2_fmtdesc fd = { .type = t ? V4L2_BUF_TYPE_VIDEO_CAPTURE : V4L2_BUF_TYPE_VIDEO_OUTPUT };
				printf("  %s:", t ? "capture" : "output ");
				for (fd.index = 0; !ioctl(f, VIDIOC_ENUM_FMT, &fd); fd.index++)
					printf(" %.4s", (char *)&fd.pixelformat);
				printf("\n");
			}
			close(f);
		}
		globfree(&g);
	}
	if (!glob("/dev/media*", 0, NULL, &g)) {
		for (size_t i = 0; i < g.gl_pathc; i++) {
			int f = open(g.gl_pathv[i], O_RDWR); struct media_device_info mi = { 0 };
			if (f >= 0 && !ioctl(f, MEDIA_IOC_DEVICE_INFO, &mi))
				printf("%s: driver %s, model %s, bus %s\n", g.gl_pathv[i], mi.driver, mi.model, mi.bus_info);
			if (f >= 0) close(f);
		}
		globfree(&g);
	}
	if (!any) printf("no /dev/video* device: is the video-codec node in the DT and cedrus probed? (dmesg | grep -i cedrus)\n");
	return !any;
}

/* ---- CRC-32 (zlib's), for the bit-exact check ---- */
static uint32_t crc_tab[256];
static uint32_t crc32_buf(uint32_t c, const uint8_t *p, size_t n)
{
	if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xedb88320 ^ (v >> 1) : v >> 1; crc_tab[i] = v; }
	c = ~c;
	while (n--) c = crc_tab[(c ^ *p++) & 0xff] ^ (c >> 8);
	return ~c;
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static double cpu_self(void) { struct rusage r; getrusage(RUSAGE_SELF, &r); return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6; }
static void cpu_sys(unsigned long long *busy, unsigned long long *all)
{
	unsigned long long v[8] = { 0 }; FILE *f = fopen("/proc/stat", "r");
	if (!f || fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) != 8) { *busy = *all = 0; if (f) fclose(f); return; }
	fclose(f);
	*all = 0; for (int i = 0; i < 8; i++) *all += v[i];
	*busy = *all - v[3] - v[4];
}

/* ---- the rotate estimate: NV12 W x H landscape -> BGRA H x W portrait (the panel is scanned 480x1920) ---- */
static uint8_t clip8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void rotate_nv12_bgra(const uint8_t *y, const uint8_t *uv, int stride, int w, int h, uint8_t *dst, long dst_stride,
			     int y0, int y1)
{
	/* landscape (x, y) -> panel (h-1-y, x): dst row x (dst_stride bytes apart), column h-1-y. 16x16 tiles keep the
	 * column writes cached. Rows y0..y1-1 only (even bounds): two threads each take a band of rows, and their writes
	 * never overlap. The coefficients in locals: a store through dst could alias the globals and reload them for every
	 * pixel. The reference for rotate_neon (spike-vdec --rotate checks they agree), and the show path without NEON. */
	const int Cy = cy, Oy = oy, Crv = crv, Cgu = cgu, Cgv = cgv, Cbu = cbu;
	for (int ty = y0; ty < y1; ty += 16)
		for (int tx = 0; tx < w; tx += 16)
			for (int yy = ty; yy < ty + 16 && yy < y1; yy += 2)
				for (int xx = tx; xx < tx + 16 && xx < w; xx += 2) {
					const uint8_t *c = uv + (yy / 2) * stride + xx;
					int d = c[0] - 128, e = c[1] - 128;
					int r = Crv * e + 128, g = -Cgu * d - Cgv * e + 128, b = Cbu * d + 128;
					for (int k = 0; k < 4; k++) {
						int px = xx + (k & 1), py = yy + (k >> 1);
						int l = Cy * (y[py * stride + px] - Oy);
						uint32_t v = 0xff000000u | clip8((l + r) >> 8) << 16 | clip8((l + g) >> 8) << 8 | clip8((l + b) >> 8);
						memcpy(dst + (size_t)px * dst_stride + (size_t)(h - 1 - py) * 4, &v, 4);
					}
				}
}
#if defined(__ARM_NEON)
/* rotate_nv12_bgra with NEON, the same bytes. The A7 is in-order with 32 64-bit registers, so: no block held, no
 * transpose (both spilled): per pair of panel rows (landscape columns x, x+1), lane loads gather their 8 luma pairs
 * (landscape rows ty+7 down to ty: the panel row's order) and the 4 chroma pairs under them, which are converted and
 * stored. 16-bit arithmetic, exact: with off = the chroma term - Cy*Oy split as 256*oh + ol (0 <= ol < 256),
 * (Cy*Y + off + 128) >> 8 = Y + oh + ((Cy-256)*Y + ol + 128) >> 8, for 256 <= Cy < 512. */
static inline void split_off(int32x4_t off, int16x8_t *oh, uint16x8_t *ol)   /* off = 256*oh + ol; each lane twice */
{
	int16x4_t h4 = vshrn_n_s32(off, 8);
	uint16x4_t l4 = vand_u16(vreinterpret_u16_s16(vmovn_s32(off)), vdup_n_u16(0xff));
	int16x4x2_t hz = vzip_s16(h4, h4); uint16x4x2_t lz = vzip_u16(l4, l4);
	*oh = vcombine_s16(hz.val[0], hz.val[1]), *ol = vcombine_u16(lz.val[0], lz.val[1]);
}
static inline uint8x8_t chan(uint8x8_t Y, uint16x8_t yc, int16x8_t oh, uint16x8_t ol)   /* Y + oh + (yc + ol + 128) >> 8, 0..255 */
{
	return vqmovun_s16(vreinterpretq_s16_u16(vaddw_u8(vaddw_u8(vreinterpretq_u16_s16(oh), Y), vraddhn_u16(yc, ol))));
}
static void rotate_neon(const uint8_t *y, const uint8_t *uv, int stride, int w, int h, uint8_t *dst, long dst_stride, int y0, int y1)
{
	const int16x4_t K = { (int16_t)cbu, (int16_t)cgu, (int16_t)cgv, (int16_t)crv };   /* one register, for vmlal_lane */
	const int32x4_t ko = vdupq_n_s32(-cy * oy);
	const uint8x8_t c8 = vdup_n_u8(cy - 256), alpha = vdup_n_u8(0xff);
	const int s2 = stride / 2;
	for (int ty = y0; ty < y1; ty += 8) {
		const uint8_t *yr = y + (ty + 7) * stride, *cr = uv + (ty / 2 + 3) * stride;
		uint8_t *q = dst + (size_t)(h - 8 - ty) * 4;
		for (int x = 0; x < w; x += 2, q += 2 * dst_stride) {
			const uint16_t *p = (const uint16_t *)(yr + x);   /* x, stride and the buffers even: 2-byte aligned */
			uint16x8_t l = vdupq_n_u16(0);
			l = vld1q_lane_u16(p, l, 0), p -= s2; l = vld1q_lane_u16(p, l, 1), p -= s2;
			l = vld1q_lane_u16(p, l, 2), p -= s2; l = vld1q_lane_u16(p, l, 3), p -= s2;
			l = vld1q_lane_u16(p, l, 4), p -= s2; l = vld1q_lane_u16(p, l, 5), p -= s2;
			l = vld1q_lane_u16(p, l, 6), p -= s2; l = vld1q_lane_u16(p, l, 7);
			uint8x8x2_t ab = vuzp_u8(vget_low_u8(vreinterpretq_u8_u16(l)), vget_high_u8(vreinterpretq_u8_u16(l)));   /* x, x+1 */
			const uint16_t *pc = (const uint16_t *)(cr + x);
			uint16x4_t c = vdup_n_u16(0);   /* U | V << 8, chroma rows ty/2+3 down to ty/2 */
			c = vld1_lane_u16(pc, c, 0), pc -= s2; c = vld1_lane_u16(pc, c, 1), pc -= s2;
			c = vld1_lane_u16(pc, c, 2), pc -= s2; c = vld1_lane_u16(pc, c, 3);
			int16x4_t d = vsub_s16(vreinterpret_s16_u16(vand_u16(c, vdup_n_u16(0xff))), vdup_n_s16(128));
			int16x4_t e = vsub_s16(vreinterpret_s16_u16(vshr_n_u16(c, 8)), vdup_n_s16(128));
			uint8x8_t ya = ab.val[0], yb = ab.val[1];
			uint16x8_t ca = vmull_u8(ya, c8), cb = vmull_u8(yb, c8);
			uint8x8x4_t pa, pb; int16x8_t oh; uint16x8_t ol;
			split_off(vmlal_lane_s16(ko, d, K, 0), &oh, &ol);   /* B */
			pa.val[0] = chan(ya, ca, oh, ol), pb.val[0] = chan(yb, cb, oh, ol);
			split_off(vmlsl_lane_s16(vmlsl_lane_s16(ko, d, K, 1), e, K, 2), &oh, &ol);   /* G */
			pa.val[1] = chan(ya, ca, oh, ol), pb.val[1] = chan(yb, cb, oh, ol);
			split_off(vmlal_lane_s16(ko, e, K, 3), &oh, &ol);   /* R */
			pa.val[2] = chan(ya, ca, oh, ol), pb.val[2] = chan(yb, cb, oh, ol);
			pa.val[3] = pb.val[3] = alpha;
			vst4_u8(q, pa), vst4_u8(q + dst_stride, pb);   /* panel rows x, x+1: B, G, R, A interleaved */
		}
	}
}
#endif
#if VDEC_F133
/* rotate_nv12_bgra's bytes in plain C for a core without NEON (the F133's C906: in-order, about an instruction a cycle,
 * 32 KB 4-way L1, no L2): 19.6 ms a 960x540 picture on the F133 where the plain C takes 43 (spike-vdec --rotate). A
 * pixel's three channels are worked in one 64-bit word, a 21-bit lane each (B at bit 0, G at 21, R at 42), each lane
 * biased by 512 << 8 to stay positive: Y's term is one multiply-add (cy Y in every lane), the chroma terms of a 2x2
 * block two table loads, and each channel's clamp a byte table at its lane's bits 8..18. The lanes never carry into
 * each other: with the four coefficient sets a lane ends in 57184..271129 (l + c spans -73888..140057, then the bias),
 * under 2^19. Four panel rows (landscape columns x..x+3) at a time, left to right, two pixels to a 64-bit store. The
 * landscape rows go in bands (lanes_band) whose source lines stay in L1 from one pass to the next: at a 1280-byte
 * stride (a 720p picture) every row starts in the same quarter of the cache's sets, so a band over ~40 rows thrashes
 * (90 rows: 71 ms). Sizes in 4s (width) and 2s, bands in 2s, dst and dst_stride in 8s (rotate_band checks). */
static int64_t ln_u[256], ln_v[256];
static uint8_t ln_clip[1060];   /* a lane >> 8 (223..1059, the bias's 512 in it) -> its channel, clamped */
static int ln_for[6] = { -1 };  /* the coefficients the tables were made for */
static int lanes_band = 32;     /* landscape rows a band (SPIKE_BAND=N overrides: retune it on the panel's write path) */
#define LN(v, k) ((int64_t)(v) * ((int64_t)1 << (21 * (k))))
#define LN_ALL (LN(1, 0) + LN(1, 1) + LN(1, 2))
static void lanes_tables(void)
{
	const int k[6] = { cy, oy, crv, cgu, cgv, cbu };
	if (!memcmp(k, ln_for, sizeof k)) return;
	memcpy(ln_for, k, sizeof k);
	for (int i = 0; i < 256; i++) {
		int d = i - 128;
		ln_u[i] = LN(cbu * d, 0) - LN(cgu * d, 1);
		ln_v[i] = LN(crv * d, 2) - LN(cgv * d, 1) + (128 + (512 << 8) - cy * oy) * LN_ALL;   /* rounding, bias, Y's offset */
	}
	for (int i = 0; i < 1060; i++) ln_clip[i] = clip8(i - 512);
}
static inline uint64_t ln_px(const uint8_t *cl, uint64_t v)   /* the lanes -> 0x00RRGGBB */
{
	return (uint64_t)cl[v >> 50] << 16 | (uint64_t)cl[(v >> 29) & 2047] << 8 | cl[(v >> 8) & 2047];
}
/* the tables come in as arguments: in registers, each lookup is one indexed load on the C906 (th.lrbu), not two */
static void __attribute__((noinline)) lanes_rows(const uint8_t *y, const uint8_t *uv, int stride, int w, int h, uint8_t *dst,
						  long ds, int y0, int y1, const uint8_t *cl, const int64_t *tu, const int64_t *tv)
{
	const uint64_t alpha = 0xff000000ff000000u, cyk = (uint64_t)cy * LN_ALL;
	for (int b0 = y0; b0 < y1; b0 += lanes_band) {
		int b1 = b0 + lanes_band < y1 ? b0 + lanes_band : y1;
		for (int x = 0; x < w; x += 4) {   /* panel rows x..x+3 from panel column h - b1 (landscape row b1 - 1) on */
			uint64_t *q0 = (uint64_t *)(dst + (size_t)x * ds + (size_t)(h - b1) * 4), *q1 = (uint64_t *)((uint8_t *)q0 + ds);
			uint64_t *q2 = (uint64_t *)((uint8_t *)q1 + ds), *q3 = (uint64_t *)((uint8_t *)q2 + ds);
			const uint8_t *p = y + (size_t)(b1 - 2) * stride + x, *c = uv + (size_t)(b1 / 2 - 1) * stride + x;
			for (int r = b1 - 2; r >= b0; r -= 2, p -= 2 * stride, c -= stride) {   /* landscape rows r + 1, r */
				uint64_t k = tu[c[0]] + tv[c[1]], k2 = tu[c[2]] + tv[c[3]];
				*q0++ = (ln_px(cl, k + p[stride] * cyk) | ln_px(cl, k + p[0] * cyk) << 32) | alpha;
				*q1++ = (ln_px(cl, k + p[stride + 1] * cyk) | ln_px(cl, k + p[1] * cyk) << 32) | alpha;
				*q2++ = (ln_px(cl, k2 + p[stride + 2] * cyk) | ln_px(cl, k2 + p[2] * cyk) << 32) | alpha;
				*q3++ = (ln_px(cl, k2 + p[stride + 3] * cyk) | ln_px(cl, k2 + p[3] * cyk) << 32) | alpha;
			}
		}
	}
}
static void rotate_lanes(const uint8_t *y, const uint8_t *uv, int stride, int w, int h, uint8_t *dst, long dst_stride, int y0, int y1)
{
	lanes_tables();
	lanes_rows(y, uv, stride, w, h, dst, dst_stride, y0, y1, ln_clip, ln_u, ln_v);
}
/* A smaller frame's window (AA's 480p: 800x452 on the F133) scaled up to the region in the same pass, nearest neighbour:
 * the pixels scale_nv12 picks (source column xm[ox], row oy * sh / h; a 2x2 block's chroma under its top-left pixel), so
 * the bytes of scale_nv12 then rotate_nv12_bgra, without writing and reading back the scaled picture. yo: each output
 * row's source Y row offset; co: each even row's chroma row offset. Sizes and alignment as rotate_lanes. */
static void __attribute__((noinline)) lanes_scaled_rows(const uint8_t *y, const uint8_t *uv, const uint32_t *yo, const uint32_t *co,
							 const uint16_t *xm, int w, int h, uint8_t *dst, long ds, int y0, int y1,
							 const uint8_t *cl, const int64_t *tu, const int64_t *tv)
{
	const uint64_t alpha = 0xff000000ff000000u, cyk = (uint64_t)cy * LN_ALL;
	for (int b0 = y0; b0 < y1; b0 += lanes_band) {
		int b1 = b0 + lanes_band < y1 ? b0 + lanes_band : y1;
		for (int x = 0; x < w; x += 4) {
			uint64_t *q0 = (uint64_t *)(dst + (size_t)x * ds + (size_t)(h - b1) * 4), *q1 = (uint64_t *)((uint8_t *)q0 + ds);
			uint64_t *q2 = (uint64_t *)((uint8_t *)q1 + ds), *q3 = (uint64_t *)((uint8_t *)q2 + ds);
			const unsigned c0 = xm[x], c1 = xm[x + 1], c2 = xm[x + 2], c3 = xm[x + 3], k0 = c0 & ~1u, k2 = c2 & ~1u;
			for (int r = b1 - 2; r >= b0; r -= 2) {   /* landscape rows r + 1, r */
				const uint8_t *p0 = y + yo[r], *p1 = y + yo[r + 1], *c = uv + co[r];
				uint64_t k = tu[c[k0]] + tv[c[k0 + 1]], kk = tu[c[k2]] + tv[c[k2 + 1]];
				*q0++ = (ln_px(cl, k + p1[c0] * cyk) | ln_px(cl, k + p0[c0] * cyk) << 32) | alpha;
				*q1++ = (ln_px(cl, k + p1[c1] * cyk) | ln_px(cl, k + p0[c1] * cyk) << 32) | alpha;
				*q2++ = (ln_px(cl, kk + p1[c2] * cyk) | ln_px(cl, kk + p0[c2] * cyk) << 32) | alpha;
				*q3++ = (ln_px(cl, kk + p1[c3] * cyk) | ln_px(cl, kk + p0[c3] * cyk) << 32) | alpha;
			}
		}
	}
}
static uint32_t ln_yo[1088], ln_co[1088];   /* lanes_scaled_rows' row offsets, for rows up to 1088 */
static void rotate_scaled_lanes(const uint8_t *y, const uint8_t *uv, int stride, const uint16_t *xm, int sh, int w, int h,
				uint8_t *dst, long ds, int y0, int y1)
{
	lanes_tables();
	for (int r = y0; r < y1; r++)
		ln_yo[r] = (uint32_t)(r * sh / h) * (uint32_t)stride, ln_co[r] = (uint32_t)((r & ~1) * sh / h / 2) * (uint32_t)stride;
	lanes_scaled_rows(y, uv, ln_yo, ln_co, xm, w, h, dst, ds, y0, y1, ln_clip, ln_u, ln_v);
}
#endif
/* the show path's rotate: NEON where the CPU has it (even sizes and bands in 8s, as the Dash's are), on the F133 the
 * lanes, else the plain C */
static void rotate_band(const uint8_t *y, const uint8_t *uv, int stride, int w, int h, uint8_t *dst, long dst_stride, int y0, int y1)
{
#if defined(__ARM_NEON)
	if (w % 2 == 0 && stride % 2 == 0 && y0 % 8 == 0 && y1 % 8 == 0 && cy >= 256 && cy < 512) {
		rotate_neon(y, uv, stride, w, h, dst, dst_stride, y0, y1);
		return;
	}
#endif
#if VDEC_F133
	if (w % 4 == 0 && h % 2 == 0 && y0 % 2 == 0 && y1 % 2 == 0 && ((uintptr_t)dst | (uintptr_t)dst_stride) % 8 == 0) {
		rotate_lanes(y, uv, stride, w, h, dst, dst_stride, y0, y1);
		return;
	}
#endif
	rotate_nv12_bgra(y, uv, stride, w, h, dst, dst_stride, y0, y1);
}
/* A frame smaller than the region (Android Auto's 480p): its window (sw x sh) scaled up, nearest neighbour, into an NV12
 * picture of the region's size (w x h, stride w), output rows y0..y1-1 (even); rotate_band then shows it as it shows a
 * full-size frame. Source column xmap[ox] for output column ox, source row oy * sh / h. A chroma pair per 2x2 output
 * pixels, the one under their top-left pixel. */
static void scale_nv12(const uint8_t *y, const uint8_t *uv, int stride, const uint16_t *xmap, int sh, int w, int h, uint8_t *o,
		       int y0, int y1)
{
	uint8_t *ouv = o + (size_t)w * h;
	for (int oy = y0; oy < y1; oy++) {
		int sy = oy * sh / h;
		uint8_t *d = o + (size_t)oy * w;
		if (oy > y0 && sy == (oy - 1) * sh / h) memcpy(d, d - w, w);   /* the same source row as the row above */
		else for (int ox = 0; ox < w; ox++) d[ox] = y[(size_t)sy * stride + xmap[ox]];
		if (oy & 1) continue;
		const uint8_t *c = uv + (size_t)(sy / 2) * stride;
		uint8_t *dc = ouv + (size_t)(oy / 2) * w;
		for (int ox = 0; ox < w; ox += 2) { int sx = xmap[ox] & ~1; dc[ox] = c[sx], dc[ox + 1] = c[sx + 1]; }
	}
}
#if VDEC_F133
/* a timing: its CPU time a frame (what showing a picture costs: the fps it allows on a free core), and the wall clock's
 * (the dash shares the F133's one core: about half of it when idle) */
static void bench_say(const char *what, int plain, double wall, double cpu, int n)
{
	printf("ROTATE %s%s: %.1f ms CPU a frame = %.0f fps on a free core (wall %.1f ms, this process had %.0f%% of a core)\n",
	       what, plain ? ", the plain C reference" : "", cpu * 1000 / n, n / cpu, wall * 1000 / n, 100 * cpu / wall);
}
/* the show path timed into a buffer laid out as a panel's rows (two pixels wider than the picture: the self-check's) */
static void rotate_bench(const char *what, const uint8_t *y, const uint8_t *uv, int stride, int w, int h, int plain)
{
	long ds = (h + 2) * 4L;
	uint8_t *dst = malloc((size_t)w * ds); if (!dst) die("out of memory");
	int n = 30; double t = now(), c = cpu_self();
	for (int i = 0; i < n; i++) (plain ? rotate_nv12_bgra : rotate_band)(y, uv, stride, w, h, dst, ds, 0, h);
	t = now() - t; c = cpu_self() - c;
	bench_say(what, plain, t, c, n);
	free(dst);
}
#else
/* the show path timed into a buffer of the picture's size */
static void rotate_bench(const char *what, const uint8_t *src, int stride, int w, int h, int plain)
{
	uint8_t *dst = malloc((size_t)w * h * 4); if (!dst) die("out of memory");
	int n = 30; double t = now(), c = cpu_self();
	for (int i = 0; i < n; i++) (plain ? rotate_nv12_bgra : rotate_band)(src, src + (size_t)stride * h, stride, w, h, dst, h * 4L, 0, h);
	t = now() - t; c = cpu_self() - c;
	printf("ROTATE %s%s %dx%d NV12 -> %dx%d BGRA: %.1f ms/frame = %.1f fps on one core (CPU %.0f%% of one core)\n",
	       what, plain ? ", plain C" : "", w, h, h, w, t * 1000 / n, n / t, 100 * c / t);
	free(dst);
}
#endif

/* ---- framebuffer output (spike --fb: decoded+rotated frames into the panel's projection region) ----
 * The panel is portrait (xres x yres: the Dash's 480x1920, the F133's 720x1920), drawn as the landscape canvas yres x xres
 * turned 270 degrees as LVGL does: landscape (x, y) is panel (xres - 1 - y, x). rotate_nv12_bgra writes a picture that
 * way (row = landscape x, column h - 1 - y from its corner), so the region x, y, w, h starts at panel row x, column
 * xres - y - h: fb_rgn. The Dash's region is the panel's full height (y 0, h 480): it starts at column 0. */
#define RGN_W 1280   /* the projection region's default: the Dash's left 2/3, the panel's full height */
#define RGN_H 480
#if VDEC_F133
static int rgn_x = 0, rgn_y = 0, rgn_w = RGN_W, rgn_h = RGN_H;   /* --region: where on the landscape canvas, how big */
#else
static int rgn_x = 0, rgn_w = RGN_W;   /* --region X W: where on the canvas, and how wide */
static const int rgn_h = RGN_H;        /* and always the panel's full height */
#endif
static int fb_fd = -1; static uint8_t *fb_mem = NULL, *fb_rgn = NULL; static long fb_line = 0, fb_len = 0;
static int cv_w = 1920, cv_h = RGN_H;   /* the landscape canvas, the panel turned (fb_open): the glows' slant */
static uint8_t *fb_scaled = NULL;   /* a smaller frame scaled up to the region's size (NV12), for the rotate */
static uint16_t xmap[1920];         /* its source column for each of the region's columns (fb_show sets it) */
static void fb_open(void)
{
	fb_fd = open("/dev/fb0", O_RDWR);
	if (fb_fd < 0) die("open /dev/fb0: %s", strerror(errno));
	struct fb_var_screeninfo v; struct fb_fix_screeninfo f;
	if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &v) || ioctl(fb_fd, FBIOGET_FSCREENINFO, &f)) die("fb screeninfo: %s", strerror(errno));
	if (v.bits_per_pixel != 32) die("/dev/fb0 is %u bpp, need 32", v.bits_per_pixel);
	fb_line = f.line_length; fb_len = f.smem_len;
	cv_w = (int)v.yres, cv_h = (int)v.xres;
	fb_mem = mmap(NULL, fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
	if (fb_mem == MAP_FAILED) die("mmap fb: %s", strerror(errno));
#if VDEC_F133
	if (rgn_x > (int)v.yres - rgn_w || rgn_y > (int)v.xres - rgn_h || (long)v.yres * fb_line > fb_len || v.xres * 4L > fb_line)
		die("--region %d %d %d %d: off the %ux%u landscape canvas", rgn_x, rgn_y, rgn_w, rgn_h, v.yres, v.xres);
	fb_rgn = fb_mem + (size_t)rgn_x * fb_line + (size_t)(v.xres - rgn_y - rgn_h) * 4;   /* (band_show and scale_band write there) */
	fprintf(stderr, "spike-vdec: /dev/fb0 %ux%u %ubpp line=%ld, region %d %d %d %d\n", v.xres, v.yres, v.bits_per_pixel, fb_line,
		rgn_x, rgn_y, rgn_w, rgn_h);
#else
	fb_rgn = fb_mem + (size_t)rgn_x * fb_line;   /* (dec_setup checks the region fits) */
	fprintf(stderr, "spike-vdec: /dev/fb0 %ux%u %ubpp line=%ld\n", v.xres, v.yres, v.bits_per_pixel, fb_line);
#endif
}
#if VDEC_F133
/* the smaller frame scaled up and rotated in one pass (rotate_scaled_lanes), where the region suits the lanes; else
 * scale_nv12 into fb_scaled, then the rotate (as the Dash always does: its NEON rotate wants the scaled picture) */
static int scale_fused(void)
{
	return rgn_w % 4 == 0 && rgn_h <= 1088 && ((uintptr_t)fb_rgn | (uintptr_t)fb_line) % 8 == 0;
}
#endif
/* ---- decode ---- */
#if VDEC_F133
#define NOUT 1   /* each picture is decoded and dequeued before the next is queued (dec_one waits): one input buffer is
                  * enough, and the 1 MB of CMA a second one took is scarce on the F133 */
#else
#define NOUT 2
#endif
#define MAXCAP 20
struct buf { void *p; size_t n; };

/* persistent decoder state, shared by the file path (decode) and the live-stream path (decode_stream) */
typedef struct {
	int vfd, mfd, rq, ncap, stride, ah, frames, errors;
	struct buf out[NOUT], cap[MAXCAP];
	uint8_t *fb_cram;	/* an uncached picture's copy in cached RAM, for the rotate */
	int cached;		/* the capture buffers are cached (the kernel took V4L2_MEMORY_FLAG_NON_COHERENT): shown from in place */
	int show_each;		/* the file path: show every picture. The live stream paces them (pend, show_next) */
	int cw, ch;		/* the coded size the engine was set up for: a later SPS must not change it */
	int last_ci;		/* the capture buffer fb_show shows next, or -1 */
	int pend[2], npend;	/* the live stream's pictures decoded and not shown yet, oldest first (decode_stream paces them) */
	int newest_ci;		/* the newest picture's, shown or not (shown again when the UI brings the picture back) */
	int shown; double show_s;	/* stats: pictures shown and the time spent showing them */
} dec_t;

/* open the video engine and set it up from the current (already-parsed) global sps */
static void dec_setup(dec_t *D, int show_each)
{
	memset(D, 0, sizeof *D);
	D->show_each = show_each; D->last_ci = D->newest_ci = -1;
	char vname[64], mname[64];
	D->vfd = find_dev("/dev/video*", 0, vname); D->mfd = find_dev("/dev/media*", 1, mname);
	if (D->vfd < 0 || D->mfd < 0) die("no cedrus video/media device (spike-vdec --info)");
	int cw = 16 * (sps.pic_width_in_mbs_minus1 + 1), ch = 16 * (sps.pic_height_in_map_units_minus1 + 1);
	D->cw = cw; D->ch = ch;
	struct v4l2_format fo = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT };
	fo.fmt.pix.pixelformat = V4L2_PIX_FMT_H264_SLICE; fo.fmt.pix.width = cw; fo.fmt.pix.height = ch;
	fo.fmt.pix.sizeimage = 1024 * 1024;
	if (ioctl(D->vfd, VIDIOC_S_FMT, &fo)) die("S_FMT output: %s", strerror(errno));
	struct v4l2_ext_control c0[] = { { .id = V4L2_CID_STATELESS_H264_SPS, .size = sizeof sps, .ptr = &sps } };
	struct v4l2_ext_controls cs0 = { .which = V4L2_CTRL_WHICH_CUR_VAL, .count = 1, .controls = c0 };
	if (ioctl(D->vfd, VIDIOC_S_EXT_CTRLS, &cs0)) die("SPS control: %s", strerror(errno));
	struct v4l2_format fc = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
	fc.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12; fc.fmt.pix.width = cw; fc.fmt.pix.height = ch;
	if (ioctl(D->vfd, VIDIOC_S_FMT, &fc) || fc.fmt.pix.pixelformat != V4L2_PIX_FMT_NV12) die("S_FMT capture NV12: %s", strerror(errno));
	if ((int)fc.fmt.pix.width < cw || (int)fc.fmt.pix.height < ch || (int)fc.fmt.pix.bytesperline < cw) die("capture %ux%u < the coded %dx%d", fc.fmt.pix.width, fc.fmt.pix.height, cw, ch);
	D->stride = fc.fmt.pix.bytesperline; D->ah = fc.fmt.pix.height;
	/* the references and the one being decoded: a picture waiting to be shown, or kept for the reshow, is most often a
	 * reference too (a stream whose frames all are), and when one is not and no buffer is free, dec_one lets it go. It
	 * was refs + 3: on the F133, a stream with 4 references at 960x544 took 7 pictures, ~8.3 MiB of the 16 MiB CMA beside
	 * the panel's 5.3, and the start stalled migrating the pages lent out of the CMA. Android Auto's 1 reference: 4, as
	 * before (on both screens). */
	D->ncap = sps.max_num_ref_frames + 1; if (D->ncap < 4) D->ncap = 4; if (D->ncap > MAXCAP) D->ncap = MAXCAP;
	struct v4l2_requestbuffers rb = { .count = NOUT, .type = V4L2_BUF_TYPE_VIDEO_OUTPUT, .memory = V4L2_MEMORY_MMAP };
	if (ioctl(D->vfd, VIDIOC_REQBUFS, &rb) || rb.count < NOUT) die("REQBUFS output: %s", strerror(errno));
	if (!(rb.capabilities & V4L2_BUF_CAP_SUPPORTS_REQUESTS)) die("the output queue has no request support");
	/* cached pictures where the kernel allows it (R4's cedrus patch): uncached, the CPU reads them at ~100 MB/s */
	rb = (struct v4l2_requestbuffers){ .count = D->ncap, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP,
					   .flags = V4L2_MEMORY_FLAG_NON_COHERENT };
#if VDEC_F133
	int rq = ioctl(D->vfd, VIDIOC_REQBUFS, &rb);   /* a short CMA gives fewer pictures, or none (ENOMEM) */
	if (rq || (int)rb.count < D->ncap)
		die("REQBUFS capture: %s, %u of %d pictures (CMA too small? dmesg)", rq ? strerror(errno) : "short", rq ? 0 : rb.count, D->ncap);
#else
	if (ioctl(D->vfd, VIDIOC_REQBUFS, &rb) || (int)rb.count < D->ncap) die("REQBUFS capture (%d buffers; CMA too small?): %s", D->ncap, strerror(errno));
#endif
	D->cached = !!(rb.flags & V4L2_MEMORY_FLAG_NON_COHERENT);
	for (int k = 0; k < NOUT + D->ncap; k++) {
		int isout = k < NOUT, i = isout ? k : k - NOUT;
		struct v4l2_buffer b = { .type = isout ? V4L2_BUF_TYPE_VIDEO_OUTPUT : V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i };
		if (ioctl(D->vfd, VIDIOC_QUERYBUF, &b)) die("QUERYBUF: %s", strerror(errno));
		if (!isout && b.length < (size_t)D->stride * D->ah * 3 / 2) die("capture buffer of %u bytes: the NV12 picture needs %d", b.length, D->stride * D->ah * 3 / 2);
		struct buf *x = isout ? &D->out[i] : &D->cap[i];
		x->n = b.length; x->p = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, D->vfd, b.m.offset);
		if (x->p == MAP_FAILED) die("mmap: %s", strerror(errno));
	}
	int ty[2] = { V4L2_BUF_TYPE_VIDEO_OUTPUT, V4L2_BUF_TYPE_VIDEO_CAPTURE };
	if (ioctl(D->vfd, VIDIOC_STREAMON, &ty[0]) || ioctl(D->vfd, VIDIOC_STREAMON, &ty[1])) die("STREAMON: %s", strerror(errno));
	if (ioctl(D->mfd, MEDIA_IOC_REQUEST_ALLOC, &D->rq)) die("MEDIA_IOC_REQUEST_ALLOC: %s", strerror(errno));
	if (fb_fd >= 0) {
#if VDEC_F133
		if (!scale_fused()) fb_scaled = realloc(fb_scaled, (size_t)rgn_w * rgn_h * 3 / 2);   /* the region, not the source size */
		if (!D->cached) D->fb_cram = malloc((size_t)D->stride * D->ah * 3 / 2);
		if ((!scale_fused() && !fb_scaled) || (!D->cached && !D->fb_cram)) die("out of memory (fb buffers)");
#else
		if (((long)rgn_x + rgn_w) * fb_line > fb_len || RGN_H * 4L > fb_line) die("the region is off /dev/fb0");   /* band_show writes there */
		fb_scaled = realloc(fb_scaled, (size_t)rgn_w * RGN_H * 3 / 2);   /* the region, not the source size */
		if (!D->cached) D->fb_cram = malloc((size_t)D->stride * D->ah * 3 / 2);
		if (!fb_scaled || (!D->cached && !D->fb_cram)) die("out of memory (fb buffers)");
#endif
	}
	fprintf(stderr, "spike-vdec: %d pictures, %s\n", D->ncap, D->cached ? "cached" : "uncached (copied out to show)");
}

/* show a decoded picture (last_ci) on the panel: rotate the rows the region needs into panel order, straight into the
 * framebuffer, from the capture buffer (copied out to cached RAM first when it is uncached). About 6 ms, with the
 * decode itself ~3 ms in hardware: the live stream shows each picture, paced (show_next), and drops the oldest waiting
 * only when it falls behind. */
/* one band of the region's rows: rotate them from the picture; an uncached one's rows (and their chroma rows) copied
 * out to cached RAM first */
/* Where a picture's columns go: the framebuffer's rows; or, under an edge glow (below), that glow's kept rows, from
 * which they reach the framebuffer blended once the picture is whole (glow_put). Drawn into the framebuffer first and
 * blended there after, as it was, each picture stood under its glow for the milliseconds between the two: the glow
 * flickered over a moving picture. Columns in 16s (the rotates' own steps). One span, the whole picture, with no glow. */
typedef struct { int xa, xb; uint8_t *dst; long line; } span_t;
static span_t span[3];
static int nspan;
static void glow_sync(int picture);
static void glow_put(void);
typedef struct { const dec_t *D; const uint8_t *cy, *cuv; uint8_t *yy, *uv; int sx, sy, y0, y1; } band_t;
static void *band_show(void *arg)
{
	const band_t *b = arg; size_t st = (size_t)b->D->stride;
	const uint8_t *y = b->cy, *uv = b->cuv;
	if (!b->D->cached) {
		memcpy(b->yy + (b->sy + b->y0) * st, b->cy + (b->sy + b->y0) * st, (size_t)(b->y1 - b->y0) * st);
		memcpy(b->uv + (b->sy + b->y0) / 2 * st, b->cuv + (b->sy + b->y0) / 2 * st, (size_t)(b->y1 - b->y0) / 2 * st);
		y = b->yy, uv = b->uv;
	}
	y += b->sy * st + b->sx, uv += b->sy / 2 * st + b->sx;
	for (const span_t *p = span; p < span + nspan; p++)
		if (p->xb > p->xa) rotate_band(y + p->xa, uv + p->xa, (int)st, p->xb - p->xa, rgn_h, p->dst, p->line, b->y0, b->y1);
	return NULL;
}
typedef struct { const uint8_t *y, *uv; int stride, sh, y0, y1; } scale_t;
static void *scale_band(void *arg)   /* one band of the region's rows: scaled up, then rotated as band_show does */
{
	const scale_t *s = arg;
#if VDEC_F133
	if (scale_fused()) {
		for (const span_t *p = span; p < span + nspan; p++)
			if (p->xb > p->xa)
				rotate_scaled_lanes(s->y, s->uv, s->stride, xmap + p->xa, s->sh, p->xb - p->xa, rgn_h, p->dst, p->line, s->y0, s->y1);
		return NULL;
	}
#endif
	scale_nv12(s->y, s->uv, s->stride, xmap, s->sh, rgn_w, rgn_h, fb_scaled, s->y0, s->y1);
	for (const span_t *p = span; p < span + nspan; p++)
		if (p->xb > p->xa)
			rotate_band(fb_scaled + p->xa, fb_scaled + (size_t)rgn_w * rgn_h + p->xa, rgn_w, p->xb - p->xa, rgn_h, p->dst, p->line, s->y0, s->y1);
	return NULL;
}
/* two bands of the region at once where there are two cores (the T113): the first on a thread, the second here (the
 * first here too, after it, if the thread cannot start). The F133's build asks first: one core does them in turn. */
static void two_bands(void *(*fn)(void *), void *first, void *second)
{
#if VDEC_F133
	static long ncpu;
	pthread_t th;
	if (!ncpu) ncpu = sysconf(_SC_NPROCESSORS_ONLN);
	if (ncpu > 1 && pthread_create(&th, NULL, fn, first) == 0) fn(second), pthread_join(th, NULL);
	else fn(first), fn(second);
#else
	pthread_t th; int threaded = pthread_create(&th, NULL, fn, first) == 0;
	fn(second);
	if (threaded) pthread_join(th, NULL); else fn(first);
#endif
}
static void fb_show(dec_t *D)
{
	if (D->last_ci < 0) return;
	double t = now();
	const uint8_t *cy = D->cap[D->last_ci].p, *cuv = cy + (size_t)D->stride * D->ah;
	uint8_t *yy = D->fb_cram, *uv = D->cached ? NULL : D->fb_cram + (size_t)D->stride * D->ah;
	int mid = rgn_h / 2 & ~7;   /* the two bands' split: in 8s for the NEON path (the Dash's 240; the F133's 264) */
	span[0] = (span_t){0, rgn_w, fb_rgn, fb_line}, nspan = 1;   /* (the glows': glow_sync, once the picture is sure to be drawn) */
	if (crop_w >= rgn_w && crop_h >= rgn_h) {   /* the region's window from the frame's middle, unscaled */
		int sx = ((crop_w - rgn_w) / 2 + crop_x) & ~1, sy = ((crop_h - rgn_h) / 2 + crop_y) & ~1;   /* even: NV12 */
		if (sx < 0 || sy < 0 || sx + rgn_w > D->stride || sy + rgn_h > D->ah) { D->last_ci = -1; return; }   /* parse_sps bounds it: belt and braces */
		band_t top = { D, cy, cuv, yy, uv, sx, sy, 0, mid }, bot = { D, cy, cuv, yy, uv, sx, sy, mid, rgn_h };
		if (fb_fd >= 0) glow_sync(1);   /* (not --stream-test's; after the checks: a picture refused leaves the glows as they are) */
		two_bands(band_show, &top, &bot);
	} else {   /* a smaller frame (AA's lower setting: 480p): its middle window of the region's shape (where the phone
	            * lays its UI out, aa.c), scaled up to fill the region without stretching; a band each, as above */
		if (crop_w > D->stride || crop_h > D->ah) { D->last_ci = -1; return; }
#if VDEC_F133
		/* up to 4s (the phone centres it in even margins), as the F133 receiver's AA_LOW_UH: 800 -> 452 there */
		int sw = crop_w, sh = (int)(((int64_t)crop_w * rgn_h + rgn_w - 1) / rgn_w + 3) & ~3;
#else
		int sw = crop_w, sh = (int)(((int64_t)crop_w * RGN_H + rgn_w - 1) / rgn_w + 3) & ~3;   /* up to 4s: 800 -> 332, aa.c's UI area */
#endif
		if (sh > crop_h) sh = crop_h & ~1, sw = (int)((int64_t)crop_h * rgn_w / rgn_h) & ~3;   /* a taller shape: its middle columns (aa.c's) */
		if (sw > crop_w) sw = crop_w & ~1;   /* (sh's rounding up can ask for a little more than the frame has) */
		if (sw < 2 || sh < 2) { D->last_ci = -1; return; }
		int sx = (crop_x + (crop_w - sw) / 2) & ~1, sy = (crop_y + (crop_h - sh) / 2) & ~1;   /* even: 4:2:0 */
		const uint8_t *sy0 = cy, *suv = cuv;
		if (!D->cached) memcpy(D->fb_cram, D->cap[D->last_ci].p, (size_t)D->stride * D->ah * 3 / 2), sy0 = yy, suv = uv;
		for (int ox = 0; ox < rgn_w; ox++) xmap[ox] = ox * sw / rgn_w;
		scale_t top = { sy0 + (size_t)sy * D->stride + sx, suv + (size_t)(sy / 2) * D->stride + sx, D->stride, sh, 0, mid }, bot = top;
		bot.y0 = mid, bot.y1 = rgn_h;
		if (fb_fd >= 0) glow_sync(1);
		two_bands(scale_band, &top, &bot);
	}
	if (fb_fd >= 0) glow_put();
	D->last_ci = -1; D->shown++; D->show_s += now() - t;
}

/* decode one already-parsed picture (slice bytes in *s); show it if this path shows every one; returns its capture index */
static int dec_one(dec_t *D, pic_t *p, nal_t *s)
{
	int poc = calc_poc(p);
	p->dp.top_field_order_cnt = p->dp.bottom_field_order_cnt = poc;
	fill_refs(p);
	int ci = -1;	/* a capture buffer that holds no reference, no picture waiting to be shown and not the reshow's */
	while (ci < 0) {   /* ncap = refs + 1: when the waiting or reshow pictures are not references */
		for (int k = 0; k < D->ncap && ci < 0; k++) {   /* too and fill the rest, they go: first the reshow's, then */
			int used = k == D->newest_ci;            /* the waiting ones, oldest first (the screen is behind) */
			for (int r = 0; r < nrefs; r++) used |= refs[r].cap == k;
			for (int j = 0; j < D->npend; j++) used |= D->pend[j] == k;
			if (!used) ci = k;
		}
		if (ci >= 0) break;
		if (D->newest_ci >= 0) D->newest_ci = -1;
		else if (D->npend) D->pend[0] = D->pend[1], D->npend--;
		else die("no free capture buffer (%d references in %d buffers)", nrefs, D->ncap);
	}
	if (s->n > D->out[D->frames % NOUT].n) die("slice of %zu bytes > output buffer", s->n);
	memcpy(D->out[D->frames % NOUT].p, s->p, s->n);
	struct v4l2_ext_control cc[] = {
		{ .id = V4L2_CID_STATELESS_H264_SPS, .size = sizeof sps, .ptr = &sps },
		{ .id = V4L2_CID_STATELESS_H264_PPS, .size = sizeof pps, .ptr = &pps },
		{ .id = V4L2_CID_STATELESS_H264_DECODE_PARAMS, .size = sizeof p->dp, .ptr = &p->dp },
		{ .id = V4L2_CID_STATELESS_H264_SLICE_PARAMS, .size = sizeof p->sl, .ptr = &p->sl },
	};
	struct v4l2_ext_controls cs = { .which = V4L2_CTRL_WHICH_REQUEST_VAL, .count = 4, .request_fd = D->rq, .controls = cc };
	if (ioctl(D->vfd, VIDIOC_S_EXT_CTRLS, &cs)) die("frame %d: controls: %s (error_idx %u)", D->frames, strerror(errno), cs.error_idx);
	uint64_t ts = (uint64_t)(D->frames + 1) * 1000;	/* ns, as v4l2_timeval_to_ns() makes it */
	struct v4l2_buffer bo = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT, .memory = V4L2_MEMORY_MMAP, .index = D->frames % NOUT,
		.bytesused = s->n, .flags = V4L2_BUF_FLAG_REQUEST_FD, .request_fd = D->rq };
	bo.timestamp.tv_sec = (D->frames + 1) / 1000000; bo.timestamp.tv_usec = (D->frames + 1) % 1000000;
	struct v4l2_buffer bc = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = ci };
	if (ioctl(D->vfd, VIDIOC_QBUF, &bo) || ioctl(D->vfd, VIDIOC_QBUF, &bc)) die("QBUF: %s", strerror(errno));
	if (ioctl(D->rq, MEDIA_REQUEST_IOC_QUEUE)) die("MEDIA_REQUEST_IOC_QUEUE: %s", strerror(errno));
	struct pollfd pf = { .fd = D->rq, .events = POLLPRI };
	if (poll(&pf, 1, 2000) != 1) die("frame %d: the video engine did not finish within 2 s", D->frames);
	if (ioctl(D->vfd, VIDIOC_DQBUF, &bo) || ioctl(D->vfd, VIDIOC_DQBUF, &bc)) die("DQBUF: %s", strerror(errno));
	int bad = !!(bc.flags & V4L2_BUF_FLAG_ERROR);	/* the engine flagged the picture: counted, not shown live */
	D->errors += bad;
	if (ioctl(D->rq, MEDIA_REQUEST_IOC_REINIT)) die("MEDIA_REQUEST_IOC_REINIT: %s", strerror(errno));
	if (p->ref) add_ref(p, ts, poc, ci);
	D->frames++;
	if (!bad) D->newest_ci = ci;	/* decode order, not POC order: fine for the display (AA sends IPPP, no reorder) */
	if (fb_fd >= 0 && D->show_each) D->last_ci = ci, fb_show(D);
	else if (fb_fd >= 0 && !bad) {   /* the live stream: in the queue to show; when it is full (the screen behind), the oldest is dropped */
		if (D->npend == 2) D->pend[0] = D->pend[1], D->npend = 1;
		D->pend[D->npend++] = ci;
	}
	return ci;
}

static void dec_free(dec_t *D)
{
	free(D->fb_cram);
	close(D->rq); close(D->vfd); close(D->mfd);
	for (int k = 0; k < NOUT; k++) munmap(D->out[k].p, D->out[k].n);
	for (int k = 0; k < D->ncap; k++) munmap(D->cap[k].p, D->cap[k].n);
}

static int decode(const char *file, int verify, int do_rotate)
{
	size_t n; uint8_t *d = load(file, &n); split(d, n);
	have_sps = have_pps = 0; nrefs = 0; prev_ref_fn = -1;
	pic_t p; nal_t s;
	if (next_pic(0, &p, &s) < 0) die("%s: no picture", file);	/* parse the SPS so dec_setup has the size */
	dec_t D; dec_setup(&D, 1);
	FILE *crc = NULL; char crcname[512];
	if (verify) { snprintf(crcname, sizeof crcname, "%.*s.crc", (int)(strlen(file) - 5), file); crc = fopen(crcname, "r"); }
	unsigned long long b0, a0, b1, a1; cpu_sys(&b0, &a0);
	double t0 = now(), c0s = cpu_self();
	int i = 0, bad = 0, checked = 0, last_cap = 0;
	have_sps = have_pps = 0; nrefs = 0; prev_ref_fn = -1;
	while ((i = next_pic(i, &p, &s)) >= 0) {
		int ci = dec_one(&D, &p, &s);
		if (crc) {
			const uint8_t *y = D.cap[ci].p, *uv = y + (size_t)D.stride * D.ah; uint32_t v = 0, want;
			for (int r = 0; r < crop_h; r++) v = crc32_buf(v, y + (size_t)(crop_y + r) * D.stride + crop_x, crop_w);
			for (int r = 0; r < crop_h / 2; r++) v = crc32_buf(v, uv + (size_t)(crop_y / 2 + r) * D.stride + crop_x, crop_w);
			if (fscanf(crc, "%x", &want) == 1) { checked++; if (v != want) { if (!bad) printf("  frame %d: CRC %08x, reference %08x\n", D.frames - 1, v, want); bad++; } }
		}
		last_cap = ci;
	}
	double t = now() - t0, c = cpu_self() - c0s; cpu_sys(&b1, &a1);
	if (!verify)
		printf("DECODE %s: %dx%d %s, %d frames in %.2f s = %.1f fps; CPU: this process %.0f%% of one core, system %.0f%% busy (all cores); buffer errors %d\n",
		       file, crop_w, crop_h, pps.flags & V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE ? "CABAC" : "CAVLC", D.frames, t, D.frames / t,
		       100 * c / t, a1 > a0 ? 100.0 * (b1 - b0) / (a1 - a0) : 0, D.errors);
	else if (crc)
		printf("VERIFY %s: %d/%d frames bit-exact with the software decode%s\n", file, checked - bad, checked, bad ? " (MISMATCH)" : "");
	else
		printf("VERIFY %s: no %s, skipped\n", file, crcname);
#if VDEC_F133
	if (do_rotate && crop_w >= rgn_w && crop_h >= rgn_h) {   /* the region's window (--region), from the frame's middle */
		size_t sx = ((crop_w - rgn_w) / 2 + crop_x) & ~1, sy = ((crop_h - rgn_h) / 2 + crop_y) & ~1, st = D.stride;
		size_t yo = sy * st + sx, uo = st * D.ah + sy / 2 * st + sx, sz = st * D.ah * 3 / 2;
		const uint8_t *p = D.cap[last_cap].p;
		rotate_bench("from the decoded buffer (V4L2 mmap)", p + yo, p + uo, D.stride, rgn_w, rgn_h, 0);
		uint8_t *m = malloc(sz); if (!m) die("out of memory"); memcpy(m, p, sz);
		rotate_bench("from a copy in cached RAM", m + yo, m + uo, D.stride, rgn_w, rgn_h, 0);
		free(m);
	}
#else
	if (do_rotate && crop_w == 1280 && crop_h == 480) {
		rotate_bench("from the decoded buffer (V4L2 mmap)", D.cap[last_cap].p, D.stride, crop_w, crop_h, 0);
		size_t sz = (size_t)D.stride * D.ah * 3 / 2; uint8_t *m = malloc(sz); memcpy(m, D.cap[last_cap].p, sz);
		rotate_bench("from a copy in cached RAM", m, D.stride, crop_w, crop_h, 0); free(m);
	}
#endif
	if (crc) fclose(crc);
	int rc = D.errors || bad;
	dec_free(&D);
	free(d);
	return rc;
}

/* ---- live stream: decode an Annex-B H.264 elementary stream (what the AA video channel carries) to the panel ---- */
static int need_idr;	/* an SPS changed mid-stream: its pictures wait for the next IDR (held frames are of the old one) */
static void process_nal(const uint8_t *p, size_t n, dec_t *D, int *set)
{
	if (!n) return;
	int t = p[0] & 0x1f, r = (p[0] >> 5) & 3;
	size_t full = t == 7 || t == 8;
	br_t b = { rbsp, unescape(p, n, rbsp, full ? sizeof rbsp : 512), 8 };
	if (t == 7) {
		struct v4l2_ctrl_h264_sps old = sps; int had = have_sps;
		parse_sps(&b);
		if (had && memcmp(&old, &sps, sizeof sps) && !need_idr) need_idr = 1;   /* a wait under way keeps its count */
		if (*set && (16 * (sps.pic_width_in_mbs_minus1 + 1) != D->cw || 16 * (sps.pic_height_in_map_units_minus1 + 1) != D->ch))
			die("SPS changed the picture size mid-stream (%dx%d set up)", D->cw, D->ch);   /* the engine's buffers are for it */
		if (*set && ((old.flags ^ sps.flags) & V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE))   /* cedrus sizes each buffer's */
			die("SPS changed direct_8x8_inference mid-stream (the engine's buffers are sized for it)");   /* MV area for it */
		if (*set && (int)sps.max_num_ref_frames + 1 > D->ncap)
			die("SPS asks for %d reference frames mid-stream (%d buffers set up)", (int)sps.max_num_ref_frames, D->ncap);
	} else if (t == 8) parse_pps(&b);
	else if (t == 1 || t == 5) {
		if (!have_sps || !have_pps) return;	/* joined mid-stream: wait for the next SPS/PPS before decoding */
		if (need_idr && t != 5) {   /* (a stream that never sends one would freeze the picture for good) */
			if (++need_idr > 60) die("no IDR within 60 slices of a changed SPS");
			return;
		}
		if (!*set) { dec_setup(D, 0); *set = 1; }
		pic_t p2; nal_t s = { p, n };
		parse_slice(&b, t, r, &p2);
		if (p2.redundant) return;	/* a copy: never the IDR a new SPS waits for */
		need_idr = 0;
		dec_one(D, &p2, &s);
	} else if (t >= 2 && t <= 4) die("data partitioning (NAL type %d): not in this spike decoder", t);
}

/* process every complete NAL in buf[0..len) (one ending where the next start code begins); keep the last, possibly
 * partial, NAL unless at EOF. Returns how many bytes may be dropped from the front. */
static size_t stream_nals(uint8_t *buf, size_t len, dec_t *D, int *set, int eof, size_t *scan)
{
	size_t prev = (size_t)-1, last = (size_t)-1, i = 0;
	/* The caller keeps the pending NAL at buf[0] (its start code) and buf[0..*scan) is already scanned: resume
	 * there instead of rescanning a large NAL on every read (quadratic in its size). */
	if (*scan > 3 && len >= 3 && !buf[0] && !buf[1] && buf[2] == 1) prev = last = 0, i = *scan - 3;
	for (; i + 3 <= len; i++) {
		if (buf[i] || buf[i + 1] || buf[i + 2] != 1) continue;
		if (prev != (size_t)-1) {
			size_t e = i; while (e > prev + 3 && !buf[e - 1]) e--;	/* trim the trailing zeros of the start code */
			process_nal(buf + prev + 3, e - (prev + 3), D, set);
		}
		prev = i; last = i; i += 2;
	}
	*scan = len;
	if (eof && last != (size_t)-1) {
		size_t e = len; while (e > last + 3 && !buf[e - 1]) e--;
		process_nal(buf + last + 3, e - (last + 3), D, set);
		return len;
	}
	return last == (size_t)-1 ? 0 : last;	/* keep from the last start code: its NAL may still be arriving */
}

/* The dash UI raises this while it shows the picture (ui/project_region.h PJ_VISIBLE): over the settings, the car panel
 * or a dash the user went back to, the decoder draws nothing (a tap there must not land on a "map" over other buttons). */
#define PJ_VISIBLE "/run/dash-pj-visible"
#define PJ_FPS "/run/dash-pj-fps"   /* the pictures shown each second, for the dash (ui/project_region.h: under the AA word) */
/* The least time between two pictures shown: about the panel's own frame (its glass shows 30 a second, whatever the
 * display link's 60), so nearly every picture is seen: a backlog drains by the glass skipping about one in ten. WiFi
 * often delivers a clump of them together: shown this far apart rather than all but the newest dropped; a 30 fps stream
 * keeps up with a little room for its jitter. */
#define SHOW_GAP 0.030
/* The picture's edge glows (ui/project_region.h PJ_GLOW, PJ_GLOW_R: "RRGGBB W A X": the dash's blind spot / indicator
 * colour; W the pixels it fades over; A how far in the housing hides the canvas's side at its top row, none at its foot
 * (the Dash's slant; 0 or left out: a straight edge); X how many of the canvas's columns from that side the UI's own
 * glow covers (left out: up to the picture)), blended over the picture's left / right edge as the rest of the dash's
 * own glow (its glow_make): 75 % of the colour at the visible edge and under the housing, fading to nothing over W, the
 * edge A * (1 - (y + 0.5) / H) in at canvas row y. One strength a column all the way down (a band from the picture's
 * edge) was the F133's straight edge; on the Dash it stood out from the slanted glow beside it. Only this program
 * draws on the picture. A landscape column is a framebuffer row here. A picture that starts a few columns past X
 * (CarPlay's, narrower than the split's region) leaves a gap neither draws: blended here too. Those are the UI's
 * pixels, and it paints them again when it likes (the split's first frame, after this program's first picture): each
 * is kept and blended, and at every look after that one still as it was blended is left, any other is the UI's new
 * paint, kept and blended in its turn; put back, when the glow goes or changes, only where it is still as blended. The
 * picture's rows under a glow are kept and put back when it goes or changes (reading the mapping back is as fast as
 * RAM: 0.35 ms for the F133's 131 x 540); a picture shown since needs none of its own put back. */
#ifndef PJ_GLOW   /* (test_glow.c names its own) */
#define PJ_GLOW "/run/dash-pj-glow"
#define PJ_GLOW_R "/run/dash-pj-glow-r"
#endif
/* a glow's strengths, of 256: n canvas columns, the first d0 from the canvas's side, each over h rows in the
 * framebuffer's order (its i is canvas row y0 + h - 1 - i) on a canvas ch tall */
static void glow_map(uint8_t *m, int n, int h, int d0, int y0, int w, int a, int ch)
{
	for (int i = 0; i < h; i++) {
		float edge = a * (1 - (y0 + h - 1 - i + 0.5f) / ch);
		for (int x = 0; x < n; x++) {
			float t = (d0 + x + 0.5f - edge) / w;
			m[(size_t)x * h + i] = (uint8_t)(t <= 0 ? 192 : t >= 1 ? 0 : 192 * (1 - t) + 0.5f);
		}
	}
}
/* one framebuffer row of a glow: d = s under the glow (m: its strengths along the row; d may be s) */
static void glow_blend(uint8_t *d, const uint8_t *s, const uint8_t *m, int h, int rgb)
{
	int b = rgb & 255, g = rgb >> 8 & 255, r = rgb >> 16 & 255;
	for (int i = 0; i < h; i++, d += 4, s += 4) {   /* BGRx */
		int a = m[i], na = 256 - a;
		if (!a) { if (d != s) memcpy(d, s, 4); continue; }
		d[0] = (uint8_t)((s[0] * na + b * a) >> 8), d[1] = (uint8_t)((s[1] * na + g * a) >> 8), d[2] = (uint8_t)((s[2] * na + r * a) >> 8), d[3] = s[3];
	}
}
/* a glow's framebuffer rows j0..j1-1 (base its first, of n; kept and mapped in that order, the map by the column's
 * place from the canvas's side: the right glow's rows run the other way, flip) blended where they are (on: what was
 * there kept), or put back */
static void glow_rows(uint8_t *base, long line, int h, int j0, int j1, int n, int flip, int rgb, uint8_t *keep, const uint8_t *map, int on)
{
	size_t len = (size_t)h * 4;
	for (int j = j0; j < j1; j++) {
		uint8_t *p = base + j * line;
		if (!on) { memcpy(p, keep + j * len, len); continue; }
		memcpy(keep + j * len, p, len);
		glow_blend(p, p, map + (size_t)(flip ? n - 1 - j : j) * h, h, rgb);
	}
}
/* each side's: nr of the picture's columns (in 16s) and gap columns outside it, towards the canvas's side: its rows
 * (base the first) are the gap's then the picture's on the left, the picture's then the gap's on the right */
static struct glow { uint8_t *keep, *map, *base; int on, gap_on, use, rgb, w, a, gap, nr; } glow[2];   /* the left, the right */
/* a glow's gap rows, the UI's pixels (kept: gap_on, what was under each). on: a pixel still as it was blended stays,
 * any other (none kept yet: all) is kept and blended; off: one still as blended gets what was under it back */
static void gap_rows(struct glow *g, int s, int h, int on)
{
	int n = g->gap + g->nr, g0 = s ? g->nr : 0, cb = g->rgb & 255, cg = g->rgb >> 8 & 255, cr = g->rgb >> 16 & 255;
	for (int j = g0; j < g0 + g->gap; j++) {
		uint8_t *p = g->base + j * fb_line, *k = g->keep + (size_t)j * h * 4;
		const uint8_t *m = g->map + (size_t)(s ? n - 1 - j : j) * h;
		for (int i = 0; i < h; i++, p += 4, k += 4) {   /* BGRx, as glow_blend */
			int a = m[i], na = 256 - a;
			if (g->gap_on && p[0] == (uint8_t)((k[0] * na + cb * a) >> 8) && p[1] == (uint8_t)((k[1] * na + cg * a) >> 8)
			    && p[2] == (uint8_t)((k[2] * na + cr * a) >> 8)) {
				if (!on) memcpy(p, k, 4);
				continue;
			}
			if (!on) continue;   /* the UI's since: left as it is */
			memcpy(k, p, 4);
			p[0] = (uint8_t)((k[0] * na + cb * a) >> 8), p[1] = (uint8_t)((k[1] * na + cg * a) >> 8), p[2] = (uint8_t)((k[2] * na + cr * a) >> 8);
		}
	}
	g->gap_on = on;
}
/* The glows as the dash asks for them now. picture: one is about to be drawn whole (fb_show): each glow wanted takes
 * its columns of it into its kept rows (span) and glow_put blends them into the framebuffer after. Else (a still
 * picture): a glow that came is blended over its rows as they are, one that went or changed has them put back. */
static void glow_sync(int picture)
{
#if VDEC_F133
	int ry = rgn_y;
#else
	int ry = 0;
#endif
	size_t len = (size_t)rgn_h * 4;
	for (int s = 0; s < 2; s++) {
		struct glow *g = &glow[s];
		unsigned rgb = 0; int w = 0, a = 0, ux = -1, want = 0;
		FILE *f = fopen(s ? PJ_GLOW_R : PJ_GLOW, "r");
		if (f) want = fscanf(f, "%x %d %d %d", &rgb, &w, &a, &ux) >= 2 && w > 0 && w <= 512 && a >= 0 && a <= 512, fclose(f);
		int d0 = s ? cv_w - rgn_x - rgn_w : rgn_x;   /* the picture's edge: how far from the canvas's side */
		int gap = want && ux >= 0 && ux < d0 && d0 - ux <= 16 ? d0 - ux : 0;   /* the UI's own stops short of the picture */
		int nr = want ? a + w - a * (2 * ry + 1) / (2 * cv_h) - d0 : 0;   /* the picture's columns it reaches: its top row's (rounded up) */
		nr = nr <= 0 ? 0 : (nr + 15) & ~15;
		if (nr > (rgn_w / 2 & ~15)) nr = rgn_w / 2 & ~15;
		if (!nr) want = 0, gap = 0;
		int same = want && (int)rgb == g->rgb && w == g->w && a == g->a && gap == g->gap && nr == g->nr, n = g->gap + g->nr;
		int r0 = s ? 0 : g->gap;   /* the first of the picture's rows (the gap's: before them on the left, after on the right) */
		if (g->on && !picture && !same) glow_rows(g->base, fb_line, rgn_h, r0, r0 + g->nr, n, s, 0, g->keep, NULL, 0);
		if (picture || !same) g->on = 0;   /* (a picture: its columns are drawn again; the gap's are not its to draw) */
		if (g->gap_on && !same) gap_rows(g, s, rgn_h, 0);
		g->use = 0;
		if (!want) continue;
		if (!same) {
			n = gap + nr;
			uint8_t *k = realloc(g->keep, n * len), *m = realloc(g->map, (size_t)n * rgn_h);
			if (k) g->keep = k;
			if (m) g->map = m;
			if (!k || !m) { g->nr = g->gap = g->w = 0; continue; }   /* (no memory: none this time, asked again at the next) */
			g->rgb = (int)rgb, g->w = w, g->a = a, g->gap = gap, g->nr = nr;
			g->base = fb_rgn + (s ? (long)(rgn_w - nr) : -(long)gap) * fb_line;
			glow_map(m, n, rgn_h, d0 - gap, ry, w, a, cv_h);
			r0 = s ? 0 : gap;
		}
		if (g->gap) gap_rows(g, s, rgn_h, 1);   /* at every look: what the UI painted there since is taken in */
		if (picture) g->use = 1;
		else if (!g->on) glow_rows(g->base, fb_line, rgn_h, r0, r0 + g->nr, n, s, g->rgb, g->keep, g->map, 1), g->on = 1;
	}
	if (!picture) return;
	int x0 = glow[0].use ? glow[0].nr : 0, x1 = rgn_w - (glow[1].use ? glow[1].nr : 0);   /* (each half the picture at most) */
	nspan = 0;
	if (glow[0].use) span[nspan++] = (span_t){0, x0, glow[0].keep + glow[0].gap * len, (long)len};
	span[nspan++] = (span_t){x0, x1, fb_rgn + (size_t)x0 * fb_line, fb_line};
	if (glow[1].use) span[nspan++] = (span_t){x1, rgn_w, glow[1].keep, (long)len};
}
static void glow_put(void)   /* the picture's columns under each glow: from its kept rows into the framebuffer, blended */
{
	size_t len = (size_t)rgn_h * 4;
	for (int s = 0; s < 2; s++) {
		struct glow *g = &glow[s];
		if (!g->use) continue;
		int n = g->gap + g->nr, r0 = s ? 0 : g->gap;
		for (int j = r0; j < r0 + g->nr; j++)
			glow_blend(g->base + j * fb_line, g->keep + j * len, g->map + (size_t)(s ? n - 1 - j : j) * rgn_h, rgn_h, g->rgb);
		g->use = 0, g->on = 1;
	}
}
static void show_next(dec_t *D, double *last_show_t, int *vis, double *reshow_at)   /* the oldest waiting, in its turn */
{
	if (!D->npend || now() - *last_show_t < SHOW_GAP) return;
	int v = access(PJ_VISIBLE, F_OK) == 0;
	if (v && !*vis) *reshow_at = now() + 0.25;   /* just shown again: drawn now, and again after the UI's repaint */
	*vis = v;
	if (!v) {   /* not on screen: nothing to catch up on (newest_ci is shown when it comes back); the UI's there now */
		D->npend = 0, glow[0].on = glow[1].on = 0;   /* (a gap's pixels tell by themselves what the UI painted since) */
		return;
	}
	D->last_ci = D->pend[0], D->pend[0] = D->pend[1], D->npend--;
	*last_show_t = now(), fb_show(D);   /* the gap from this show's start: its own time counts in it (the glows: drawn with it) */
	if (*reshow_at && *last_show_t >= *reshow_at) *reshow_at = 0;   /* drawn after the UI's repaint: no reshow needed */
}
static int decode_stream(int fd)
{
	have_sps = have_pps = 0; nrefs = 0; prev_ref_fn = -1; need_idr = 0;
	dec_t D; int set = 0;
	size_t cap = 1u << 20, len = 0; uint8_t *buf = malloc(cap);
	if (!buf) die("out of memory");
	size_t scan = 0;
	double next_stat = now() + 5, last_show_t = 0, reshow_at = 0; int last_frames = 0, last_shown = 0, vis = 0; double last_show_s = 0;
#if VDEC_F133
	double next_fps = now() + 1, t_start = now(); int fps_shown = 0;
#else
	double next_fps = now() + 1; int fps_shown = 0;
#endif
	for (;;) {
		if (set && fb_fd >= 0 && now() >= next_fps) {   /* each second (the loop wakes every 40 ms at least): the pictures shown */
			FILE *f = fopen(PJ_FPS ".new", "w");
			if (f) fprintf(f, "%d\n", D.shown - fps_shown), fclose(f), rename(PJ_FPS ".new", PJ_FPS);
			fps_shown = D.shown, next_fps += 1;
			if (next_fps < now()) next_fps = now() + 1;
		}
		if (cap - len < 65536) {   /* a NAL this large is not a 720p picture: refuse rather than grow without end */
			if (cap >= (2u << 20)) die("over 2 MB without a complete NAL");   /* dec_one takes at most 1 MB */
			cap *= 2; buf = realloc(buf, cap); if (!buf) die("out of memory");
		}
		struct pollfd in = { .fd = fd, .events = POLLIN };
		int tmo = 40;   /* the loop wakes at least every 40 ms (the glows follow the flasher), and in time for the next picture waiting to be shown */
		if (set && D.npend) { double w = last_show_t + SHOW_GAP - now(); tmo = w <= 0 ? 0 : (int)(w * 1000) + 1; }
		if (set && poll(&in, 1, tmo) == 0) {   /* no input now: a picture's turn, or the UI brought the picture back */
			int v = access(PJ_VISIBLE, F_OK) == 0;
			if (v && !vis) reshow_at = now() + 0.25;   /* after the UI's own repaint of the split, which would cover it */
			if (!v) reshow_at = 0;
			/* a still picture drawn again each second: what the UI painted over it since (a first split frame slower
			 * than the 0.25 s above, a toast) goes within a second, also when the phone sends nothing new (one may send
			 * a picture only when its screen changes) */
			if (v && !reshow_at && now() - last_show_t >= 1.0) reshow_at = now();
			if (fb_fd >= 0 && v && reshow_at && now() >= reshow_at && D.newest_ci >= 0) {   /* (not --stream-test) */
				D.last_ci = D.newest_ci; last_show_t = now(); fb_show(&D); reshow_at = 0, D.npend = 0;
			}
			if (!v) glow[0].on = glow[1].on = 0;   /* the picture away: the UI's there now, nothing of ours to put back */
			/* a still picture: the glow comes and goes on it. Not while a reshow is due (the split just back: the
			 * UI's own paint is there, or about to be, not the picture) */
			else if (fb_fd >= 0 && D.shown && !reshow_at) glow_sync(0);
			vis = v;
			show_next(&D, &last_show_t, &vis, &reshow_at);
			continue;
		}
		ssize_t r = read(fd, buf + len, cap - len);
		if (r < 0) { if (errno == EINTR) continue; die("read: %s", strerror(errno)); }
		if (r == 0) {	/* EOF: the last NAL; drawn only where the picture is shown */
			stream_nals(buf, len, &D, &set, 1, &scan);
			if (set && D.npend && access(PJ_VISIBLE, F_OK) == 0) D.last_ci = D.pend[D.npend - 1], fb_show(&D);
			break;
		}
		len += r;
		size_t used = stream_nals(buf, len, &D, &set, 0, &scan);
		if (used) { memmove(buf, buf + used, len - used); len -= used; scan -= used; }
		if (set) show_next(&D, &last_show_t, &vis, &reshow_at);
		if (set && now() >= next_stat) {	/* the live picture's health: decoded vs shown, cost of showing */
			int sh = D.shown - last_shown;
			fprintf(stderr, "spike-vdec: 5 s: %d decoded, %d shown, %.1f ms per show\n", D.frames - last_frames, sh,
				sh ? (D.show_s - last_show_s) * 1000 / sh : 0.0);
			last_frames = D.frames; last_shown = D.shown; last_show_s = D.show_s; next_stat = now() + 5;
		}
	}
	free(buf);
#if VDEC_F133
	if (set && fb_fd >= 0 && D.shown)   /* the stream's end: its totals (a short stream ends before its first 5 s line) */
		fprintf(stderr, "spike-vdec: end: %d decoded, %d shown, %.1f ms per show\n", D.frames, D.shown, D.show_s * 1000 / D.shown);
	if (fb_fd >= 0) unlink(PJ_FPS);
	else printf("STREAM %d pictures decoded in %.2f s = %.1f fps, %d flagged by the engine\n", set ? D.frames : 0, now() - t_start,
		    set && now() > t_start ? D.frames / (now() - t_start) : 0.0, set ? D.errors : 0);
#else
	unlink(PJ_FPS);
#endif
	if (set) dec_free(&D);
	return 0;
}

int main(int argc, char **argv)
{
#if VDEC_F133
	if (getenv("SPIKE_BAND") && atoi(getenv("SPIKE_BAND")) >= 2) lanes_band = atoi(getenv("SPIKE_BAND")) & ~1;
	for (int i = 1; i < argc; i++) {   /* --region X W (the Dash: Y 0, the panel's height) or X Y W H, after any mode */
		if (strcmp(argv[i], "--region")) continue;
		int k = i + 4 < argc && argv[i + 3][0] >= '0' && argv[i + 3][0] <= '9' && argv[i + 4][0] >= '0' && argv[i + 4][0] <= '9' ? 4 : 2;
		if (i + k >= argc) die("--region X W | --region X Y W H");
		if (k == 4) rgn_x = atoi(argv[i + 1]), rgn_y = atoi(argv[i + 2]), rgn_w = atoi(argv[i + 3]), rgn_h = atoi(argv[i + 4]);
		else rgn_x = atoi(argv[i + 1]), rgn_w = atoi(argv[i + 2]);
		if (rgn_x < 0 || rgn_y < 0 || rgn_w < 16 || rgn_h < 16 || rgn_w % 2 || rgn_h % 2 || rgn_w > 1920)
			die("--region %d %d %d %d: not a region (even sizes)", rgn_x, rgn_y, rgn_w, rgn_h);   /* fb_open: on the canvas */
		memmove(argv + i, argv + i + k + 1, (size_t)(argc - i - k) * sizeof *argv);   /* (with argv[argc], NULL) */
		argc -= k + 1, i--;
	}
#endif
	if (argc > 1 && !strcmp(argv[1], "--info")) return info();
	if (argc > 2 && !strcmp(argv[1], "--parse")) return parse_only(argv[2]);
	if (argc > 1 && !strcmp(argv[1], "--rotate")) {	/* the show path's rotate: checked against the plain C, timed */
		{   /* the picture's edge glows: 75 % of the colour at the edge, fading to nothing, only the picture's pixels (not
		     * the row past them), and the rows put back as they were */
			enum { GW = 8, GH = 6, GL = GH * 4 + 8 };
			uint8_t f[GW * GL], was[GW * GL], k[GW * GH * 4], m[GW * GH];
			for (size_t q = 0; q < sizeof f; q++) f[q] = was[q] = (uint8_t)(q * 37 + 11);
			glow_map(m, GW, GH, 0, 0, GW, 0, GH);   /* a straight edge (the F133's): one strength a column */
			glow_rows(f, GL, GH, 0, GW, GW, 0, 0xE23D3D, k, m, 1);
			for (int x = 0; x < GW; x++) {
				int a = (192 * (2 * (GW - x) - 1) + GW) / (2 * GW);   /* 192 * (1 - (x + 0.5) / W), rounded */
				const uint8_t *p = f + x * GL, *o = was + x * GL;
				for (int i = 0; i < GH; i++) if (m[x * GH + i] != a) die("--rotate: the straight glow's strength is off in column %d", x);
				if (p[0] != (o[0] * (256 - a) + 0x3D * a) >> 8 || p[1] != (o[1] * (256 - a) + 0x3D * a) >> 8 ||
				    p[2] != (o[2] * (256 - a) + 0xE2 * a) >> 8 || p[3] != o[3] || memcmp(p + GH * 4, o + GH * 4, 8))
					die("--rotate: the left glow's blend is wrong in row %d", x);
			}
			if (m[0] < 170 || m[(GW - 1) * GH] > 16) die("--rotate: the left glow's strength is off");
			glow_rows(f, GL, GH, 0, GW, GW, 0, 0, k, NULL, 0);
			if (memcmp(f, was, sizeof f)) die("--rotate: the rows under the left glow are not put back");
			/* the right glow: the same strengths from the picture's last row back, the rows before it untouched */
			enum { RW = 2 * GW };   /* a picture of 2 W rows: the glow fills its right half */
			uint8_t r2[RW * GL], rwas[RW * GL];
			for (size_t q = 0; q < sizeof r2; q++) r2[q] = rwas[q] = (uint8_t)(q * 29 + 5);
			glow_rows(r2 + (size_t)GW * GL, GL, GH, 0, GW, GW, 1, 0xE23D3D, k, m, 1);
			if (memcmp(r2, rwas, (size_t)GW * GL)) die("--rotate: the right glow drew on the picture's left half");
			for (int x = 0; x < GW; x++) {
				int a = m[x * GH];
				const uint8_t *p = r2 + (size_t)(RW - 1 - x) * GL, *o = rwas + (size_t)(RW - 1 - x) * GL;
				if (p[2] != (o[2] * (256 - a) + 0xE2 * a) >> 8) die("--rotate: the right glow's blend is wrong in row %d", x);
			}
			glow_rows(r2 + (size_t)GW * GL, GL, GH, 0, GW, GW, 1, 0, k, NULL, 0);
			if (memcmp(r2, rwas, sizeof r2)) die("--rotate: the rows under the right glow are not put back");
			/* the Dash's slant: the housing hides 4 columns at the canvas's top row, none at its foot; a picture 2
			 * columns in. The framebuffer's i runs up the canvas: its last is the top row */
			glow_map(m, GW, GH, 2, 0, GW, 4, GH);
			for (int x = 0; x < GW; x++)
				for (int i = 0; i < GH; i++) {
					float t = (2 + x + 0.5f - 4 * (1 - (GH - 1 - i + 0.5f) / GH)) / GW;
					int a = t <= 0 ? 192 : t >= 1 ? 0 : (int)(192 * (1 - t) + 0.5f), got = m[x * GH + i];
					if (got != a || got > 192 || (i && got < m[x * GH + i - 1]) || (x && got > m[(x - 1) * GH + i]))
						die("--rotate: the slanted glow is wrong at column %d, row %d", x, i);
				}
			if (m[GH - 1] != 192 || m[0] >= 192) die("--rotate: the slanted glow is not full under the housing, or is at the foot");
			/* a gap's rows (the UI's pixels) and the picture's, blended and put back apart */
			struct glow tg = { .keep = k, .map = m, .base = f, .rgb = 0xE23D3D, .gap = 2, .nr = GW - 2 };
			long line0 = fb_line;
			fb_line = GL;
			gap_rows(&tg, 0, GH, 1), glow_rows(f, GL, GH, 2, GW, GW, 0, 0xE23D3D, k, m, 1);
			glow_rows(f, GL, GH, 2, GW, GW, 0, 0, k, NULL, 0);
			if (memcmp(f + 2 * GL, was + 2 * GL, sizeof f - 2 * GL) || !memcmp(f, was, 2 * GL)) die("--rotate: the picture's rows back, the gap's left");
			/* a gap pixel the UI paints again (the top row's, full strength): blended at the next look, the others as
			 * they are (not blended twice); painted once more, it is left as the UI's when the glow goes */
			uint8_t g1[2 * GL], *px = f + (GH - 1) * 4, ui[4] = { 9, 99, 199, 255 }, ui2[4] = { 250, 150, 50, 255 };
			memcpy(g1, f, sizeof g1), memcpy(px, ui, 4);
			gap_rows(&tg, 0, GH, 1);
			if (px[0] != (9 * 64 + 0x3D * 192) >> 8 || px[1] != (99 * 64 + 0x3D * 192) >> 8 || px[2] != (199 * 64 + 0xE2 * 192) >> 8)
				die("--rotate: the UI's new paint in the gap is not blended");
			memcpy(g1 + (GH - 1) * 4, px, 4);
			if (memcmp(f, g1, sizeof g1)) die("--rotate: the gap's other pixels changed at a second look");
			memcpy(px, ui2, 4), memcpy(was + (GH - 1) * 4, ui2, 4);
			gap_rows(&tg, 0, GH, 0);
			if (memcmp(f, was, sizeof f) || tg.gap_on) die("--rotate: the gap's rows are not put back, or the UI's new paint is not left");
			fb_line = line0;
			/* a picture's row from its kept copy, blended on its way (glow_put's): as blended where it lies */
			uint8_t src[GH * 4], out[GH * 4], inplace[GH * 4];
			for (size_t q = 0; q < sizeof src; q++) src[q] = inplace[q] = (uint8_t)(q * 53 + 7);
			glow_blend(out, src, m + 3 * GH, GH, 0x3DDC97), glow_blend(inplace, inplace, m + 3 * GH, GH, 0x3DDC97);
			if (memcmp(out, inplace, sizeof out)) die("--rotate: a row blended on its way differs from one blended in place");
			printf("ROTATE the glows blend over the picture's edges (straight and slanted) and their rows come back\n");
		}
		{   /* a picture drawn in spans (fb_show under a glow: the columns under it into its kept rows, the rest into the
		     * framebuffer) is the picture drawn whole: unscaled and scaled, in the two bands */
			enum { SW = 96, SH = 48, ST = 128 };
			static uint8_t pic[ST * SH * 3 / 2], whole[SW * SH * 4], parts[SW * SH * 4], sc[SW * SH * 3 / 2];
			uint16_t xm[SW];
			uint32_t r = 7; for (size_t q = 0; q < sizeof pic; q++) r = r * 1103515245 + 12345, pic[q] = r >> 24;
			for (int ox = 0; ox < SW; ox++) xm[ox] = (uint16_t)(ox * 64 / SW);
			static const int cut[4] = { 0, 16, 80, SW };   /* a left glow's 16 columns, the middle, a right glow's 16 */
			for (int scaled = 0; scaled < 2; scaled++) {
				const uint8_t *y = pic + 8, *uv = pic + (size_t)ST * SH + 8;
				int st = ST;
				if (scaled) scale_nv12(pic, pic + (size_t)ST * SH, ST, xm, 32, SW, SH, sc, 0, SH), y = sc, uv = sc + (size_t)SW * SH, st = SW;
				for (int b = 0; b < 2; b++) {
					int y0 = b ? SH / 2 : 0, y1 = b ? SH : SH / 2;
					rotate_band(y, uv, st, SW, SH, whole, SH * 4L, y0, y1);
					for (int k = 0; k < 3; k++)
						rotate_band(y + cut[k], uv + cut[k], st, cut[k + 1] - cut[k], SH, parts + (size_t)cut[k] * SH * 4, SH * 4L, y0, y1);
				}
				if (memcmp(whole, parts, sizeof whole)) die("--rotate: a picture drawn in spans differs from the whole (%s)", scaled ? "scaled" : "unscaled");
			}
#if VDEC_F133
			for (int b = 0; b < 2; b++) {   /* the one-pass scale and rotate (the F133's 480p) */
				int y0 = b ? SH / 2 : 0, y1 = b ? SH : SH / 2;
				rotate_scaled_lanes(pic, pic + (size_t)ST * SH, ST, xm, 32, SW, SH, whole, SH * 4L, y0, y1);
				for (int k = 0; k < 3; k++)
					rotate_scaled_lanes(pic, pic + (size_t)ST * SH, ST, xm + cut[k], 32, cut[k + 1] - cut[k], SH, parts + (size_t)cut[k] * SH * 4, SH * 4L, y0, y1);
			}
			if (memcmp(whole, parts, sizeof whole)) die("--rotate: a picture scaled and drawn in spans differs from the whole");
#endif
			printf("ROTATE a picture drawn in spans (under a glow) is the picture drawn whole\n");
		}
#if VDEC_F133
		/* AA's windows: the Dash's 1160x480 (--region 120 1160) out of a 1280x480 frame, the F133's 960x540
		 * (--region 0 180 960 540) out of a 1280x720 one; each drawn as fb_show does, in its two bands, into rows two
		 * pixels wider than the picture (a write past it shows) */
		static const struct { int st, fh, w, h; } g[2] = { { 1280, 480, 1160, 480 }, { 1280, 720, 960, 540 } };
		size_t n = (size_t)1280 * 720 * 3 / 2, o = (size_t)1160 * 482 * 4;
		uint8_t *m = malloc(n), *a = malloc(o), *b = malloc(o);
		if (!m || !a || !b) die("out of memory");
		uint32_t r = 1; for (size_t k = 0; k < n; k++) r = r * 1103515245 + 12345, m[k] = r >> 24;   /* every Y, U, V */
		for (int i = 0; i < 2; i++) {
			int st = g[i].st, w = g[i].w, h = g[i].h, mid = h / 2 & ~7;
			long ds = (h + 2) * 4L;
			const uint8_t *y = m + (size_t)(g[i].fh - h) / 2 * st + (st - w) / 2, *uv = m + (size_t)st * g[i].fh + (size_t)(g[i].fh - h) / 4 * st + (st - w) / 2;
			for (int c = 0; c < 4; c++) {   /* BT.601/709, limited/full */
				yuv_coef(c & 1, c >> 1);
				memset(a, 0x5a, o), memset(b, 0x5a, o);
				rotate_nv12_bgra(y, uv, st, w, h, a, ds, 0, h);
				rotate_band(y, uv, st, w, h, b, ds, 0, mid), rotate_band(y, uv, st, w, h, b, ds, mid, h);
				if (memcmp(a, b, o)) die("--rotate: the show path's rotate differs from the plain C (%dx%d, coefficients %d)", w, h, c);
			}
		}
		printf("ROTATE the show path's rotate = the plain C, bit for bit (the Dash's 1160x480 and the F133's 960x540)\n");
		/* AA's 480p window scaled up to the region (fb_show's smaller-frame path): the F133's 800x452 to 960x540 */
		int st = 800, w = 960, h = 540, sw = 800, sh = ((800 * 540 + 959) / 960 + 3) & ~3;
		const uint8_t *y = m + (size_t)(480 - sh) / 2 * st, *uv = m + (size_t)st * 480 + (size_t)(480 - sh) / 4 * st;
		uint8_t *sc = malloc((size_t)w * h * 3 / 2); if (!sc) die("out of memory");
		for (int ox = 0; ox < w; ox++) xmap[ox] = ox * sw / w;
		scale_nv12(y, uv, st, xmap, sh, w, h, sc, 0, h / 2 & ~7), scale_nv12(y, uv, st, xmap, sh, w, h, sc, h / 2 & ~7, h);
		for (int oy = 0; oy < h; oy++)
			for (int ox = 0; ox < w; ox++) {
				int sx = ox * sw / w, sy = oy * sh / h, cx = (ox & ~1) * sw / w & ~1, cy2 = (oy & ~1) * sh / h / 2;
				const uint8_t *c = uv + (size_t)cy2 * st + cx + (ox & 1), *o2 = sc + (size_t)w * h + (size_t)(oy / 2) * w + ox;
				if (sc[(size_t)oy * w + ox] != y[(size_t)sy * st + sx] || *o2 != *c) die("--rotate: the scale-up picks the wrong pixel at %d,%d", ox, oy);
			}
		printf("ROTATE the scale-up picks its pixels\n");
		long ds = (h + 2) * 4L;
		for (int c = 0; c < 4; c++) {   /* the scale in the rotate's pass = the scale, then the plain C rotate */
			yuv_coef(c & 1, c >> 1);
			memset(a, 0x5a, o), memset(b, 0x5a, o);
			rotate_nv12_bgra(sc, sc + (size_t)w * h, w, w, h, a, ds, 0, h);
			rotate_scaled_lanes(y, uv, st, xmap, sh, w, h, b, ds, 0, h / 2 & ~7), rotate_scaled_lanes(y, uv, st, xmap, sh, w, h, b, ds, h / 2 & ~7, h);
			if (memcmp(a, b, o)) die("--rotate: the one-pass scale differs from the scale, then the plain C (coefficients %d)", c);
		}
		printf("ROTATE the one-pass scale-up = the scale, then the plain C, bit for bit\n");
		yuv_coef(0, 0);
		const uint8_t *y7 = m + 90 * 1280 + 160, *uv7 = m + 1280 * 720 + 45 * 1280 + 160;   /* the 720p frame's 960x540 window */
		rotate_bench("960x540 window of 720p (synthetic)", y7, uv7, 1280, 960, 540, 1);
		rotate_bench("960x540 window of 720p (synthetic)", y7, uv7, 1280, 960, 540, 0);
		rotate_bench("800x480 frame as is (synthetic)", m, m + 800 * 480, 800, 800, 480, 0);
		for (int fused = 0; fused < 2; fused++) {   /* fb_show's 480p path: the scale, then the rotate; the one pass */
			int nf = 30;
			double t = now(), c = cpu_self();
			for (int f = 0; f < nf; f++)
				if (fused) rotate_scaled_lanes(y, uv, st, xmap, sh, w, h, b, ds, 0, h);
				else scale_nv12(y, uv, st, xmap, sh, w, h, sc, 0, h), rotate_band(sc, sc + (size_t)w * h, w, w, h, b, ds, 0, h);
			t = now() - t; c = cpu_self() - c;
			bench_say(fused ? "480p's 800x452 window scaled up to 960x540 in one pass (synthetic)"
					: "480p's 800x452 window scaled up to 960x540, then rotated (synthetic)", 0, t, c, nf);
		}
		free(sc), free(m), free(a), free(b); return 0;
#else
		int st = 1280, h = 480, w = 1160, x = 60;   /* AA's window (--region 120 1160) out of a 1280-wide frame */
		size_t n = (size_t)st * h * 3 / 2, o = (size_t)w * h * 4;
		uint8_t *m = malloc(n), *a = malloc(o), *b = malloc(o);
		if (!m || !a || !b) die("out of memory");
		uint32_t r = 1; for (size_t k = 0; k < n; k++) r = r * 1103515245 + 12345, m[k] = r >> 24;   /* every Y, U, V */
		for (int c = 0; c < 4; c++) {   /* BT.601/709, limited/full */
			yuv_coef(c & 1, c >> 1);
			memset(a, 0, o), memset(b, 1, o);
			rotate_nv12_bgra(m + x, m + (size_t)st * h + x, st, w, h, a, h * 4L, 0, h);
			rotate_band(m + x, m + (size_t)st * h + x, st, w, h, b, h * 4L, 0, h / 2);   /* in fb_show's two bands */
			rotate_band(m + x, m + (size_t)st * h + x, st, w, h, b, h * 4L, h / 2, h);
			if (memcmp(a, b, o)) die("--rotate: the show path's rotate differs from the plain C (coefficients %d)", c);
		}
		printf("ROTATE the show path's rotate = the plain C, bit for bit\n");
		int sw = 800, sh = 332;   /* AA's 480p window, scaled up to the region (fb_show's smaller-frame path) */
		for (int ox = 0; ox < w; ox++) xmap[ox] = ox * sw / w;
		scale_nv12(m + x, m + (size_t)st * h + x, st, xmap, sh, w, h, a, 0, h / 2), scale_nv12(m + x, m + (size_t)st * h + x, st, xmap, sh, w, h, a, h / 2, h);
		for (int oy = 0; oy < h; oy++)
			for (int ox = 0; ox < w; ox++) {
				int sx = ox * sw / w, sy = oy * sh / h, cx = (ox & ~1) * sw / w & ~1, cy2 = (oy & ~1) * sh / h / 2;
				const uint8_t *c = m + (size_t)st * h + x + (size_t)cy2 * st + cx + (ox & 1), *o = a + (size_t)w * h + (size_t)(oy / 2) * w + ox;
				if (a[(size_t)oy * w + ox] != m[x + (size_t)sy * st + sx] || *o != *c) die("--rotate: the scale-up picks the wrong pixel at %d,%d", ox, oy);
			}
		printf("ROTATE the scale-up picks its pixels\n");
		yuv_coef(0, 0);
		rotate_bench("from cached RAM (synthetic)", m + x, st, w, h, 1);
		rotate_bench("from cached RAM (synthetic)", m + x, st, w, h, 0);
		free(m), free(a), free(b); return 0;
#endif
	}
	if (argc > 1 && !strcmp(argv[1], "--fb")) {	/* decode a clip straight to the panel's projection region, looping */
		const char *f = argc > 2 ? argv[2] : "/usr/share/spike/vdec-1280x480-baseline.h264";
		fb_open();
		for (;;) decode(f, 0, 0);	/* loops the clip until killed */
	}
#if VDEC_F133
	if (argc > 1 && !strcmp(argv[1], "--stream-test")) return decode_stream(0);   /* the same, shown nowhere: the decode alone,
	                                                                                 * in the live path's memory (no clip in RAM) */
#endif
	if (argc > 1 && !strcmp(argv[1], "--fb-stream")) {	/* decode a live Annex-B H.264 stream from stdin to the panel */
#if !VDEC_F133
		if (argc > 4 && !strcmp(argv[2], "--region")) {
			rgn_x = atoi(argv[3]), rgn_w = atoi(argv[4]);
			if (rgn_x < 0 || rgn_w < 16 || rgn_w % 2 || rgn_w > 1920 || rgn_x > 1920 - rgn_w) die("--region %d %d: off the 1920-wide canvas", rgn_x, rgn_w);
		}
#endif
		fb_open();
		return decode_stream(0);	/* the AA video channel pipes H.264 in; EOF ends it */
	}
	glob_t g = { 0 };
	char **files = argv + 1; int nfiles = argc - 1;
	if (!nfiles) { if (glob("/usr/share/spike/*.h264", 0, NULL, &g)) die("no clips in /usr/share/spike"); files = g.gl_pathv; nfiles = g.gl_pathc; }
	int rc = 0;
	for (int k = 0; k < nfiles; k++) {
		rc |= decode(files[k], 0, 0);	/* timed, nothing read back */
		rc |= decode(files[k], 1, 1);	/* bit-exact check (reads the frames back: slow, untimed), rotate from the last frame */
	}
	printf(rc ? "SPIKE-VDEC FAIL\n" : "SPIKE-VDEC OK\n");
	return rc;
}
