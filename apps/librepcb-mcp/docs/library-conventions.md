# Library conventions (summary)

Source: https://librepcb.org/docs/library-conventions/ (follow the user's
own conventions if they differ).

## All elements

- Names in Title Case, American English. Component categories plural
  ("Diodes"), package categories singular ("Chip Resistor").
- Description: empty if obvious from the name, else a short first line;
  sentences end with a period.
- Keywords: lowercase, comma-separated without spaces, not repeating the
  name ("soic8,schmitt trigger").
- Version of new elements: 0.1.

## Symbols

- Generic symbols for generic parts (reuse the official 'LibrePCB ...'
  libraries, e.g. 'LibrePCB Base'); specific ICs get their own symbol.
- Origin at the center of the body (on the 2.54 mm grid). All outline
  vertices on the 2.54 mm grid; outline: layer sym_outlines, width 0.2,
  not filled, grab area.
- ICs: pins only on the left and right side (no vertical pins), grouped
  by function, keeping the typical application in mind: supply pins (VCC)
  at the top left, GND below them (5.08 mm below VCC if a decoupling
  capacitor is needed between them). Pin length 2.54 mm.
- Pin names: abbreviated function (A/C for a diode), otherwise numbers
  from 1 (top left, counter-clockwise).
- Texts: {{NAME}} on sym_names at the top-left body corner (align left
  bottom), {{VALUE}} on sym_values at the bottom-left corner (align left
  top), height 2.5, rotation 0 (`symbol_create` does this).

## Packages

- Names per IPC/Footprint Expert (e.g. 'SOT23-5P95_280X145L60', common
  names like 'SOT23-5' in keywords), pin count with hyphen ('DIP-8'),
  imperial size in parentheses ('RESC2012X70 (0805)'), manufacturer
  specific: 'MOLEX_53261-06'.
- One package pad per electrical lead (also unused or internally
  connected ones); pad names per IPC-7351 or datasheet numbers.
- Footprints: variants for mounting (vertical/horizontal), soldering and
  density levels A/B/C; the first (default) one is density B for reflow.
- Origin exactly at the body center; top view; pin 1 top left (connectors:
  pin 1 at the top).
- top_legend: minimal (outline around the body, not under it, pin-1
  marker), line width 0.2 (min 0.1), at least 0.15 mm from copper.
- top_documentation: exact body outline (line outer edges on the body
  edge) and leads.
- top_package_outlines: one polygon of the body incl. leads, width 0.
- top_courtyard: one polygon, width 0, offset 0.2 mm (SMT) / 0.4 mm (THT)
  to the outline, 0.1 mm to pads.
- Texts: {{NAME}} on top_names (align center bottom, slightly above the
  body), {{VALUE}} on top_values (center top, below the body), height 1.0,
  stroke width 0.2, auto-rotate, not over pads or the legend.
