# Device profile: the S3XY Dash (Allwinner T113-S4, Cortex-A7). Its 1920x480 strip sits under a housing that hides
# the top corners: the Dash's own layout and icon set (ui/gen, from ui/assets/sizes.json at 1.25 px/dp).
# The default profile (DEVICE=t113). What a profile holds: docs/DEVICES.md.
# Toolchain: the T113 image's Buildroot (os-t113/; tools/arm-app.sh runs it in Docker)
ARM_CC ?= /work/out-r0/host/bin/arm-buildroot-linux-gnueabihf-gcc
DEVICE_CPU := -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard
# LVGL's draw buffer: 240 rows of the 480-wide portrait panel (DASH_FB_ROWS; LVGL's default 60, 113 KiB): strips of 60
# canvas rows, not 15, so a frame takes a quarter of the passes over the widget tree, and the rotating flush copies a
# quarter as many runs (host count: a whole-dash frame 26 -> 15 M instructions, a Settings scroll 4.6 -> 3.1 M) for
# 338 KiB more of LVGL's heap (and its rotation buffer, as big)
# DASH_FB_ROT: each flushed strip turned straight into the framebuffer (port/linux/fb_rot.c; the F133's, 270 degrees as
# here) by the G2D's rotation unit when the OS has /dev/g2drot (os-t113's g2drot, loaded guarded by S07g2drot), else by
# the CPU in tiles on a thread on the second core; not LVGL's rotate-then-copy (two passes, a realloc per strip size). DASH_NEON: LVGL's NEON blends.
DEVICE_DEFS := -DDASH_FB_ROWS=240 -DDASH_FB_ROT=1 -DDASH_NEON=1
UI_GEN := ui/gen
BUILD := build
