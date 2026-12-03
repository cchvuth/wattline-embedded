# The Bluetooth grid

A dash layout of its own, beside the full one and basic: a grid of widgets the owner arranges, each showing one thing
the Commander's Bluetooth link carries (made for driving with its ScanMyTesla mode off), or pressing one of the car's
functions.

## The grid

- **Exactly 4 rows** on every screen. The columns follow the width: as many as fit at about square cells (the F133's
  1920x720: 10; the T113's 1920x480 between its slanted edges: about 14; the phone app later: about 8).
- **Widgets keep their places.** Each has a type, what it shows (a stat, an action, or its special's settings)
  and a size in cells (1x1, 2x1, 1x2, 2x2, 3x2, 4x2, 4x4 ...). The list is packed into the grid in order, first fit, row
  by row on its own page (`|` between pages in the text), then each at its own place (`@col,row` after its size): a
removal or a smaller size leaves its room empty, nothing moves into it; a bigger size, a drop or a move keeps the edited
widget where it is put and pushes those in its way to the next free place after their own (on to later pages); a drop
exactly onto a widget of its size swaps the two. A layout without places takes the first free ones, kept from then on. The same list works on every screen width.
- **Pages** swipe left and right, with dots (8 px, the page shown a pill; hidden while editing).
- **Edit mode** (a long press that stays put, parked: not above 3 km/h; it ends by itself after a minute): the rows
  make room for the toolbar in a strip of its own (53 px tall at least), the columns as they are; drag a card onto
  the cells it is let go over (lifted over every page; those there make room, one of its size swaps with it); held at the screen's left or right edge for 0.6 s, the page before or after turns under it (past the last: dropped,
  a new page); each card's corner handles (bottom-right; top-left, its bottom-right corner held still) resize it, snapping to its own sizes as the finger goes; a dark round × at each card's top-right corner removes it at once (Undo brings it back); tap a widget for its menu (size, what it shows, earlier, later, remove in red; a panel
  sized to its rows); the toolbar adds one from the catalogue, undoes the edit mode's last change (Undo, dim when there is none), opens Car
  controls or Settings, or brings the default set back (made for the width, every cell of its four pages filled, by what the car is doing: 1 driving, in the full layout's shape (lights, wipers and hazard down the left, climate down the right, the speedometer in the middle, power and the battery beside it), 2 parked (doors, locks, climate left on, tyres and cabin), 3 charging (the battery and its figures), 4 comfort (seats, climate, media); up to 128 widgets, 6000 characters of layout). The catalogue is one panel, its groups side by side (Battery,
  Energy, Drive, Route, Media, Climate, Driver assist, Body, Tyres and brakes, Car, Car controls): each group's special
  widgets, then its figures (a panel of their own) and the car's buttons by the car panel's groups. Android Auto or the
  second projection pauses while the edit mode is on (stopped as it starts) and comes back, the same mode, as it ends. Saved in
  settings.conf (`grid=`), one line; an addition that would not fit that line, or past the last page, is refused.
- **Look:** cards white at 5 % over the black (Settings: 0-30 %), a button's 7 points lighter with a hairline; each
  figure as big as its card allows, smaller only when a value would not fit, Roboto Regular under 48 px (Light above);
  every caption one style (capitals, Medium, 54 % white, 16 px at least), units 15 px at least; no text under 11 dp.
  Colours say state: a flow (power, current) fills from 0, regen green; the battery amber at 20 %, red at 10 %; a tyre
  under 2.4 bar amber; the speed amber over the limit + 3; a warning red when critical (a low tyre), amber otherwise.

## When it shows

When it is the layout: Settings, Display, "Layout": Full, Basic (the phone layout's: the F133 and the phone app) or
Grid, a tap the next. It stays whatever the links do, and every figure in it is Bluetooth's alone (a car state only the
Commander's pushes write, app/bridge.c): with WiFi live, the Commander still sends the grid its fields, beside what WiFi
lacks. The glows and the snackbar show over the grid. (A layout saved with the old "Bluetooth only" mode opens on
the full layout.)

**Bluetooth asks only for what is shown:** while the grid shows, the Commander is subscribed to the fields of the
widgets on the page in view (`dash_ui_bt_fields`, each stat's in `bt_stat_fields`, each button's state), and always
the gear, the glows' (indicators, brake, blind spots) and the trips' (speed, power, charge); again whenever that set changes (a page turned, a widget added); the full list when the
grid goes.

## Widgets

| Widget | Sizes | What each size shows |
|---|---|---|
| Stat (any one) | 1x1, 1x2, 2x1, 2x2, 4x2, 4x4 (every figure) | the figure and unit (an on / off or open / shut one: its bar and ring full when on, green, or open, amber; a word, gear or Autopilot, alone and big); tall: its label, the figure, a bar up the rest; + label and a bar; a gauge; a large gauge with the session's lowest and highest; the square full height: the gauge alone, big, its figure and name in it |
| Action (any one) | 1x1, 2x1, 2x2 | its icon alone (the phone app's `kActionIcons`, rendered into `ic_a_*`: hand-drawn glyphs for the car's own symbols (doors, seat heat and cooling, fog lamps, wipers, hazard, gears, park brake, stopping modes...), Material's for the rest); each action's icon its own, no two alike: where actions share a symbol, a badge at its bottom right tells them apart (a seat map for the seat, framed for a toggle and struck for off; digits or a few letters, filled for set to, outlined for toggle; loop arrows, bursts, dots and dashes); the name never fit, so it is the car panel's and the picker's, where each action shows its icon and its name); the 2x2 bigger, and each of its options as a button. Its state under the icon, centred, as the car reports it over Bluetooth: an on / off function a short dash, grey off, blue on (a door, trunk or frunk open, a seat heater or cooler, the wheel heater, defrost, recirculation (Fresh: off), A/C, climate, bioweapon, vented windows, the beams and fog lights, locked, cruise / Autopilot, the gear set); one of more states its word in blue (follow distance, the massage's mode or Off), the choice's word blue at the car's; no fill (nothing bright at night). The functions with no state the Commander carries: the icon alone. Its press out (the answer not back): an accent edge and a small spinner where its state shows (in its place meanwhile). The full layout's buttons show an action put in their place the same way: its icon (a badged one a little bigger) |
| 3 in 1 | 2x1, 2x2 | any three stats, side by side; stacked with labels |
| Trip | 2x1, 2x2, 4x2 | one period (Today, Since charge, Trip A, Trip B; a tap shows the next): distance, kWh, Wh/km, average speed, time; computed here from Bluetooth's speed and pack power over time while the grid is the layout, kept across restarts (settings.conf `trip=`); A and B reset from its menu |
| Navigation | 2x1, 4x1, 4x2 | time to go (the figure, a traffic delay in amber) and the destination; + arrival, distance, charge at arrival; stacked: destination, time to go and arrival, distance and charge (amber under 10 %). The arrival in the dash's own 12 or 24 hours |
| Media | 2x1, 4x1, 4x2 | title; + artist, progress and source; stacked title and artist · source · volume, the progress, the controls as icons (previous, play / pause, next; 0.45 of a cell tall) |
| Speed, Power, Battery | 1x2, 2x2, 4x2, 4x4 (Battery also 1x1) | tall: the figure, its word, a bar (power's from 0, regen green; the battery's in its status colours); gauges; + four figures beside it; the square full height: the gauge alone, big, its figure and word in it |
| Tyres | 1x1, 2x2 | the lowest, which one in its caption; all four by the car's outline |
| Warnings | 2x1, 4x2 | what needs attention: a low tyre (red), doors, trunk, frunk, blind spots (amber); the 2x1 the first and a count; none: a quiet No warnings |
| Clock | 1x1, 2x1 | the time (fitted to the card, AM / PM in 12 hours); + the date |
| Projection | 1x1, 2x1, 2x2; 4x3, 6x3, 6x4 (the Dash: 6x4, 8x4, 10x4) | the Android Auto button (and the second projection button where one is installed), with its state; at 3 rows and more the phone's picture itself, inside the widget (below) |

## Android Auto inside its widget

At 3 rows and more (the Dash: 4, its decoder draws only the panel's full height) the projection widget is where the
phone's picture goes, not a button:

- **Ready by itself:** as the widget comes into view, Android Auto is started as its button would (the 2-minute pairing
  window included), unless WiFi is live or joining (Android Auto's AP takes the radio) or there is no certificate; again
  each time it comes back into view. It reads Starting, Ready for your phone, Connected (AA's own Exit: a tap brings the
  map back), or off (a tap starts it); STOP takes Android Auto down.
- **Its place:** while the widget is in view the dash writes its picture's rectangle to `/run/dash-pj-region`
  (`X Y W H`: the card's middle, W and H in 4s, at most 1280x720, Y even). The AA receiver reads it as a session's decoder
  starts: the phone lays its UI out at that size (the density lower for a smaller widget), the decoder draws there, and
  touches map into it. The receiver writes the region it took into `/run/dash-project`; empty, the split's as before.
- **While the picture shows:** the grid stays (no split, WiFi or not), its page held (no swipes, no edit mode), the
  card bare for the decoder; `/run/dash-pj-visible` drops while a dialog is open. The edge glows the picture reaches
  into are the decoder's over its edges (`/run/dash-pj-glow`, `-glow-r`), the dash's own cut at its edge; the brake glow
  hides, as in the split. A session that started with no widget in view uses the split.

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

## Page automation

Settings, Display: **Grid page when driving / parked / charging**, each Off or a page (1-8; 1, 2 and 3 at first, the
default set's). The grid turns to that page as the car starts doing it, from Bluetooth alone (`bt_situation`,
core/bt_stats.c; the phone app's `GridSituation`): driving is D, R or N, parked is P, charging is P with energy going
into the pack (battery power under -1 kW). A situation counts once it has held 2 s (charging 10 s), and only a change
of it turns the page: in between the pages are yours. Never while editing or under a finger; a page the layout does
not have is left alone. The gear and the pack's voltage and current are always subscribed, so it costs no fields.
