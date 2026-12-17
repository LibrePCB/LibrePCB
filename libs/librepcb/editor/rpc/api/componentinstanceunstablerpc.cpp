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
#include "componentinstanceunstablerpc.h"

#include "../../guiapplication.h"
#include "../../project/cmd/cmdcomponentinstanceedit.h"
#include "../../project/cmd/cmdcomponentinstanceremove.h"
#include "../../project/cmd/cmdremoveboarditems.h"
#include "../../project/cmd/cmdremoveschematicitems.h"
#include "../../project/projecteditor.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/items/bi_device.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/circuit/componentinstance.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/schematic/items/si_symbol.h>
#include <librepcb/core/project/schematic/schematic.h>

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

void ComponentInstanceUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Write);
  Project& project = editor.getProject();
  ComponentInstance& cmp = getComponentInstanceArg(project, request, "uuid");

  auto cmd =
      std::make_unique<CmdComponentInstanceEdit>(project.getCircuit(), cmp);
  if (auto v = getOptionalArg<QString>(request, "name")) {
    if (auto name = parseCircuitIdentifier(*v)) {
      cmd->setName(*name);
    } else {
      throw RpcInvalidArgs(QString("Invalid designator: '%1'").arg(*v));
    }
  }
  if (auto v = getOptionalArg<QString>(request, "value")) {
    cmd->setValue(*v);
  }
  if (auto v = getOptionalArg<AttributeList>(request, "attributes")) {
    cmd->setAttributes(*v);
  }
  if (request.getArgs().contains("device")) {
    if (request.getArg("device").isValid()) {
      // The device's attributes are copied from the workspace libraries.
      ctx.perms.require(request, RpcScope::Library, RpcLevel::Read);
      ComponentAssemblyOptionList options;
      options.append(buildAssemblyOption(
          ctx.app, project, cmp.getLibComponent().getUuid(),
          getArg<Uuid>(request, "device"),
          getOptionalArg<QVariantMap>(request, "part")));  // can throw
      cmd->setAssemblyOptions(options);
    } else {
      cmd->setAssemblyOptions(ComponentAssemblyOptionList());
    }
  }
  editor.getUndoStack().execCmd(cmd.release());  // can throw
  request.send();
}

void ComponentInstanceUnstableRpc::remove(RpcContext& ctx,
                                          RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Write);
  Project& project = editor.getProject();
  ComponentInstance& cmp = getComponentInstanceArg(project, request, "uuid");
  const Uuid uuid = cmp.getUuid();

  // Collect the symbols per schematic.
  QHash<Schematic*, SchematicItemsToRemove> items;
  for (SI_Symbol* symbol : cmp.getSymbols()) {
    items[&symbol->getSchematic()].symbols.insert(symbol);
  }

  // Remove the symbols (including attached wires). When removing the last
  // symbol, the component (including its devices) is removed as well.
  UndoStackTransaction transaction(editor.getUndoStack(),
                                   tr("Remove Component"));
  for (auto it = items.begin(); it != items.end(); ++it) {
    transaction.append(
        createRemoveSchematicItemsCmd(*it.key(), it.value()).release());
  }

  // If the component had no symbols, remove its devices and itself.
  if (ComponentInstance* remaining =
          project.getCircuit().getComponentInstanceByUuid(uuid)) {
    for (Board* board : project.getBoards()) {
      if (BI_Device* device = board->getDeviceInstanceByComponentUuid(uuid)) {
        auto cmd = std::make_unique<CmdRemoveBoardItems>(*board);
        cmd->removeDeviceInstances({device});
        transaction.append(cmd.release());  // can throw
      }
    }
    transaction.append(
        new CmdComponentInstanceRemove(project.getCircuit(), *remaining));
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
