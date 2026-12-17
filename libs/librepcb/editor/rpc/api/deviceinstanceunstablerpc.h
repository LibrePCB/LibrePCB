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

#ifndef LIBREPCB_EDITOR_DEVICEINSTANCEUNSTABLERPC_H
#define LIBREPCB_EDITOR_DEVICEINSTANCEUNSTABLERPC_H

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
 *  Class DeviceInstanceUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~DeviceInstance RPC API
 *
 * Add and place the devices (footprints) of component instances on a board. The
 * handle is a `~BoardEditor` handle, devices are addressed by the UUID of their
 * component instance. Devices are removed by `~BoardEditor.edit`.
 */
class DeviceInstanceUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(DeviceInstanceUnstableRpc)

public:
  // Constructors / Destructor
  DeviceInstanceUnstableRpc() = delete;

  /**
   * @brief Add the device of a component instance to the board (the library
   *        elements are copied into the project library automatically). Each
   *        component instance can be added only once per board. Its name and
   *        value texts are taken from the footprint.
   */
  static void add(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Move, rotate, flip or replace a device. Only the passed properties
   *        are modified. Traces attached to the pads follow them (but are not
   *        re-routed). Replacing the device or footprint removes traces of pads
   *        which do not exist anymore.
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
