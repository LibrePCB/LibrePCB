/*
 * LibrePCB - Professional EDA for everyone!
 * Copyright (C) 2013 LibrePCB Developers, see AUTHORS.md for contributors.
 * https://librepcb.org/
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// GENERATED FILE! DO NOT MODIFY!
// Run `uv run --directory rpc gen.py` to re-generate.

#ifndef LIBREPCB_EDITOR_LIBRARYELEMENTEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_LIBRARYELEMENTEDITORUNSTABLERPC_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <QtCore>

/*******************************************************************************
 *  Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {

class RpcRequest;
struct RpcContext;

namespace rpc {

/*******************************************************************************
 *  Class LibraryElementEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~LibraryElementEditor RPC API
 *
 * A library element (symbol, package, component or device) opened in an editor
 * tab of the application. The handle refers to the editor tab: It becomes
 * invalid when the tab is closed (also if closed by the user). Each editor has
 * its own undo stack (see `~UndoStack`), and all modifications are done on that
 * stack, visible to the user in the editor. This class provides the operations
 * common to all library element types. The type-specific operations are
 * provided by `~SymbolEditor`, `~PackageEditor`, `~ComponentEditor` and
 * `~DeviceEditor`, which take the same handle. Modifications fail if the user
 * currently has an active editor tool (e.g. drawing a polygon), or if the
 * library is read-only (e.g. a remote library).
 */
class LibraryElementEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(LibraryElementEditorUnstableRpc)

public:
  // Constructors / Destructor
  LibraryElementEditorUnstableRpc() = delete;

  /**
   * @brief List all open library element editors (of all windows), e.g. to find
   *        the element the user is currently working on.
   */
  static void list(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Open an existing library element in an editor tab. If the element is
   *        already open, nothing is changed and the already open editor is
   *        returned. Permissions: `library:read` for the library of the
   *        element.
   */
  static void open(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get the current state of a library element editor.
   */
  static void get(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Save the library element to disk (into its library). Afterwards,
   *        call `~WorkspaceDb.wait()` before using the element in projects or
   *        other library elements.
   */
  static void save(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Close the editor tab. If there are unsaved changes, closing fails
   *        unless `discard` is set (call `save` first, if desired). New
   *        elements which were never saved are lost then. Permissions:
   *        `library:read`, or `library:admin` to discard unsaved changes (they
   *        might have been made by the user). For new elements which were never
   *        saved, `library:write` is enough to discard them.
   */
  static void close(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
