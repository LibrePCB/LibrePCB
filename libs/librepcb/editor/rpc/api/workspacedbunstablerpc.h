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

#ifndef LIBREPCB_EDITOR_WORKSPACEDBUNSTABLERPC_H
#define LIBREPCB_EDITOR_WORKSPACEDBUNSTABLERPC_H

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
 *  Class WorkspaceDbUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~WorkspaceDb RPC API
 *
 * The library database of the currently opened workspace. IMPORTANT: After the
 * app startup, and after each modification of the local or remote libraries
 * (install/remove/create/edit), call `wait()` before accessing the database
 * again. Otherwise, the database may not reflect the changes yet, i.e. returns
 * outdated information.
 */
class WorkspaceDbUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(WorkspaceDbUnstableRpc)

public:
  // Constructors / Destructor
  WorkspaceDbUnstableRpc() = delete;

  /**
   * @brief Wait for the library rescan to complete. If the database is already
   *        up-to-date, this method returns immediately. If a scan is currently
   *        in progress or scheduled, the method blocks until the scan finished.
   *        During the scan, progress notifications will be emitted.
   */
  static void wait(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Query the SQLite database directly (read-only). To inspect the
   *        database scheme, you may use this query: Only queries starting with
   *        `SELECT` or `WITH` are allowed. SELECT sql FROM sqlite_schema WHERE
   *        sql IS NOT NULL ATTENTION: This is a low-level, unstable method! The
   *        SQLite database scheme may change between LibrePCB releases without
   *        notice. This method may be removed in future.
   */
  static void query_sql(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get the content of a specific library element (e.g. to inspect the
   *        pins of a symbol or the signals of a component). This accesses not
   *        only the database, but also loads the library element from disk. So
   *        this is a more heavy operation and may take a few milliseconds up to
   *        maybe a second. The data will be cached - any further call on the
   *        same library element will be responded from memory, as long as no
   *        library rescan was started in the mean time (rescan invalidates the
   *        cache). Note that unsaved modifications in open library element
   *        editors are not contained (use `~LibraryElementEditor.get` instead).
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
