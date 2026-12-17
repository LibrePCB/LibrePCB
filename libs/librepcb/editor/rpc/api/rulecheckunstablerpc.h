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

#ifndef LIBREPCB_EDITOR_RULECHECKUNSTABLERPC_H
#define LIBREPCB_EDITOR_RULECHECKUNSTABLERPC_H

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
 *  Class RuleCheckUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~RuleCheck RPC API
 *
 * Various kinds of rule checks - library element checks, electrical rule check
 * (ERC), and design rule check (DRC). The handle determines the check: a
 * `~LibraryElementEditor` handle runs the library element checks, a
 * `~ProjectEditor` handle the ERC, and a `~BoardEditor` handle the DRC (which
 * rebuilds the planes first).
 */
class RuleCheckUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(RuleCheckUnstableRpc)

public:
  // Constructors / Destructor
  RuleCheckUnstableRpc() = delete;

  /**
   * @brief Runs the check and return all emitted messages, together with their
   *        approved state. Permissions: `project:read` resp. `library:read` for
   *        the project or library of the object.
   */
  static void run(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set the approved state of multiple messages (bulk setter). The
   *        handles of a previous `run()` call are only valid as long as the
   *        messages did not change. Handles of non-existent messages are
   *        rejected (for the DRC, the messages of the last run are considered).
   *        Permissions: `project:write` resp. `library:write` for the project
   *        or library of the object.
   */
  static void set(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
