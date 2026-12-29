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

#ifndef LIBREPCB_EDITOR_NETUNSTABLERPC_H
#define LIBREPCB_EDITOR_NETUNSTABLERPC_H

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
 *  Class NetUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~Net RPC API
 *
 * Add, modify and remove nets (net signals) of a project. The handle is a
 * `~ProjectEditor` handle. Nets are listed by `~ProjectEditor.get_circuit`.
 */
class NetUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(NetUnstableRpc)

public:
  // Constructors / Destructor
  NetUnstableRpc() = delete;

  /**
   * @brief Add a new, unconnected net to the project (in the default net
   *        class). Nets are connected to pins by adding net segments to
   *        schematics (see `~SchematicEditor.edit`).
   */
  static void add(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Rename a net.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Merge a net into another net (e.g. before wiring two pins of
   *        different nets together). All schematic and board items of the
   *        merged net are moved to the target net, then the merged net is
   *        removed.
   */
  static void merge(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Remove a net. Fails if the net is still in use (i.e. connected to
   *        any pin or contained in any schematic or board).
   */
  static void remove(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
