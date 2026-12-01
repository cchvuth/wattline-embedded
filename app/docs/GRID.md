# The Bluetooth grid

A dash layout of its own for driving on the Commander's Bluetooth alone (its ScanMyTesla mode off, so no WiFi CAN
stream): a grid of widgets the owner arranges, each showing one thing the Bluetooth link carries, or pressing one of
the car's functions.

## The grid

- **Exactly 4 rows** on every screen. The columns follow the width: as many as fit at about square cells (the F133's
  1920x720: 10; the T113's 1920x480 between its slanted edges: about 14; the phone app later: about 8).
- **Widgets are a list, not positions.** Each has a type, what it shows (a stat, an action, or its special's settings)
  and a size in cells (1x1, 2x1, 1x2, 2x2, 3x2, 4x2, 4x4 ...). The list is packed into the grid in order, first fit, row
  by row; one that no longer fits starts the next page. The same list works on every screen width.
- **Pages** swipe left and right, with dots.
- **Edit mode** (a long press on any widget): tap a widget for its menu (size, what it shows, move earlier or later,
  remove), "+" to add one from the catalogue (stats and actions by group, then the specials). Saved in settings.conf
  (`grid=`), one line.

## When it shows

Automatically while Bluetooth is the only source (live, no WiFi stream), unless switched off in Settings (Display:
"Grid when Bluetooth only"). With WiFi live the usual dash comes back. On Bluetooth alone the Commander is asked for
every field at once (`subscribe_all`), falling back to the field list if it refuses.

## Widgets

| Widget | Sizes | What each size shows |
|---|---|---|
| Stat (any one) | 1x1, 2x1, 2x2, 4x2 | the figure and unit; + label and a bar; a gauge; a large gauge with the session's lowest and highest |
| Action (any one) | 1x1, 2x1, 2x2 | its icon; + its name and state; each of its options as a button |
| 3 in 1 | 2x1, 2x2 | any three stats, side by side; stacked with labels |
| Trip | 2x1, 2x2, 4x2 | one period (Today, Since charge, Trip A, Trip B): distance, kWh, Wh/km, average speed, time; computed here from speed and pack power over time, kept across restarts; A and B reset from its menu |
| Navigation | 2x1, 4x1, 4x2 | destination; + arrival and distance; + battery at arrival and traffic delay |
| Media | 2x1, 4x1, 4x2 | title; + artist and source; + progress and volume |
| Speed, Power, Battery | 2x2, 4x2 | gauges |
| Tyres | 1x1, 2x2 | the lowest; all four on the car's outline |
| Warnings | 2x1, 4x2 | what needs attention: doors, trunk, frunk, lights, blind spots |
| Clock | 1x1, 2x1 | the time; + the date |
| Projection | 1x1, 2x1, 2x2 | the Android Auto button (and the second projection button where one is installed), with its state |

## Data

- `core/bt_stats.[ch]`: the stat catalogue, one row per stat: its key, the Commander field (or a derived figure), the
  decoding (zigzag, scale), the unit kind, labels, group, decimals and the gauge's range. The phone app's catalogue is
  generated from it when the phone app gets the grid.
- `app/bridge.c` fills `dash_state_t.gs[]` from it each frame (NAN: not pushed), and the media text.
- Actions: the car panel's catalogue (`build/car_actions_gen.h`, from car_actions.dart), pressed as the chips are.

## Order of work

1. The screens (T113 and F133), with screenshot tests.
2. The specials (trip, media) and the auto mode.
3. The phone app, last.
