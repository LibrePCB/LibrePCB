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

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "deviceinstancerpc.h"

#include "../../project/board/boardeditor.h"
#include "../../project/cmd/cmdadddevicetoboard.h"
#include "../../project/cmd/cmddeviceinstanceeditall.h"
#include "../../project/cmd/cmdreplacedevice.h"
#include "../../project/projecteditor.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/pkg/footprint.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/items/bi_device.h>
#include <librepcb/core/project/circuit/componentassemblyoption.h>
#include <librepcb/core/project/circuit/componentinstance.h>
#include <librepcb/core/project/project.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

static QVariantMap details(const BI_Device& obj) {
  return {
      {"component", toVariant(obj.getComponentInstanceUuid())},
      {"device", toVariant(obj.getLibDevice().getUuid())},
      {"footprint", toVariant(obj.getLibFootprint().getUuid())},
      {"position", toVariant(obj.getPosition())},
      {"rotation", toVariant(obj.getRotation())},
      {"mirror", obj.getMirrored()},
      {"locked", obj.isLocked()},
  };
}

static BI_Device& getDevice(Board& board, const Uuid& uuid) {
  if (BI_Device* device = board.getDeviceInstanceByComponentUuid(uuid)) {
    return *device;
  }
  throw RpcInvalidArgs(
      QString("Device '%1' does not exist on the board.").arg(uuid.toStr()));
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void DeviceInstanceRpc::add(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  // Library elements are added from the workspace libraries.
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Read);
  Board& board = editor.getBoard();
  ComponentInstance& cmp =
      getComponentInstanceArg(board.getProject(), request, "component");
  if (board.getDeviceInstanceByComponentUuid(cmp.getUuid())) {
    throw RpcInvalidArgs("The component is already placed on this board.");
  }
  std::optional<Uuid> deviceUuid = getOptionalArg<Uuid>(request, "device");
  if ((!deviceUuid) && (!cmp.getAssemblyOptions().isEmpty())) {
    deviceUuid = cmp.getAssemblyOptions().first()->getDevice();
  }
  if (!deviceUuid) {
    throw RpcInvalidArgs(
        "No device specified and the component has no assembly option.");
  }
  auto cmd = new CmdAddDeviceToBoard(
      editor.getProjectEditor().getWorkspace(), board, cmp, *deviceUuid,
      getOptionalArg<Uuid>(request, "footprint"), std::nullopt,
      getArg<Point>(request, "position"),
      getOptionalArg<Angle>(request, "rotation").value_or(Angle(0)),
      getOptionalArg<bool>(request, "mirror").value_or(false));
  editor.getProjectEditor().getUndoStack().execCmd(cmd);  // can throw
  request.send(details(getDevice(board, cmp.getUuid())));
}

void DeviceInstanceRpc::set(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  // Library elements are added from the workspace libraries.
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Read);
  Board& board = editor.getBoard();
  const Uuid cmpUuid = getArg<Uuid>(request, "component");
  BI_Device* device = &getDevice(board, cmpUuid);
  const auto deviceUuid = getOptionalArg<Uuid>(request, "device");
  const auto footprintUuid = getOptionalArg<Uuid>(request, "footprint");

  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Modify Device"));
  if ((deviceUuid && (*deviceUuid != device->getLibDevice().getUuid())) ||
      (footprintUuid &&
       (*footprintUuid != device->getLibFootprint().getUuid()))) {
    transaction.append(new CmdReplaceDevice(
        editor.getProjectEditor().getWorkspace(), board, *device,
        deviceUuid.value_or(device->getLibDevice().getUuid()),
        footprintUuid));  // can throw
    device = &getDevice(board, cmpUuid);  // Device object was replaced.
  }
  auto cmd = std::make_unique<CmdDeviceInstanceEditAll>(*device);
  if (auto v = getOptionalArg<Point>(request, "position")) {
    cmd->setPosition(*v, false);
  }
  if (auto v = getOptionalArg<Angle>(request, "rotation")) {
    cmd->setRotation(*v, false);
  }
  if (auto v = getOptionalArg<bool>(request, "mirror")) {
    cmd->setMirrored(*v, board.getInnerLayerCount(), false);  // can throw
  }
  if (auto v = getOptionalArg<bool>(request, "locked")) {
    cmd->setLocked(*v);
  }
  transaction.append(cmd.release());  // can throw
  transaction.commit();  // can throw
  request.send(details(*device));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
