The C++ side is implemented and the whole build (GUI app, CLI and unit tests) compiles and links with no errors. Nothing has been run or tested, as you asked, and nothing is committed.

**The 13 handler files written or rewritten**
- **Library side:** `libraryrpc.cpp`, `libraryelementeditorrpc.cpp`, `symboleditorrpc.cpp`, `packageeditorrpc.cpp`, `componenteditorrpc.cpp`, `deviceeditorrpc.cpp`.
- **Project side:** `netrpc.cpp`, `componentinstancerpc.cpp`, `schematiceditorrpc.cpp`, `symbolinstancerpc.cpp` (now uses UUIDs instead of handles), `boardeditorrpc.cpp`, `deviceinstancerpc.cpp`, `outputjobsrpc.cpp`.
- **Extended:** `ProjectEditor` (`get_circuit`, `obj` in details), `UndoStack` and `RuleCheck` (accept library editor handles; RuleCheck messages gain `locations`), `GraphicsExport` (`get_layers`, region, layers, footprint, path, `regions` result), `WorkspaceDb.get` (returns the `content` tree).
- **Three new helper headers**, registered in `CMakeLists.txt`:
  - `rpcedithelpers.h`: the shared add/update/remove logic for `edit()`, one undo entry per call.
  - `rpclibraryhelpers.h`: library tab lookup and summaries.
  - `rpcprojecthelpers.h`: shared project lookups and device/part setup.

**Changes to existing code** (kept small; GUI behaviour should be unchanged):
- **Library tabs:**
  - The four tabs (symbol, package, component, device) got a throwing `saveNonInteractive()`; the old `save()` wraps it and still shows the error dialog. They also got element getters (`getSymbol()` etc.) and `PackageTab::getCurrentFootprint()`.
  - `LibraryEditorTab` got public `getEditor()`, `getUndoStack()`, `isNewElement()`, `isDirty()`, `runChecksNonInteractive()` and `setMessageApproved()`.
- **App and window:** `LibraryEditor::getTabs()`, `MainWindow::getCurrentTab()`, `WindowSection::getCurrentTab()` (now public), and `GuiApplication::openLibraryNonInteractive()`. The existing `openLibrary()` now wraps the latter.
- **Schematic remover (decision R1):** `CmdRemoveSelectedSchematicItems` got a second constructor that takes a schematic and explicit item sets, so no scene is needed. The scene path works as before.
- **Core:**
  - `ProjectLoader::createSchematicNetSegment()`, `createBoardNetSegment()` and `createBoardPlane()`, which the loaders now use too.
  - `Board::serialize()` and `Schematic::serialize()`, split out of `save()`.
  - `LibraryBaseElement::serialize()`, a public no-argument overload. Derived classes hide it, so it has to be called through the base class.
  - An optional `region` in `GraphicsExportSettings`; `GraphicsExport::calcSourceRect()` is now public and uses it.
- **Formatting:** I ran `dev/format_code.sh` on the changes; it only reformatted lines I wrote.

**Things you should know**
- **Spec vs. code mismatches:**
  - `Workspace.get` still leaves out `projects_path` and `libraries_path`. The existing code does this deliberately "for privacy/security reasons", but the YAML documents both fields. Should the YAML drop them, or the code add them?
  - New packages get a default footprint and new components a default variant, the same as the GUI does. The YAML says the new element is "empty". I didn't edit the YAML, because that would also require re-running `gen.py`.
  - `SchematicEditor.remove` uses `CmdSchematicRemove`, as the GUI does. I didn't check whether that really removes components whose last symbol was on that sheet, as the YAML claims.
- **Behaviour change:** `GraphicsExport.run` now exports with 0 margins instead of the default 10 mm. Without this, the `regions` pixel↔coordinate mapping wouldn't be exact.
- **Existing bug, not fixed:** in `RuleCheck.set`, the DRC branch replies with `RpcInternalError` even when it succeeded (there's a TODO next to it).
- **Remaining compiler warnings:** three, all in code that was already there: `projecteditorrpc.cpp:168`, `rpchelpers.h:547` and `rulecheckrpc.cpp:71`. I fixed the one warning my new code caused.
- **Possible dialogs:** opening a library or element that is locked still shows the existing lock dialog, the same as `ProjectEditor.open`.
- **`edit()` failures:** if the user is in the middle of a tool in the GUI, `edit()` fails with the undo stack's own error, as decided in Q3.