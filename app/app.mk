# The dash program (app/): make -f app.mk host | test | arm     (arm: in the build container, tools/arm-app.sh)
#   host  build/app-host/dash-host: the loop + the real UI drawn headless, for the bench tests on the Mac
#   test  dash-host against tools/fake_panda.py over loopback for a scripted minute (test/test_app_bench.py), then a
#         drive recorded and replayed through fake_panda.py --replay (test/test_record.py)
#   arm   build/arm-app/dash (+ .stripped) for the Dash
#   CMDR=1 (any target) adds the Commander session (port/linux/ble_bluez.c, GDBus): build/{app-host,arm-app}-cmdr/
#     (the profile's BLE_DL=1: that session in libdashble.so beside the dash, port/linux/ble_dl.c loads it)
#   DEVICE=f133 (any target): the device profile device/$(DEVICE).mk (t113 by default), its outputs under its BUILD
#   (build/f133/...); arm is then the F133's (RISC-V) build. docs/DEVICES.md
DEVICE ?= t113
include device/$(DEVICE).mk
LVGL := third_party/lvgl-9.6.0
LVGL_SRC := $(shell find $(LVGL)/src -name '*.c')
UI_SRC := ui/dash_ui.c $(UI_GEN)/assets.c $(UI_GEN)/aa_icon.c ui/gen/roboto.c
APP_SRC := app/dash.c app/conf.c app/bridge.c app/log.c app/bright.c app/actions.c app/pair.c app/settings.c app/record.c app/wifi.c \
  core/panda.c core/derive.c core/sched.c core/cmdr_msg.c core/pb.c core/bt_stats.c core/bt_stats_eval.c   # cmdr_msg: the actions' labels, every build
APP_H := app/app.h app/actions.h app/pair.h app/settings.h app/record.h core/state.h core/sched.h core/panda.h core/cmdr_msg.h core/bt_stats.h core/bt_stats_eval.h \
  ui/dash_state.h ui/dash_ui.h ui/project_region.h build/signals_gen.h build/car_actions_gen.h
WARN := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
CMDR ?= 0
HA := $(BUILD)/app-host
AA := $(BUILD)/arm-app
ifeq ($(CMDR),1)   # the Commander session: port/linux/ble_bluez.c (GDBus) on its own thread, app/cmdr_hook.c in the loop
APP_SRC += app/cmdr_hook.c core/cmdr.c core/sec1.c port/linux/ble_bluez.c third_party/monocypher.c third_party/aes.c
APP_H += app/cmdr_hook.h port/linux/ble_bluez.h core/cmdr.h
CMDR_DEFS := -DDASH_CMDR=1 -DAES256=1
HA := $(BUILD)/app-host-cmdr
AA := $(BUILD)/arm-app-cmdr
endif
ifeq ($(CMDR)$(BLE_DL),11)   # the profile's: the session's GLib in libdashble.so beside the dash, loaded once the system
# bus is there (port/linux/ble_dl.c instead of ble_bluez.c). It holds its own copy of what ble_bluez.c needs: none of
# those files has state that is written (the dash keeps cmdr.c for cmdr_cfg_default, pb.c and cmdr_msg.c for itself)
BLE_SO_SRC := port/linux/ble_bluez.c core/cmdr.c core/sec1.c core/pb.c core/cmdr_msg.c third_party/monocypher.c third_party/aes.c
APP_SRC := $(patsubst port/linux/ble_bluez.c,port/linux/ble_dl.c,$(APP_SRC))
endif

# the Flutter app (cchvuth/wattline), its signal table: inside the checkout or beside it
WATTLINE ?= $(firstword $(wildcard ../wattline ../../wattline) ../wattline)
# committed (Makefile): regenerated when the Flutter app is there
build/signals_gen.h: tools/gen_signals.py tools/extra_signals.json $(wildcard $(WATTLINE)/lib/signals.dart $(WATTLINE)/lib/panda.dart)
	@if [ -f $(WATTLINE)/lib/signals.dart ]; then python3 -I tools/gen_signals.py $(WATTLINE) build; \
	else echo "signals: the committed $@ (no Flutter app at $(WATTLINE))"; touch $@; fi
