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

#ifndef LIBREPCB_EDITOR_LIBRARYUNSTABLERPC_H
#define LIBREPCB_EDITOR_LIBRARYUNSTABLERPC_H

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
 *  Class LibraryUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~Library RPC API
 *
 * Create local libraries. Existing libraries are listed by
 * `~WorkspaceDb.query_sql`, library elements are created and modified with the
 * library element editors (e.g. `~SymbolEditor`).
 */
class LibraryUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(LibraryUnstableRpc)

public:
  // Constructors / Destructor
  LibraryUnstableRpc() = delete;

  /**
   * @brief Create a new, empty local library in the workspace (the same way as
   *        the "Create Library" tab of the application does). Call
   *        `~WorkspaceDb.wait()` afterwards before querying the database.
   *        Permissions: `library:write` for the new library directory, or
   *        `library:admin` (requested from the user) if the client has only
   *        `library:read`. Afterwards, the client has `library:admin`
   *        permission for the created library.
   */
  static void create(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
