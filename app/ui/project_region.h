// SPDX-License-Identifier: MIT
// project_region.h — where the phone's picture (Android Auto) sits on the Dash's panel, in panel pixels of the
// 1920x480 landscape canvas. One definition for the two programs that must agree on it: the dash UI (the split
// layout) and the AA receiver (what it asks the phone to render, where the decoder draws it, and how a touch maps
// back into the phone's frame).
//
// The panel is a trapezoid: its left and right edges slant in by 115 px at the top (dash_ui.c inset()). The
// picture is a rectangle clear of the left slant, up to the 2/3 line; the slanted side beside it keeps the Wi-Fi
// and Bluetooth status, and the right third the compact dash.
#pragma once
#include <stdint.h>

// Another screen builds with its own values (-D, plain numbers), from its device profile (device/<name>.mk): the F133
// screen's 1920x720 canvas has the picture in the left half's lower 3/4 (the dash's phone layout).
#ifndef PJ_PANEL_W
#define PJ_PANEL_W 1920
#endif
#ifndef PJ_PANEL_H
#define PJ_PANEL_H 480
#endif
#ifndef PJ_RGN_X
#define PJ_RGN_X 120    /* left edge: just inside the slant's widest point (115 px, at the top) */
#endif
#ifndef PJ_RGN_Y
#define PJ_RGN_Y 0
#endif
#ifndef PJ_RGN_W
#define PJ_RGN_W 1160   /* to the 2/3 line (1280) */
#endif
#ifndef PJ_RGN_H
#define PJ_RGN_H 480    /* the panel's full height */
#endif

// The dash UI raises PJ_VISIBLE while the picture is on screen (the split view) and drops it otherwise. The AA
// receiver reads the touchscreen itself (every finger, the hardware's own timestamps) and sends touches to the
// phone only while it exists. The touchscreen reports panel pixels of the landscape canvas (the F133's, of its portrait
// panel: the receiver turns them as the dash's display is turned, 270 degrees).
#define PJ_VISIBLE "/run/dash-pj-visible"
// The Bluetooth grid's Android Auto widget, while it shows on the page in view: where its picture goes ("X Y W H" on the
// landscape canvas; W and H in 4s, Y even; on the Dash the panel's full height). The AA receiver reads it as a session's
// decoder starts and writes the region it took into /run/dash-project (empty: the split's), so the dash knows where the
// picture is. No file: the split.
#define PJ_REGION "/run/dash-pj-region"
// "1" after dark (the car's headlights on: the dash's own night brightness rule), "0" by day: the AA receiver tells the
// phone (its night-mode sensor), so Maps darkens with the car.
#define PJ_NIGHT "/run/dash-night"
/* dash-aa holds the radio for Android Auto's AP (station disconnected): WiFi cannot go first, the car rides Bluetooth */
#define PJ_AA_RADIO "/run/dash-aa-radio"
/* S06wattline: the head-unit certificate cannot be used this start (its key, or unreadable): no AA button */
#define PJ_AA_UNUSABLE "/run/dash-aa-unusable"
/* aa serve: a phone's session is up (its map shown or put away by AA's own Exit); the dash asks for the map back with
 * PJ_AA_FOCUS (its AA button while the map is put away), aa takes video focus again at its next ping tick */
#define PJ_AA_SESSION "/run/dash-aa-session"
#define PJ_AA_FOCUS "/run/dash-aa-focus"
/* An edge glow (blind spot, indicator) where it lies over the picture (the split's left one; the grid widget's on
 * either side): only the decoder draws there, so the dash names the glow here and spike-vdec blends that part of it
 * over the picture. "RRGGBB W A X\n": its colour; the pixels it fades over (75 % at the visible edge to nothing, as
 * the dash's own glows); how far in the housing hides the screen's side at the top row (none at the foot: the Dash's
 * slant; 0: the F133's straight edge); how many columns from that side the dash's own glow covers. No file: none. */
#define PJ_GLOW "/run/dash-pj-glow"
#define PJ_GLOW_R "/run/dash-pj-glow-r"   /* the same over the picture's right edge (the grid's widget) */
/* spike-vdec: the phone's pictures shown in the last second, rewritten each second (the split's WiFi box shows it) */
#define PJ_FPS "/run/dash-pj-fps"
/* One phone at a time: a phone's projection session holds a write lock on this file (fcntl: F_GETLK names its pid) from
 * the session's start (aa serve: once TLS is up) to its end, Android Auto's or an addition's (its own helper). Another
 * phone's session is refused while it is held, so two phones never share the picture or its touches. */
#define PJ_SESSION "/run/dash-pj-session"
#define PJ_TOUCH_DEV "/dev/input/event0"
