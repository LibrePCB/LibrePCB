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
#include "packageeditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../library/cmd/cmdpackageedit.h"
#include "../../library/libraryeditor.h"
#include "../../library/pkg/packagetab.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/geometry/circle.h>
#include <librepcb/core/geometry/hole.h>
#include <librepcb/core/geometry/polygon.h>
#include <librepcb/core/geometry/stroketext.h>
#include <librepcb/core/geometry/zone.h>
#include <librepcb/core/library/pkg/footprint.h>
#include <librepcb/core/library/pkg/footprintpad.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/pkg/packagepad.h>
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

void PackageEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  LibraryEditor& editor = getTargetLibraryEditor(ctx, request);
  auto element = std::make_unique<Package>(
      Uuid::createRandom(), Version::fromString("0.1"),
      ctx.app.getWorkspace().getSettings().userName.get(),
      QDateTime::currentDateTime(), getArg<ElementName>(request, "name"),
      QString(), QString(), Package::AssemblyType::Auto);  // can throw
  element->getFootprints().append(std::make_shared<Footprint>(
      Uuid::createRandom(), ElementName("default"), ""));
  PackageTab& tab =
      addLibraryElementTab<PackageTab>(ctx.app, editor, std::move(element));
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void PackageEditorUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  PackageTab& tab = getObject<PackageTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  auto cmd = std::make_unique<CmdPackageEdit>(tab.getPackage());
  setLibraryElementMetadata(*cmd, request);
  if (auto v = getOptionalArg<PackageAssemblyType>(request, "assembly_type")) {
    switch (*v) {
      case PackageAssemblyType::None:
        cmd->setAssemblyType(Package::AssemblyType::None);
        break;
      case PackageAssemblyType::Tht:
        cmd->setAssemblyType(Package::AssemblyType::Tht);
        break;
      case PackageAssemblyType::Smt:
        cmd->setAssemblyType(Package::AssemblyType::Smt);
        break;
      case PackageAssemblyType::Mixed:
        cmd->setAssemblyType(Package::AssemblyType::Mixed);
        break;
      case PackageAssemblyType::Other:
        cmd->setAssemblyType(Package::AssemblyType::Other);
        break;
    }
  }
  if (auto v = getOptionalArg<Length>(request, "min_copper_clearance")) {
    cmd->setMinCopperClearance(UnsignedLength(*v));  // can throw
  }
  tab.getUndoStack().execCmd(cmd.release());  // can throw
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void PackageEditorUnstableRpc::edit(RpcContext& ctx, RpcRequest& request) {
  PackageTab& tab = getObject<PackageTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  Package& package = tab.getPackage();
  const auto footprintUuid = getOptionalArg<Uuid>(request, "footprint");
  const EditArgs args = getEditArgs(request);
  if (args.isEmpty()) {
    request.send();
    return;
  }

  UndoStackTransaction transaction(tab.getUndoStack(), tr("Edit Package"));
  if (footprintUuid) {
    // Footprint-level items.
    std::shared_ptr<Footprint> fpt =
        package.getFootprints().find(*footprintUuid);
    if (!fpt) {
      throw RpcInvalidArgs(QString("Footprint '%1' does not exist.")
                               .arg(footprintUuid->toStr()));
    }
    QHash<Uuid, Uuid> uuids;
    addUuids(uuids, fpt->getPads());
    addUuids(uuids, fpt->getPolygons());
    addUuids(uuids, fpt->getCircles());
    addUuids(uuids, fpt->getStrokeTexts());
    addUuids(uuids, fpt->getZones());
    addUuids(uuids, fpt->getHoles());
    checkUuidsUnique(args, uuids);  // can throw
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "pad") {
            addListItem(transaction, fpt->getPads(), node, LayerScope::Board);
          } else if (type == "polygon") {
            addListItem(transaction, fpt->getPolygons(), node,
                        LayerScope::Board);
          } else if (type == "circle") {
            addListItem(transaction, fpt->getCircles(), node,
                        LayerScope::Board);
          } else if (type == "stroke_text") {
            addListItem(transaction, fpt->getStrokeTexts(), node,
                        LayerScope::Board);
          } else if (type == "zone") {
            addListItem(transaction, fpt->getZones(), node, LayerScope::Board);
          } else if (type == "hole") {
            addListItem(transaction, fpt->getHoles(), node, LayerScope::Board);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "pad") {
            return updateListItem(transaction, fpt->getPads(), node,
                                  LayerScope::Board);
          } else if (type == "polygon") {
            return updateListItem(transaction, fpt->getPolygons(), node,
                                  LayerScope::Board);
          } else if (type == "circle") {
            return updateListItem(transaction, fpt->getCircles(), node,
                                  LayerScope::Board);
          } else if (type == "stroke_text") {
            return updateListItem(transaction, fpt->getStrokeTexts(), node,
                                  LayerScope::Board);
          } else if (type == "zone") {
            return updateListItem(transaction, fpt->getZones(), node,
                                  LayerScope::Board);
          } else if (type == "hole") {
            return updateListItem(transaction, fpt->getHoles(), node,
                                  LayerScope::Board);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const Uuid& uuid) {
          return removeListItem(transaction, fpt->getPads(), uuid) ||
              removeListItem(transaction, fpt->getPolygons(), uuid) ||
              removeListItem(transaction, fpt->getCircles(), uuid) ||
              removeListItem(transaction, fpt->getStrokeTexts(), uuid) ||
              removeListItem(transaction, fpt->getZones(), uuid) ||
              removeListItem(transaction, fpt->getHoles(), uuid);
        });
  } else {
    // Package-level items.
    QHash<Uuid, Uuid> uuids;
    addUuids(uuids, package.getPads());
    addUuids(uuids, package.getFootprints());
    checkUuidsUnique(args, uuids);  // can throw
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "pad") {
            addListItem(transaction, package.getPads(), node,
                        LayerScope::Board);
          } else if (type == "footprint") {
            addListItem(transaction, package.getFootprints(), node,
                        LayerScope::Board);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "pad") {
            return updateListItem(transaction, package.getPads(), node,
                                  LayerScope::Board);
          } else if (type == "footprint") {
            return updateListItem(transaction, package.getFootprints(), node,
                                  LayerScope::Board);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const Uuid& uuid) {
          return removeListItem(transaction, package.getPads(), uuid) ||
              removeListItem(transaction, package.getFootprints(), uuid);
        });
  }
  transaction.commit();  // can throw
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
