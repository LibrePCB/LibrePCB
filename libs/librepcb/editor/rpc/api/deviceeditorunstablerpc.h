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

#ifndef LIBREPCB_EDITOR_DEVICEEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_DEVICEEDITORUNSTABLERPC_H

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
 *  Class DeviceEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~DeviceEditor RPC API
 *
 * Create and modify devices. The handle is a `~LibraryElementEditor` handle of
 * a device editor. Use `~LibraryElementEditor` for opening, reading, saving and
 * closing. Devices have no `edit` method, since their pads are determined by
 * the package (only their signal assignment is set), and their parts have no
 * UUIDs.
 */
class DeviceEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(DeviceEditorUnstableRpc)

public:
  // Constructors / Destructor
  DeviceEditorUnstableRpc() = delete;

  /**
   * @brief Create a new device and open it in an editor tab. The device is
   *        empty and not saved yet (it will be saved to the given library by
   *        `~LibraryElementEditor.save`). Permissions: `library:write` for the
   *        target library.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set the metadata and properties of the device. Only the passed
   *        properties are modified.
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
