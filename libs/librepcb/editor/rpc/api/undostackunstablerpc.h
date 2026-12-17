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

#ifndef LIBREPCB_EDITOR_UNDOSTACKUNSTABLERPC_H
#define LIBREPCB_EDITOR_UNDOSTACKUNSTABLERPC_H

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
 *  Class UndoStackUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~UndoStack RPC API
 *
 * The undo stack of an open document. The handle is either a `~ProjectEditor`
 * handle (for the project including all its schematics and boards) or a
 * `~LibraryElementEditor` handle.
 */
class UndoStackUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(UndoStackUnstableRpc)

public:
  // Constructors / Destructor
  UndoStackUnstableRpc() = delete;

  /**
   * @brief Get the state of the undo stack. Permissions: `project:read` resp.
   *        `library:read` for the project or library of the object.
   */
  static void get(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Undo the last command, then return the new state. If there is
   *        nothing to undo, the command fails with an error. Permissions:
   *        `project:write` resp. `library:write` for the project or library of
   *        the object.
   */
  static void undo(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Redo the last undone the last command, then return the new state. If
   *        there is nothing to redo, the command fails with an error.
   *        Permissions: `project:write` resp. `library:write` for the project
   *        or library of the object.
   */
  static void redo(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
