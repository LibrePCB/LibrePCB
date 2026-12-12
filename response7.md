I've read the whole transcript and traced every failure back to the code. Nothing is changed yet.

The first part of the session (up to "the mcp server got a big rework") used the old Python MCP server, so I only took the port lesson from it. Everything else below is from the new Rust bridge run.

## What happened

The LLM made good choices about parts and workflow. It still failed to produce a DRC-clean board because the tools kept breaking. It had to fall back to raw `edit` calls with library UUIDs it dug up by hand, and those calls failed too. In the end it gave up and blamed "tooling in this LibrePCB/MCP build", which was correct. My mock tests didn't catch any of this because the mock data had clean pin and pad names and existing net segments.

## Blockers (bugs)

| #   | Issue                                                                                                                                                                                                                      | Cause                                                                                                                                                             | Fix                                                                                                                           |
| --- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------- |
| 1   | Every schematic pin name is `""`. So `schematic_connect`, `$pin:`, `netlist_get` and `parts_list` were unusable, and every connection had to be written as raw `edit` with library pin UUIDs.                              | `SymbolInstanceRpc` returns `SI_SymbolPin::getName()`. That is the *displayed* text, which is empty when the pin display type is "none" (as for R, LED, BT, SW).  | C++: return `*obj.getLibPin().getName()`. Optionally add the signal name as a separate field.                                 |
| 2   | Board pad names come back as `"2\nLED1_A"` or `"1:C\nGND"`. So `U1.3`-style pad references and `$pad:` never match.                                                                                                        | `BoardEditorRpc` returns `BI_Pad::getText()`, the displayed pad text with the net name appended.                                                                  | C++: return `*pkgPad->getName()` (empty for pads that have no package pad).                                                   |
| 3   | `board_route` panics on any trace whose two ends are not yet in a net segment, i.e. every first pad-to-pad trace.                                                                                                          | `&segs[1..]` on an empty list (`board.rs:920`).                                                                                                                   | `segs.iter().skip(1)`.                                                                                                        |
| 4   | Removing a whole board net segment returns "removed 1" but does nothing. Updating one fails with "item exists already". The LLM then got "multiple net segments connected to pad" because the old segment was still there. | `CmdRemoveBoardItems::removeNetSegments()` only stores the segments; `performExecute()` never uses them. This is an old unused method; the RPC is its first user. | C++: when removing a whole segment, expand it into its traces, vias, junctions and pads. The schematic RPC already does this. |
| 5   | `board_route` never attaches a pad end to the segment that pad is already in. The second trace to an already routed pad fails with "multiple net segments".                                                                | The pad branch of `Router::resolve` always sets `seg: None`.                                                                                                      | Look up the segment whose traces already reference that device pad.                                                           |

## Smaller bugs

6. **Pad layers are wrong:** every pad reports both copper sides plus all mask and paste layers, even SMD pads. `BI_Pad` stores entries for every layer, including empty ones. The per-pad layer check in `board_route` is therefore ineffective. Fix: skip layers that have no outlines.
7. **Unrounded numbers are rejected:** `26.669999999999998` in `edit` text was refused by LibrePCB. Fix: when parsing S-expression text, round all numbers to whole nm (6 decimals in mm).
8. **Failed `edit` leaves nets behind:** the nets created for `$net:` stay even though the edit failed. Fix: undo the net creation when the edit fails.
9. **Placement outside the board isn't reported:** BT1's courtyard reached x = −5.1 and its + pad sat at x = −3.1, outside the outline. `board_place` returned this without comment. Fix: warn when a courtyard is outside the outline or overlaps another one.
10. **`run_checks` message ids are junk:** they show as `"<235 bytes of binary data>"`. Fix: drop them, or show them as hex.
11. **Empty results aren't explained:**
    - `get_content` returns `null` when nothing matches.
    - `board_items types:['pad']` silently returns nothing unless `area` or `net` is given.

    Fix: return a hint in both cases.
12. **Pins collapse in the `parts_add` result:** pins are keyed by name, so duplicate or empty names drop pins. Fix: return a list instead.
13. **Misleading error text:** "several gates have it" appeared when one gate has several pins with the same name.

## Weak points of the tool set

14. **MPNs are only possible through a custom library.** `parts_add`/`parts_modify` only accept MPNs from the device's library parts. Generic Base parts have none, so the LLM had to create a library, a package and four devices just to get MPNs into the BOM. The RPC already accepts any `{mpn, manufacturer}`. Fix: allow a custom MPN plus manufacturer (with a note that it isn't from the library).
15. **No check of new traces against other copper.** The LLM drew straight lines through other copper and through BT1's mounting holes, which gave 10 clearance errors. Recommendation: `board_route` checks each new trace against other-net copper, holes and the outline (reusing the `board_items` "free" logic) and returns warnings. It could optionally run DRC and report only the messages near the new traces.
16. **Pads of one signal must be connected.** The 4-pad tactile switch needed traces between its paired pads (SW1:1↔2, 3↔4). The LLM assumed they were connected inside the switch. Fix: `board_status` flags air wires between pads of the same part, and a sentence in the docs.
17. **Docs say to replace a net segment with add + remove in one call.** That fails, because add runs before remove. Once #4 is fixed, recommend `update` for net segments, or let `edit` turn that case into remove-then-add itself. Also map the C++ "multiple net segments" error to a hint: put all traces at a pad into one segment, or use `board_route`.
18. **`project_create` fails after closing a new project with discard.** The files stay on disk. Fix: the error should suggest `project_open` or another name, and the `project_close` result should say the files remain.
19. **New library elements fail their check with "No categories set".** The `*_create` tools accept categories, but the LLM didn't know which to use. Fix: say in the result how to fix it, or suggest categories that match the keywords.
20. **Port fallback isn't handled.** The GUI binds the next port (19537) if 19536 is busy. That happened in the Docker setup, and the bridge only ever tries 19536. Recommendation: try 19536–19545, plus a `LIBREPCB_RPC_PORT` environment variable. This changes the "hardcoded port" decision, so it's your call.
21. **Inline images don't show in the OpenCode web chat** (old server). That's a client limitation. A low-priority option is a `save_to` path on `render`.

## Recommended order

1. **C++ fixes #1, #2, #4 and #6.** They are small and remove most of the trouble.
2. **Bridge fixes #3, #5, #7, #8 and #10–13.**
3. **Agent-friendliness: #14, #15, #9 and #16.** These are what stand between the LLM and a DRC-clean board.
4. **Docs and hints: #17–19.**
5. **A real end-to-end test.** Add a scripted smoke run of this exact scenario against the real GUI: battery, button, two LEDs, connect, place, route, DRC, outputs. Also build the mock data from a real session dump, so the mock stops hiding issues like #1 and #2.