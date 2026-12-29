# Workflow: Library elements

Conventions (naming, origins, layers, texts): `help('library-conventions')`.

Order: **symbol** and **package** first, then **component** (needs the
symbols), then **device** (needs component and package). Each `*_create`
tool saves the element and waits until it is available.
Set `categories` on each new element (find them with `library_search`
type 'component_category' / 'package_category'); otherwise the check
reports "No categories set".

0. **Library:** new elements go into the 'Agent Library' by default
   (created automatically, separate from the user's own libraries). Pass
   `library` only if the user wants another one (e.g. 'My Library', or
   one per project: `library_create`).
1. **Symbol** (`symbol_create`): pins on the 2.54 mm grid (snapped), outer
   pin ends on the body edge plus pin length; ICs have pins on the left
   (rotation 0) and right (rotation 180) only, grouped by function: VCC
   at the top left, GND below it (5.08 mm if a decoupling capacitor goes
   between them), then inputs on the left, outputs on the right. Body e.g.
   from [-7.62, 5.08] to [7.62, -5.08]. Pin names like the datasheet (VCC,
   GND, SDA, ...). Generic symbols exist in the official libraries (e.g.
   resistor, capacitor) - reuse them.
2. **Package** (`package_create`): pads from the datasheet's recommended
   land pattern, origin in the body center, pad names as in the datasheet
   ('1', '2', ... or 'A1'), body size, `legend` true for a silkscreen
   outline with pin 1 marker. Exposed pads: a big pad with `paste` false
   plus custom paste if needed.
3. **Component** (`component_create`): from the symbol (or `gates` for
   multi-gate parts); set `prefix` (U, R, C, L, D, Q, J, ...), signal roles
   (power, input, output, ...) and `required` for pins which must be
   connected.
4. **Device** (`device_create`): component + package. Pads and signals
   with equal names are mapped automatically; otherwise give `pinout`
   {pad name: signal name}. Add `parts` (MPN, manufacturer).
5. Check: each tool returns the library check messages; fix them with
   `edit` target 'library_element' (`keep_open` true keeps the editor open,
   otherwise open it again with `get_content` what 'library_element' plus
   'type'), then `library_element_save`.

**Editing an element open in LibrePCB** (e.g. "help me design this
package"): `status` lists the open editors (the 'current' one is shown to
the user). `get_content` what 'library_element' returns all items with
UUIDs; `edit` target 'library_element' adds/updates/removes items (with
`footprint` for footprint items of packages, `variant` for gates of
components) and changes properties with `set`; each call is one undo step
in that editor. `render` target 'library_element' shows symbols and
footprints, `run_checks` 'library' the check messages. Ask before saving.

Layers in packages: top_cu/bot_cu (pads are added via 'pad'), top_legend
(silkscreen), top_documentation, top_package_outlines (body), top_courtyard,
top_names/top_values (texts {{NAME}}/{{VALUE}}), top_stop_mask,
top_solder_paste, brd_cutouts. In symbols: sym_outlines, sym_hidden_grab_areas,
sym_names, sym_values, sym_pin_names.
