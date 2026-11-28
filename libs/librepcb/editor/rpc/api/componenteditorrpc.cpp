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
#include "componenteditorrpc.h"

#include "../../cmd/cmdattributeedit.h"
#include "../../guiapplication.h"
#include "../../library/cmd/cmdcomponentedit.h"
#include "../../library/cmd/cmdcomponentsignaledit.h"
#include "../../library/cmd/cmdcomponentsymbolvariantedit.h"
#include "../../library/cmd/cmdcomponentsymbolvariantitemedit.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcedithelpers.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpclibraryhelpers.h"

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
 *  Command Handlers
 ******************************************************************************/

void ComponentEditorRpc::create(GuiApplication& app,
                                RpcObjectRegistry& registry,
                                RpcRequest& request) {
  LibraryEditor& editor = getTargetLibraryEditor(app, request);
  // Same as MainWindow::openNewComponentTab().
  auto element = std::make_unique<Component>(
      Uuid::createRandom(), Version::fromString("0.1"),
      app.getWorkspace().getSettings().userName.get(),
      QDateTime::currentDateTime(), getArg<ElementName>(request, "name"),
      QString(), QString());  // can throw
  element->getSymbolVariants().append(std::make_shared<ComponentSymbolVariant>(
      Uuid::createRandom(), "", ElementName("default"), ""));
  ComponentTab& tab = addLibraryElementTab<Component, ComponentTab>(
      app, editor, std::move(element));
  request.send(libraryElementEditorSummary(app, registry, tab));
}

void ComponentEditorRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  ComponentTab& tab = registry.getAs<ComponentTab>(request.getArg("obj"));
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
    const auto prefix = parseComponentPrefix(v->trimmed());
    if (!prefix) {
      throw RpcInvalidArgs(QString("Invalid component prefix: '%1'").arg(*v));
    }
    cmd->setPrefix(QString(), *prefix);
  }
  transaction.append(cmd.release());  // can throw
  if (auto v = getOptionalArg<AttributeList>(request, "attributes")) {
    replaceListItems(transaction, component.getAttributes(), v->values());
  }
  transaction.commit();  // can throw
  request.send(libraryElementEditorSummary(app, registry, tab));
}

void ComponentEditorRpc::edit(GuiApplication& app, RpcObjectRegistry& registry,
                              RpcRequest& request) {
  Q_UNUSED(app);
  ComponentTab& tab = registry.getAs<ComponentTab>(request.getArg("obj"));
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
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          if (node.getName() == "gate") {
            addListItem(transaction, variant->getSymbolItems(), node);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const SExpression& node) {
          if (node.getName() == "gate") {
            return updateListItem(transaction, variant->getSymbolItems(), node);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const Uuid& uuid) {
          return removeListItem(transaction, variant->getSymbolItems(), uuid);
        });
  } else {
    // Component-level items.
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "signal") {
            addListItem(transaction, component.getSignals(), node);
          } else if (type == "variant") {
            addListItem(transaction, component.getSymbolVariants(), node);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const SExpression& node) {
          const QString& type = node.getName();
          if (type == "signal") {
            return updateListItem(transaction, component.getSignals(), node);
          } else if (type == "variant") {
            return updateListItem(transaction, component.getSymbolVariants(),
                                  node);
          } else {
            throwUnsupportedItem(node);
          }
        },
        [&](const Uuid& uuid) {
          return removeListItem(transaction, component.getSignals(), uuid) ||
              removeListItem(transaction, component.getSymbolVariants(), uuid);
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
