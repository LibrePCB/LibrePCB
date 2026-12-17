# Conventions and pitfalls

- **Units:** mm and degrees everywhere (except `rpc_call`: nanometers and
  microdegrees). Positive angles are counter-clockwise; Y points up (in
  rendered images it points down, see the corner coordinates in the result).
- **Grid:** schematics and symbols always use 2.54 mm (symbols, pins,
  wires, labels): the composite tools snap positions, `edit` rejects
  off-grid positions. Boards: devices on the board grid (`board_place`
  snaps to it).
- **Clean-up:** after each change of wires/traces, the modified net
  segments are simplified like in the GUI (redundant junctions merged,
  collinear lines joined, segments sharing a pad joined), so junction
  UUIDs of new items may change: re-read them before referencing them.
- **Attribute values** with SI prefix: '10k', '4.7u', '100n', '16V', '2R2'.
- **Values** like `{{RESISTANCE}}` are placeholders filled from attributes.
- **Names:** designators are unique per project, net names too. Nets named
  automatically ('N1') get renamed when connected to a named net.
- **Library changes** appear in the workspace only after saving the
  element (the `*_create` tools do that); a project uses copies of the
  library elements.
- **Undo:** each modifying tool call is one undo step (some composite tools
  make a few), in the project or in the library editor.
- **Editors:** if the user is in the middle of a tool in LibrePCB (e.g.
  drawing a wire), modifications fail; ask them to finish (Esc).
- **Saving:** changes are not saved automatically, use `project_save` /
  `library_element_save` (ask the user when working on their files).
- **Rule check approvals:** fix the messages, or explain intended ones to
  the user. Approve messages (run_checks 'approve') only if the user agrees
  that they are acceptable.
- **Courtyards** of placed devices come from the project's library copy of
  the package; devices without courtyard use the pad area.
