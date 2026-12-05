# Layers

**Board copper:** `top_cu`, `in1_cu` ... `inN_cu` (inner layers, see
`board_setup`), `bot_cu`. Tools accept 'top', 'bottom', 'inner1'...

**Board (top side, bottom: replace `top_` by `bot_`):**
- `top_legend` silkscreen, `top_names` / `top_values` part name/value texts
  (the silkscreen output contains `top_legend` and `top_names` by default,
  see `get_content` 'board' type `silkscreen_layers_top`; values appear
  only in assembly drawings)
- `top_documentation`, `top_package_outlines`, `top_courtyard`
- `top_stop_mask`, `top_solder_paste`, `top_glue`
- `brd_outlines` board outline, `brd_cutouts` cutouts inside the board,
  `brd_plated_cutouts`, `brd_documentation`, `brd_comments`, `brd_guide`,
  `brd_measures`, `brd_alignment`

**Schematic:** `sch_documentation` (texts, graphics), `sch_comments`,
`sch_guide`, `sch_frames`; symbols: `sym_outlines`,
`sym_names`, `sym_values`, `sym_pin_names`, `sym_hidden_grab_areas`.

**Rendering** (`render` with `layers`) uses color role names instead, e.g.
`board_copper_top`, `board_outlines`, `schematic_symbol_outlines`; list
them with `render` `list_layers` true.
