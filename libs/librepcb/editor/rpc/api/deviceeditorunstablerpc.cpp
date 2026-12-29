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
#include "deviceeditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../library/cmd/cmddeviceedit.h"
#include "../../library/cmd/cmddevicepadsignalmapitemedit.h"
#include "../../library/dev/devicetab.h"
#include "../../library/libraryeditor.h"
#include "../../library/libraryelementcache.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/dev/devicepadsignalmap.h>
#include <librepcb/core/library/dev/part.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void DeviceEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  LibraryEditor& editor = getTargetLibraryEditor(ctx, request);
  auto element = std::make_unique<Device>(
      Uuid::createRandom(), Version::fromString("0.1"),
      ctx.app.getWorkspace().getSettings().userName.get(),
      QDateTime::currentDateTime(), getArg<ElementName>(request, "name"),
      QString(), QString(), Uuid::createRandom(),
      Uuid::createRandom());  // can throw
  DeviceTab& tab =
      addLibraryElementTab<DeviceTab>(ctx.app, editor, std::move(element));
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void DeviceEditorUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  DeviceTab& tab = getObject<DeviceTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  Device& device = tab.getDevice();
  const LibraryElementCache& cache = ctx.app.getLibraryElementCache();
  UndoStackTransaction transaction(tab.getUndoStack(),
                                   tr("Edit Device Properties"));

  // Metadata, component and package.
  std::shared_ptr<const Component> component;
  std::shared_ptr<const Package> package;
  auto cmd = std::make_unique<CmdDeviceEdit>(device);
  setLibraryElementMetadata(*cmd, request);
  if (auto v = getOptionalArg<Uuid>(request, "component")) {
    if (*v != device.getComponentUuid()) {
      component = cache.get<Component>(*v, true);  // can throw
      cmd->setComponentUuid(*v);
    }
  }
  if (auto v = getOptionalArg<Uuid>(request, "package")) {
    if (*v != device.getPackageUuid()) {
      package = cache.get<Package>(*v, true);  // can throw
      cmd->setPackageUuid(*v);
    }
  }
  transaction.append(cmd.release());  // can throw

  // Same as DeviceTab::selectComponent(): Unassign removed signals.
  if (component) {
    for (const auto& item : device.getPadSignalMap().values()) {
      const std::optional<Uuid> signalUuid = item->getSignalUuid();
      if (signalUuid && (!component->getSignals().contains(*signalUuid))) {
        auto cmdItem = std::make_unique<CmdDevicePadSignalMapItemEdit>(item);
        cmdItem->setSignalUuid(std::nullopt);
        transaction.append(cmdItem.release());  // can throw
      }
    }
  }

  // Same as DeviceTab::selectPackage(): Re-create the pinout.
  if (package) {
    const QSet<Uuid> pads = package->getPads().getUuidSet();
    // Note: Iterate over a copy since items are removed immediately.
    const auto items = device.getPadSignalMap().values();
    for (const auto& item : items) {
      if (!pads.contains(item->getPadUuid())) {
        transaction.append(new CmdDevicePadSignalMapItemRemove(
            device.getPadSignalMap(), item.get()));  // can throw
      }
    }
    foreach (const Uuid& pad, pads - device.getPadSignalMap().getUuidSet()) {
      transaction.append(new CmdDevicePadSignalMapItemInsert(
          device.getPadSignalMap(),
          std::make_shared<DevicePadSignalMapItem>(pad, std::nullopt)));
    }
  }

  // Pinout.
  if (const auto pinout = getOptionalArg<QVariantList>(request, "pinout")) {
    if (!component) {
      component =
          cache.get<Component>(device.getComponentUuid(), true);  // can throw
    }
    for (const QVariant& entry : *pinout) {
      const QVariantMap map = entry.toMap();
      const auto pad = RpcArgTraits<Uuid>::parse(map.value("pad"));
      const QVariant signal = map.value("signal");
      std::optional<Uuid> signalUuid = Uuid::tryFromString(signal.toString());
      if ((!pad) || (signal.isValid() && (!signalUuid))) {
        throw RpcInvalidArgs("Invalid pad and/or signal UUID in pinout.");
      }
      if (signalUuid && (!component->getSignals().contains(*signalUuid))) {
        throw RpcInvalidArgs(
            QString("The signal '%1' does not exist in the component.")
                .arg(signalUuid->toStr()));
      }
      std::shared_ptr<DevicePadSignalMapItem> item =
          device.getPadSignalMap().find(*pad);
      if (!item) {
        throw RpcInvalidArgs(
            QString("The pad '%1' does not exist in the pinout of the device.")
                .arg(pad->toStr()));
      }
      auto cmdItem = std::make_unique<CmdDevicePadSignalMapItemEdit>(item);
      cmdItem->setSignalUuid(signalUuid);
      transaction.append(cmdItem.release());  // can throw
    }
  }

  // Attributes and parts.
  if (auto v = getOptionalArg<AttributeList>(request, "attributes")) {
    replaceListItems(transaction, device.getAttributes(), v->values());
  }
  if (auto v = getOptionalArg<PartList>(request, "parts")) {
    replaceListItems(transaction, device.getParts(), v->values());
  }

  transaction.commit();  // can throw
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
