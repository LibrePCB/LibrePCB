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

#ifndef LIBREPCB_EDITOR_COMPONENTINSTANCEUNSTABLERPC_H
#define LIBREPCB_EDITOR_COMPONENTINSTANCEUNSTABLERPC_H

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
 *  Class ComponentInstanceUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~ComponentInstance RPC API
 *
 * Modify and remove the component instances (parts) of a project's circuit. The
 * handle is a `~ProjectEditor` handle. Component instances are listed by
 * `~ProjectEditor.get_circuit` and created by `~SymbolInstance.add` (together
 * with their first symbol).
 */
class ComponentInstanceUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(ComponentInstanceUnstableRpc)

public:
  // Constructors / Destructor
  ComponentInstanceUnstableRpc() = delete;

  /**
   * @brief Set properties of a component instance. Only the passed properties
   *        are modified.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Remove a component instance from the project, including all its
   *        symbols (with the wires attached to their pins) in all schematics
   *        and its devices (with the traces attached to their pads) in all
   *        boards.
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
