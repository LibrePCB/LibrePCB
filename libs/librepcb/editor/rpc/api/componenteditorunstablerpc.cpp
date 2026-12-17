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
#include "componenteditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../library/cmd/cmdcomponentedit.h"
#include "../../library/cmd/cmdcomponentpinsignalmapitemedit.h"
#include "../../library/cmp/componenttab.h"
#include "../../library/libraryeditor.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/cmp/componentsignal.h>
#include <librepcb/core/library/cmp/componentsymbolvariant.h>
#include <librepcb/core/library/cmp/componentsymbolvariantitem.h>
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
 *  Helper Functions
 ******************************************************************************/

/// Unassign a signal from all pins (same as ComponentSignalListModel does
/// when removing a signal).
static void unassignSignal(UndoStackTransaction& transaction,
                           Component& component, const Uuid& signal) {
  for (auto& variant : component.getSymbolVariants()) {
    for (auto& gate : variant.getSymbolItems()) {
      for (auto& item : gate.getPinSignalMap().values()) {
        if (item->getSignalUuid() == signal) {
          auto cmd = std::make_unique<CmdComponentPinSignalMapItemEdit>(item);
          cmd->setSignalUuid(std::nullopt);
          transaction.append(cmd.release());  // can throw
        }
      }
    }
  }
}

/// Check that all pins are assigned to existing signals (the project editor
/// requires that).
static void checkPinSignalMaps(const Component& component) {
  for (const auto& variant : component.getSymbolVariants()) {
    for (const auto& gate : variant.getSymbolItems()) {
      for (const auto& item : gate.getPinSignalMap()) {
        const std::optional<Uuid> signal = item.getSignalUuid();
        if (signal && (!component.getSignals().contains(*signal))) {
          throw RpcInvalidArgs(
              QString("The pin '%1' of the gate '%2' is assigned to the "
                      "inexistent signal '%3'.")
                  .arg(item.getPinUuid().toStr(), gate.getUuid().toStr(),
                       signal->toStr()));
        }
      }
    }
  }
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void ComponentEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  LibraryEditor& editor = getTargetLibraryEditor(ctx, request);
  auto element = std::make_unique<Component>(
      Uuid::createRandom(), Version::fromString("0.1"),
      ctx.app.getWorkspace().getSettings().userName.get(),
      QDateTime::currentDateTime(), getArg<ElementName>(request, "name"),
      QString(), QString());  // can throw
  element->getSymbolVariants().append(std::make_shared<ComponentSymbolVariant>(
      Uuid::createRandom(), "", ElementName("default"), ""));
  ComponentTab& tab =
      addLibraryElementTab<ComponentTab>(ctx.app, editor, std::move(element));
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void ComponentEditorUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  ComponentTab& tab = getObject<ComponentTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  Component& component = tab.getComponent();
  UndoStackTransaction transaction(tab.getUndoStack(),
                                   tr("Edit Component Properties"));
  auto cmd = std::make_unique<CmdComponentEdit>(component);
  setLibraryElementMetadata(*cmd, request);
  if (auto v = getOptionalArg<bool>(request, "schematic_only")) {
    cmd->setIsSchematicOnly(*v);
  }
  if (auto v = getOptionalArg<QString>(request, "default_value")) {
    cmd->setDefaultValue(v->trimmed());
  }
  if (auto v = getOptionalArg<QString>(request, "prefix")) {
    if (const auto prefix = parseComponentPrefix(v->trimmed())) {
      cmd->setPrefix(QString(), *prefix);
    } else {
      throw RpcInvalidArgs(QString("Invalid component prefix: '%1'").arg(*v));
    }
  }
  transaction.append(cmd.release());  // can throw
  if (auto v = getOptionalArg<AttributeList>(request, "attributes")) {
    replaceListItems(transaction, component.getAttributes(), v->values());
  }
  transaction.commit();  // can throw
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void ComponentEditorUnstableRpc::edit(RpcContext& ctx, RpcRequest& request) {
  ComponentTab& tab = getObject<ComponentTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  Component& component = tab.getComponent();
  const auto variantUuid = getOptionalArg<Uuid>(request, "variant");
  const EditArgs args = getEditArgs(request);
  if (args.isEmpty()) {
    request.send();
    return;
  }

  UndoStackTransaction transaction(tab.getUndoStack(), tr("Edit Component"));
  if (variantUuid) {
    // Gates of a symbol variant.
    std::shared_ptr<ComponentSymbolVariant> variant =
        component.getSymbolVariants().find(*variantUuid);
    if (!variant) {
      throw RpcInvalidArgs(QString("Symbol variant '%1' does not exist.")
                               .arg(variantUuid->toStr()));
    }
    QHash<Uuid, Uuid> uuids;
    addUuids(uuids, variant->getSymbolItems());
    checkUuidsUnique(args, uuids);  // can throw
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          if (node.getName() == "gate") {
            addListItem(transaction, variant->getSymbolItems(), node,
                        LayerScope::Schematic);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const SExpression& node) {
          if (node.getName() == "gate") {
            return updateListItem(transaction, variant->getSymbolItems(), node,
                                  LayerScope::Schematic);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const Uuid& uuid) {
          return removeListItem(transaction, variant->getSymbolItems(), uuid);
        });
  } else {
    // Component-level items.
    QHash<Uuid, Uuid> uuids;
    addUuids(uuids, component.getSignals());
    addUuids(uuids, component.getSymbolVariants());
    checkUuidsUnique(args, uuids);  // can throw
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "signal") {
            addListItem(transaction, component.getSignals(), node,
                        LayerScope::Schematic);
          } else if (type == "variant") {
            addListItem(transaction, component.getSymbolVariants(), node,
                        LayerScope::Schematic);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "signal") {
            return updateListItem(transaction, component.getSignals(), node,
                                  LayerScope::Schematic);
          } else if (type == "variant") {
            return updateListItem(transaction, component.getSymbolVariants(),
                                  node, LayerScope::Schematic);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const Uuid& uuid) {
          if (component.getSignals().contains(uuid)) {
            unassignSignal(transaction, component, uuid);  // can throw
          }
          return removeListItem(transaction, component.getSignals(), uuid) ||
              removeListItem(transaction, component.getSymbolVariants(), uuid);
        });
  }
  checkPinSignalMaps(component);  // can throw
  transaction.commit();  // can throw
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