build/car_actions_gen.h: tools/gen_car_actions.py $(wildcard $(WATTLINE)/lib/car_actions.dart)
	@if [ -f $(WATTLINE)/lib/car_actions.dart ]; then python3 -I tools/gen_car_actions.py $(WATTLINE) build; \
	else test -s $@ || { echo "car actions: no $@ and no Flutter app at $(WATTLINE) (it is committed: git checkout app/$@)"; exit 1; }; \
	echo "car actions: the committed $@ (no Flutter app at $(WATTLINE))"; touch $@; fi
build/car_icons_gen.h: build/car_actions_gen.h   # (the same run writes it)
	@test -s $@ || { echo "car actions: no $@ (it is committed: git checkout app/$@)"; exit 1; }

# --- host (Mac): LVGL and UI objects shared with ui.mk (same flags, same $(BUILD)/host/), the app's with sanitizers
HOST_CC ?= cc
HOST_CFLAGS := -std=gnu11 -O2 -g -DLV_CONF_INCLUDE_SIMPLE -Iport/sim -I$(LVGL) -I$(LVGL)/src
# the profile's, every build (the device's compiler adds DEVICE_CPU)
DEV_FLAGS := $(DEVICE_DEFS) $(EXTRA_DEFS) -I$(UI_GEN)   # EXTRA_DEFS: a one-off build's extra -D (measuring)
$(BUILD)/host/%.o: %.c port/sim/lv_conf.h ui/conf/lv_conf.h port/linux/lv_conf.h
	@mkdir -p $(dir $@); $(HOST_CC) $(HOST_CFLAGS) $(DEV_FLAGS) -c $< -o $@
$(BUILD)/host/ui/%.o: HOST_CFLAGS += $(WARN)
# the UI's own headers (and the grid, built inside dash_ui.c): a change there rebuilds what reads them
$(BUILD)/host/ui/dash_ui.o $(BUILD)/arm-ui/ui/dash_ui.o: ui/dash_state.h ui/dash_ui.h ui/project_region.h core/bt_stats.h ui/grid.c
$(BUILD)/host/ui/dash_ui.o: ui/dash_ui.h ui/dash_state.h ui/project_region.h $(UI_GEN)/assets.h $(UI_GEN)/aa_icon.h core/cmdr_msg.h build/car_actions_gen.h build/car_icons_gen.h
SAN := -fsanitize=address,undefined
HOST_GIO_C = $(if $(CMDR_DEFS),$(shell pkg-config --cflags gio-2.0))
HOST_GIO_L = $(if $(CMDR_DEFS),$(shell pkg-config --libs gio-2.0))
$(HA)/%.o: %.c $(APP_H)
	@mkdir -p $(dir $@); $(HOST_CC) $(HOST_CFLAGS) $(DEV_FLAGS) $(WARN) $(SAN) $(CMDR_DEFS) $(HOST_GIO_C) -Ibuild -c $< -o $@
$(HA)/dash-host: $(patsubst %.c,$(HA)/%.o,app/main_host.c $(APP_SRC)) $(patsubst %.c,$(BUILD)/host/%.o,$(UI_SRC) $(LVGL_SRC))
	$(HOST_CC) $(SAN) -o $@ $^ -lm $(if $(BLE_SO_SRC),-lpthread -ldl,$(HOST_GIO_L))
$(HA)/so/%.o: %.c $(APP_H)
	@mkdir -p $(dir $@); $(HOST_CC) $(HOST_CFLAGS) $(DEV_FLAGS) $(WARN) $(SAN) $(CMDR_DEFS) $(HOST_GIO_C) -Ibuild -fPIC -c $< -o $@
