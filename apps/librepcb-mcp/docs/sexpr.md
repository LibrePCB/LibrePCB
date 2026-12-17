# S-expression templates (for `edit`)

Items are written exactly as in the LibrePCB files (`get_content` shows
real examples): `(name <uuid> (child value ...) ...)`, lengths in mm,
angles in degrees, strings in double quotes (escape `"` as `\"`). Several
items can be passed in one string. Children are matched by name, but keep
all of them (missing children are errors).

Placeholders (resolved before sending):
- `$new` new UUID; `$new:<name>` the same new UUID within one call (the
  mapping is returned, e.g. to reference a new junction from a trace).
- `$net:<name>` net UUID (created automatically in schematics).
- `$part:<designator>` component instance = board device UUID.
- `$symbol:<name>` schematic symbol UUID (e.g. `$symbol:U1A`, or
  `$symbol:R1`).
- `$pin:<designator>.<signal>` library pin UUID of the symbol pin of a
  component signal (e.g. `$pin:U1.OUT`, or `$pin:U1A.OUT` to choose a gate).
- `$pad:<designator>.<pad>` board footprint pad UUID; in packages
  `$pad:<name>` the package pad UUID.
- `$signal:<name>`, `$footprint:<name>`, `$variant:<name>` in library
  editors. `$$` for a literal `$`.

Vertex: `(vertex (position x y) (angle a))`, `a` = arc angle to the next
vertex (0 = straight). Closed polygons repeat the first vertex at the end.

## Schematics

```
(netsegment $new (net $net:VCC)
 (junction $new:j1 (position 50.8 30.48))
 (line $new (width 0.15875) (from (symbol $symbol:U1) (pin $pin:U1.VCC))
  (to (junction $new:j1)))
 (line $new (width 0.15875) (from (junction $new:j1))
  (to (symbol $symbol:C1) (pin $pin:C1.1)))
 (label $new (position 50.8 30.48) (rotation 0.0) (mirror false)))
(text $new (layer sch_documentation) (height 2.5) (align left bottom)
 (position 10.16 10.16) (rotation 0.0) (lock false) (value "Power supply"))
(polygon $new (layer sch_documentation) (width 0.2) (fill false)
 (grab_area false)
 (vertex (position 0 0) (angle 0)) (vertex (position 50 0) (angle 0))
 (vertex (position 50 30) (angle 0)) (vertex (position 0 30) (angle 0))
 (vertex (position 0 0) (angle 0)))
```
Net segments can not be updated: add a new one (connecting all pins of
the old one) and remove the old one in the same call. A new segment at
already wired pins is merged with their segment (e.g. to add a label).
Remove accepts symbols, segments, lines, labels, junctions.

## Boards

```
(polygon $new (layer brd_cutouts) (width 0.0) (fill false) (grab_area false)
 (lock false) <vertices>)
(plane $new (layer top_cu) (net $net:GND) (priority 0) (min_width 0.2)
 (min_copper_clearance 0.3) (min_board_clearance 0.5) (min_npth_clearance 0.5)
 (connect_style thermal) (thermal_gap 0.3) (thermal_spoke 0.3)
 (keep_islands false) (lock false) <vertices>)
(zone $new (no_copper true) (no_planes true) (no_exposure false)
 (no_devices false) (layer top_cu) (lock false) <vertices>)
(stroke_text $new (layer top_legend) (height 1.5) (stroke_width 0.2)
 (letter_spacing auto) (line_spacing auto) (align left bottom) (position 5 5)
 (rotation 0.0) (auto_rotate true) (mirror false) (lock false) (value "v1.0"))
(hole $new (diameter 3.2) (stop_mask auto) (lock false)
 (vertex (position 3.5 3.5) (angle 0.0)))
(netsegment $new (net $net:GND)
 (via $new:v1 (from top_cu) (to bot_cu) (position 10 10) (drill 0.3)
  (size auto) (exposure off))
 (trace $new (layer top_cu) (width 0.3)
  (from (device $part:U1) (pad $pad:U1.2)) (to (via $new:v1))))
```
- Plane `connect_style`: none, thermal, solid. Planes are filled on DRC,
  `output_jobs_run` and `render`.
