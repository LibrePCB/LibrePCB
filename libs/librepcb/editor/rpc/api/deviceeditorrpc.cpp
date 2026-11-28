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
#include "deviceeditorrpc.h"

#include "../../cmd/cmdattributeedit.h"
#include "../../guiapplication.h"
#include "../../library/cmd/cmddeviceedit.h"
#include "../../library/cmd/cmddevicepadsignalmapitemedit.h"
#include "../../library/cmd/cmdpartedit.h"
#include "../../library/libraryelementcache.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcedithelpers.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpclibraryhelpers.h"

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

void DeviceEditorRpc::create(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  LibraryEditor& editor = getTargetLibraryEditor(app, request);
  // Same as MainWindow::openNewDeviceTab().
  auto element = std::make_unique<Device>(
      Uuid::createRandom(), Version::fromString("0.1"),
      app.getWorkspace().getSettings().userName.get(),
      QDateTime::currentDateTime(), getArg<ElementName>(request, "name"),
      QString(), QString(), Uuid::createRandom(),
      Uuid::createRandom());  // can throw
  DeviceTab& tab =
      addLibraryElementTab<Device, DeviceTab>(app, editor, std::move(element));
  request.send(libraryElementEditorSummary(app, registry, tab));
}

void DeviceEditorRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                          RpcRequest& request) {
  DeviceTab& tab = registry.getAs<DeviceTab>(request.getArg("obj"));
  checkWritable(tab);
  Device& device = tab.getDevice();
  const LibraryElementCache& cache = app.getLibraryElementCache();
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
    for (const auto& item : device.getPadSignalMap().values()) {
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
  if (request.getArgs().contains("pinout")) {
    const QVariant pinout = request.getArg("pinout");
    if (pinout.userType() != QMetaType::QVariantList) {
      throw RpcInvalidArgs("Invalid value for argument 'pinout'.");
    }
    for (const QVariant& entry : pinout.toList()) {
      const QVariantMap map = entry.toMap();
      const auto pad = Uuid::tryFromString(map.value("pad").toString());
      const QVariant signal = map.value("signal");
      std::optional<Uuid> signalUuid;
      if (signal.isValid()) {
        signalUuid = Uuid::tryFromString(signal.toString());
        if (!signalUuid) {
          throw RpcInvalidArgs("Invalid signal UUID in argument 'pinout'.");
        }
      }
      if ((entry.userType() != QMetaType::QVariantMap) || (!pad)) {
        throw RpcInvalidArgs("Invalid entry in argument 'pinout'.");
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
  if (request.getArgs().contains("parts")) {
    QVector<std::shared_ptr<Part>> parts;
    for (const auto& node : getSExprListArg(request, "parts")) {
      if (node->getName() != "part") {
        throwUnsupportedItem(*node);
      }
      parts.append(std::make_shared<Part>(*node));  // can throw
    }
    replaceListItems(transaction, device.getParts(), parts);
  }

  transaction.commit();  // can throw
  request.send(libraryElementEditorSummary(app, registry, tab));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