$(HA)/libdashble.so: $(patsubst %.c,$(HA)/so/%.o,$(BLE_SO_SRC))
	$(HOST_CC) $(SAN) -shared -o $@ $^ $(HOST_GIO_L)
host: $(HA)/dash-host $(if $(BLE_SO_SRC),$(HA)/libdashble.so)
test: host
	python3 -I test/test_app_bench.py $(HA)/dash-host
	python3 -I test/test_record.py $(HA)/dash-host

# --- the device (arm: the Dash's ARM, or the profile's CPU): its Buildroot toolchain (the profile's ARM_CC), LVGL and UI
# objects shared with ui.mk ($(BUILD)/arm-ui/)
ARM_CFLAGS := -std=gnu11 -O2 -DLV_CONF_INCLUDE_SIMPLE -Iui/conf -I$(LVGL) -I$(LVGL)/src
ARM_LIBS := -lm -lpthread
$(BUILD)/arm-ui/%.o: %.c ui/conf/lv_conf.h port/linux/lv_conf.h
	@mkdir -p $(dir $@); $(ARM_CC) $(ARM_CFLAGS) $(DEVICE_CPU) $(DEV_FLAGS) -c $< -o $@
$(BUILD)/arm-ui/ui/%.o: ARM_CFLAGS += $(WARN)
$(BUILD)/arm-ui/ui/dash_ui.o: ui/dash_ui.h ui/dash_state.h ui/project_region.h $(UI_GEN)/assets.h $(UI_GEN)/aa_icon.h core/cmdr_msg.h build/car_actions_gen.h build/car_icons_gen.h
# the toolchain's own pkg-config, beside its gcc (Buildroot's host/bin)
ARM_PKG_CONFIG ?= $(dir $(lastword $(ARM_CC)))pkg-config
ARM_GIO_C = $(if $(CMDR_DEFS),$(shell $(ARM_PKG_CONFIG) --cflags gio-2.0))
ARM_GIO_L = $(if $(CMDR_DEFS),$(shell $(ARM_PKG_CONFIG) --libs gio-2.0))
$(AA)/%.o: %.c $(APP_H)
	@mkdir -p $(dir $@); $(ARM_CC) $(ARM_CFLAGS) $(DEVICE_CPU) $(DEV_FLAGS) $(WARN) $(CMDR_DEFS) $(ARM_GIO_C) -Ibuild -c $< -o $@
$(AA)/dash: $(patsubst %.c,$(AA)/%.o,app/main.c port/linux/fb_rot.c $(APP_SRC)) $(patsubst %.c,$(BUILD)/arm-ui/%.o,$(UI_SRC) $(LVGL_SRC))
	$(ARM_CC) -o $@ $^ $(ARM_LIBS) $(if $(BLE_SO_SRC),,$(ARM_GIO_L))
	$(ARM_CC:gcc=strip) -o $@.stripped $@
# the plugin: exports ble_dl.c's six calls only (port/linux/libdashble.map), needs nothing of the dash (-z defs) and
# calls its own functions, never the dash's of the same name (-Bsymbolic: ble_stop's ble_post; this PIE exports some)
$(AA)/so/%.o: %.c $(APP_H)
	@mkdir -p $(dir $@); $(ARM_CC) $(ARM_CFLAGS) $(DEVICE_CPU) $(DEV_FLAGS) $(WARN) $(CMDR_DEFS) $(ARM_GIO_C) -Ibuild -fPIC -c $< -o $@
$(AA)/libdashble.so: $(patsubst %.c,$(AA)/so/%.o,$(BLE_SO_SRC)) port/linux/libdashble.map
	$(ARM_CC) -shared -o $@ $(filter %.o,$^) -Wl,--version-script=port/linux/libdashble.map -Wl,-z,defs -Wl,-Bsymbolic $(ARM_GIO_L)
	$(ARM_CC:gcc=strip) -o $@.stripped $@
arm: $(AA)/dash $(if $(BLE_SO_SRC),$(AA)/libdashble.so)

.PHONY: host test arm
