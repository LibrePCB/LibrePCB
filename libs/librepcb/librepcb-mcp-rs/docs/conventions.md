# Conventions and pitfalls

- **Units:** mm and degrees everywhere (except `rpc_call`: nanometers and
  microdegrees). Positive angles are counter-clockwise; Y points up (in
  rendered images it points down, see the corner coordinates in the result).
- **Grid:** schematics use 2.54 mm (pins, symbols, wires); boards are free,
  but keep values tidy (e.g. 0.1 mm steps).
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
- **Rule check approvals** are not available: fix the messages, or explain
  intended ones to the user.
- **Courtyards** of placed devices come from the project's library copy of
  the package; devices without courtyard use the pad area.
