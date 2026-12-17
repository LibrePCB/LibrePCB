# Workflow: Review a design

Review what the user asks for: the **circuit** (schematic), the **board**,
or both if they just ask for a review. Do not modify the project unless
the user asks for fixes; report the findings ordered by severity (errors
which break the function first, then risks, then improvements), each with
the affected parts/nets and a suggested fix.

## Automated checks

Run `run_checks` 'erc' (circuit) and/or a full `run_checks` 'drc'
(board), and `parts_info` for the availability of the parts. Report
their messages and `guideline_warnings` (or fix them if asked). Do not
check manually what these checks cover; spend the review on what they
cannot see.

## Circuit

1. **Understand it:** read the schematic (`netlist_get`, `parts_list`,
   `render` each sheet) and identify the functional blocks.
2. **Read the datasheets** of the active and non-trivial parts (ICs,
   regulators, transistors, connectors, crystals, ...): `parts_info`
   returns their URLs, or search by MPN on the web (if you cannot access
   them, tell the user what remains unverified). Do not rely on memory
   where details matter.
3. **Verify the function** of each block and of the whole circuit
   against the datasheets, no matter how complex it is: pinout and pin
   functions, operating conditions and absolute maximum ratings, required
   external circuitry (application circuit), configuration and strapping
   pins, logic levels and interfaces between the parts, power supply and
   power sequencing, component values and ratings, protection where
   needed.
4. **Summarize the function** for the user: what the circuit does,
   block by block (supply voltages, interfaces, configuration), so they
   can confirm it matches their expectations. Point out assumptions you
   had to make.

## Board

Assume the circuit is correct (reviewed separately or before); check
that the board implements it as intended and as the datasheets recommend
(layout guidelines):

- Footprints match the chosen parts (package, pinout, orientation of
  polarized parts and pin 1 markers).
- Placement: decoupling close to its pins, critical parts (crystals,
  regulators, high-speed or sensitive signals, antennas) as recommended
  in the datasheets, connectors reachable and correctly oriented,
  mechanical constraints (mounting holes, board size, enclosure).
- Routing: trace widths for the currents, return paths and the GND
  plane (not cut by traces), thermal design of power parts, length or
  impedance requirements where the datasheets have them.
- Manufacturing and assembly: DRC settings matching the manufacturer,
  readable silkscreen, `render` both sides and the 3D view.
