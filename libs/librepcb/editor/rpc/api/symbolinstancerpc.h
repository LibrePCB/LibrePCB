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

#ifndef LIBREPCB_EDITOR_SYMBOLINSTANCERPC_H
#define LIBREPCB_EDITOR_SYMBOLINSTANCERPC_H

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
 *  Class SymbolInstanceRpc
 ******************************************************************************/

/**
 * @brief The SymbolInstance RPC API
 *
 * Read, add and place the symbol instances of a schematic. The handle is a
 * `SchematicEditor` handle, the symbols are addressed by UUID. Symbols are
 * removed by `SchematicEditor.edit` (or together with their component by
 * `ComponentInstance.remove`). Component properties (designator, value,
 * attributes, device) are modified by `ComponentInstance.set`.
 */
class SymbolInstanceRpc final {
  Q_DECLARE_TR_FUNCTIONS(SymbolInstanceRpc)

public:
  // Constructors / Destructor
  SymbolInstanceRpc() = delete;

  /**
   * @brief List all symbol instances of a schematic, with their pins.
   */
  static void list(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get details about a symbol instance.
   */
  static void get(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Move, rotate or mirror a symbol instance. Only the passed properties
   *        are modified. Wires attached to the pins follow them (but are not
   *        re-routed, update the net segments afterwards if needed).
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add a new component to the circuit, and its first gate as symbol to
   *        the schematic (the library elements are copied into the project
   *        library automatically). For components with several gates, add the
   *        other gates with `add_gate`.
   */
  static void add(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add a symbol of an already existing component (i.e. another gate of
   *        a multi-gate component) to the schematic.
   */
  static void add_gate(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