- Board outline: polygon on `brd_outlines` (use `board_setup`).
- Bottom layers: bot_cu, bot_legend, bot_names, bot_values, ... (texts on
  bottom layers need `(mirror true)`).
- Device texts (name/value of a part): `edit` with `device` = designator,
  items `stroke_text` (update the existing ones from `get_content`).
- Traces/vias: prefer `board_route` (clearance check, layer handling).
  All traces at one pad must be in the same net segment: added segments
  are merged automatically with existing segments at the same pads. To
  move a trace, `update` its complete segment, or `remove` the segment and
  `add` the new one in the same call (on boards, `remove` is applied
  first). Rip-up: `board_unroute`.
- Remove accepts devices (`$part:R1`, only removed from the board),
  segments, traces, vias, junctions, planes, zones, polygons, texts, holes.

## Symbols

```
(pin $new (name "VCC") (position -10.16 2.54) (rotation 0.0) (length 2.54)
 (name_position 3.81 0.0) (name_rotation 0.0) (name_height 2.5)
 (name_align left center))
(polygon $new (layer sym_outlines) (width 0.2) (fill false) (grab_area true)
 <vertices>)
(circle $new (layer sym_outlines) (width 0.2) (fill false) (grab_area false)
 (diameter 1.0) (position 0 0))
(text $new (layer sym_names) (value "{{NAME}}") (align left bottom) (height 2.5)
 (position -7.62 6.35) (rotation 0.0) (lock false))
```
Pin `position` is the outer end (where wires connect), `rotation` points
towards the body.

## Packages

Package level (without `footprint`): `(pad $new:p1 (name "1"))`.
Footprint level (with `footprint`):
```
(pad $pad:1 (side top) (shape roundrect) (position -1.0 0.0) (rotation 0.0)
 (size 1.0 1.2) (radius 0.25) (stop_mask auto) (solder_paste auto)
 (clearance 0.0) (function unspecified) (package_pad $pad:1))
(pad $new (side top) (shape roundrect) (position 0 2.54) (rotation 0.0)
 (size 1.6 1.6) (radius 1.0) (stop_mask auto) (solder_paste off)
 (clearance 0.0) (function unspecified) (package_pad $pad:2)
 (hole $new (diameter 0.8) (vertex (position 0 0) (angle 0))))
(polygon $new (layer top_legend) (width 0.15) (fill false) (grab_area false)
 <vertices>)
(circle $new (layer top_legend) (width 0.0) (fill true) (grab_area false)
 (diameter 0.4) (position -2 1.5))
(stroke_text $new (layer top_names) (height 1.0) (stroke_width 0.2)
 (letter_spacing auto) (line_spacing auto) (align center bottom)
 (position 0 2) (rotation 0.0) (lock false) (auto_rotate true) (mirror false)
 (value "{{NAME}}"))
(zone $new (no_copper true) (no_planes true) (no_exposure false)
 (no_devices false) (top true) (inner false) (bottom false) <vertices>)
(hole $new (diameter 1.0) (stop_mask auto) (vertex (position 0 0) (angle 0)))
```
- Shapes: roundrect (`radius` 0..1 as ratio of the smaller side: 0 =
  rectangle, 1 = round/oblong), octagon, custom (with vertices).
- `solder_paste`/`stop_mask`: auto, off, or a value in mm.
- Footprint pad UUID = package pad UUID (use `$pad:<name>` for both).

## Components

Component level:
```
(signal $new (name "VCC") (role power) (required true) (negated false)
 (clock false) (forced_net ""))
```
Gates (with `variant`):
```
(gate $new (symbol <symbol uuid>) (position 0 0) (rotation 0.0)
 (required true) (suffix "A")
 (pin <symbol pin uuid> (signal $signal:VCC) (text pin)) ...)
```
(`text`: none, pin, signal, net). Device pinout and parts: use `set`.
