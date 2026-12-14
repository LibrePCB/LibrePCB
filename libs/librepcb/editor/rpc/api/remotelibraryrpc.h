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

#ifndef LIBREPCB_EDITOR_REMOTELIBRARYRPC_H
#define LIBREPCB_EDITOR_REMOTELIBRARYRPC_H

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
 *  Class RemoteLibraryRpc
 ******************************************************************************/

/**
 * @brief The RemoteLibrary RPC API
 *
 * Allows to list, install, update and uninstall remote libraries (i.e. the
 * libraries provided by the configured API servers). Remote libraries are
 * identified by their UUID, no object handles are involved.
 */
class RemoteLibraryRpc final {
  Q_DECLARE_TR_FUNCTIONS(RemoteLibraryRpc)

public:
  // Constructors / Destructor
  RemoteLibraryRpc() = delete;

  /**
   * @brief Fetch all remote libraries. If the application already has the list
   *        ready, this method immediately returns all of them. If the list
   *        needs to be fetched from the configured servers first, an (empty)
   *        notification is sent immediately and the response follows once all
   *        libraries are fetched.
   */
  static void list(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Install/update or uninstall remote libraries in one batch. Note that
   *        dependent libraries will automatically be installed/updated or
   *        uninstalled too. This behavior may change in future releases. Any
   *        pending selection made by the user in the application's library
   *        manager is discarded. If the operation takes some time, an (empty)
   *        notification is sent immediately and the response follows once the
   *        operation is finished. Permissions: `remote_library:write`, or
   *        `remote_library:admin` if any library to be uninstalled (including
   *        dependent libraries) is not available online (or the online
   *        libraries are not fetched yet). IMPORTANT: After calling this
   *        method, use `WorkspaceDb.wait()` to wait for the library changes to
   *        appear in the database!
   */
  static void apply(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get information about a remote library.
   */
  static void get(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
