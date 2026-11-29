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
#include "symbolinstancerpc.h"

#include "../../guiapplication.h"
#include "../../project/cmd/cmdaddcomponenttocircuit.h"
#include "../../project/cmd/cmdaddsymboltoschematic.h"
#include "../../project/cmd/cmdcomponentinstanceedit.h"
#include "../../project/cmd/cmdsymbolinstanceeditall.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpcprojecthelpers.h"

#include <librepcb/core/attribute/attributesubstitutor.h>
#include <librepcb/core/library/cmp/componentsignal.h>
#include <librepcb/core/library/cmp/componentsymbolvariantitem.h>
#include <librepcb/core/project/board/items/bi_device.h>
#include <librepcb/core/project/circuit/componentinstance.h>
#include <librepcb/core/project/circuit/componentsignalinstance.h>
#include <librepcb/core/project/circuit/netsignal.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/projectattributelookup.h>
#include <librepcb/core/project/schematic/items/si_symbol.h>
#include <librepcb/core/project/schematic/items/si_symbolpin.h>
#include <librepcb/core/project/schematic/schematic.h>
#include <librepcb/core/workspace/workspace.h>

#include <QtCore>

#include <memory>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

static QVariantMap details(SI_SymbolPin& obj) {
  const NetSignal* ns = obj.getCompSigInstNetSignal();
  const ComponentSignal& signal =
      obj.getComponentSignalInstance().getCompSignal();
  return {
      {"uuid", toVariant(obj.getLibPin().getUuid())},
      {"name", *obj.getLibPin().getName()},
      {"signal", toVariant(signal.getUuid())},
      {"signal_name", *signal.getName()},
      {"net", ns ? toVariant(ns->getUuid()) : QVariant()},
      {"wired", obj.isUsed()},
      {"position", toVariant(obj.getPosition())},
      {"rotation", toVariant(obj.getRotation())},
  };
}

static QVariantMap details(SI_Symbol& obj) {
  ComponentInstance& cmp = obj.getComponentInstance();
  QPointer<const BI_Device> device = cmp.getPrimaryDevice();
  std::shared_ptr<const Part> part = device
      ? device->getParts(std::nullopt).value(0)
      : cmp.getParts(std::nullopt).value(0);
  const QString valueDisplay = AttributeSubstitutor::substitute(
      cmp.getValue(), ProjectAttributeLookup(cmp, device, part));
  QVariantList pins;
  for (SI_SymbolPin* pin : obj.getPins()) {
    pins.append(details(*pin));
  }
  return {
      {"uuid", toVariant(obj.getUuid())},
      {"component", toVariant(cmp.getUuid())},
      {"gate", toVariant(obj.getCompSymbVarItem().getUuid())},
      {"name", obj.getName()},
      {"value", valueDisplay},
      {"position", toVariant(obj.getPosition())},
      {"rotation", toVariant(obj.getRotation())},
      {"mirror", obj.getMirrored()},
      {"pins", pins},
  };
}

static SI_Symbol& getSymbol(Schematic& schematic, const RpcRequest& request) {
  const Uuid uuid = getArg<Uuid>(request, "uuid");
  if (SI_Symbol* symbol = schematic.getSymbols().value(uuid)) {
    return *symbol;
  }
  throw RpcInvalidArgs(QString("Symbol '%1' does not exist in the schematic.")
                           .arg(uuid.toStr()));
}

/// Add the placement commands (rotation & mirror) of a new symbol.
static void placeSymbol(UndoStackTransaction& transaction, SI_Symbol& symbol,
                        const RpcRequest& request) {
  const Angle rotation =
      getOptionalArg<Angle>(request, "rotation").value_or(Angle(0));
  const bool mirror = getOptionalArg<bool>(request, "mirror").value_or(false);
  auto cmd = std::make_unique<CmdSymbolInstanceEditAll>(symbol);
  cmd->setRotation(rotation, true);
  cmd->setMirrored(mirror, true);
  transaction.append(cmd.release());  // can throw
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void SymbolInstanceRpc::list(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  QVariantList symbols;
  for (SI_Symbol* symbol : editor.getSchematic().getSymbols()) {
    symbols.append(details(*symbol));
  }
  request.send({{"symbols", symbols}});
}

void SymbolInstanceRpc::get(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  request.send(details(getSymbol(editor.getSchematic(), request)));
}

void SymbolInstanceRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  SI_Symbol& symbol = getSymbol(editor.getSchematic(), request);
  auto cmd = std::make_unique<CmdSymbolInstanceEditAll>(symbol);
  if (auto v = getOptionalArg<Point>(request, "position")) {
    cmd->setPosition(*v, false);
  }
  if (auto v = getOptionalArg<Angle>(request, "rotation")) {
    cmd->setRotation(*v, false);
  }
  if (auto v = getOptionalArg<bool>(request, "mirror")) {
    cmd->setMirrored(*v, false);
  }
  editor.getProjectEditor().getUndoStack().execCmd(cmd.release());  // can throw
  request.send(details(symbol));
}

void SymbolInstanceRpc::add(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  Schematic& schematic = editor.getSchematic();
  Project& project = schematic.getProject();
  Workspace& workspace = editor.getProjectEditor().getWorkspace();

  const Uuid componentUuid = getArg<Uuid>(request, "component");
  const Uuid symbVarUuid = getArg<Uuid>(request, "representation");
  const Uuid gateUuid = getArg<Uuid>(request, "gate");
  const auto deviceUuid = getOptionalArg<Uuid>(request, "device");
  const auto part = getOptionalArg<QVariantMap>(request, "part");
  const auto name = getOptionalArg<QString>(request, "name");
  const auto value = getOptionalArg<QString>(request, "value");
  const AttributeList attributes =
      getOptionalArg<AttributeList>(request, "attributes")
          .value_or(AttributeList());
  const Point position = getArg<Point>(request, "position");

  // Build the assembly options from the device (if a device was provided,
  // otherwise no device is chosen yet).
  std::optional<ComponentAssemblyOptionList> assemblyOptions;
  if (deviceUuid) {
    assemblyOptions =
        buildAssemblyOptions(app, project, *deviceUuid, part);  // can throw
  }

  // Add the component to the circuit and the symbol to the schematic.
  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Add symbol to schematic"));
  auto cmdAddCmp = new CmdAddComponentToCircuit(
      workspace, project, componentUuid, symbVarUuid, assemblyOptions);
  transaction.append(cmdAddCmp);  // can throw
  ComponentInstance* cmp = cmdAddCmp->getComponentInstance();
  if (!cmp) throw RpcInternalError();
  auto cmdAddSym = new CmdAddSymbolToSchematic(workspace, schematic, *cmp,
                                               gateUuid, position);
  transaction.append(cmdAddSym);  // can throw
  SI_Symbol* symbol = cmdAddSym->getSymbolInstance();
  if (!symbol) throw RpcInternalError();
  placeSymbol(transaction, *symbol, request);  // can throw

  auto cmdEditCmp =
      std::make_unique<CmdComponentInstanceEdit>(project.getCircuit(), *cmp);
  if (name) {
    const auto identifier = parseCircuitIdentifier(*name);
    if (!identifier) {
      throw RpcInvalidArgs(QString("Invalid designator: '%1'").arg(*name));
    }
    cmdEditCmp->setName(*identifier);
  }
  if (value) {
    cmdEditCmp->setValue(*value);
  }
  cmdEditCmp->setAttributes(attributes);
  transaction.append(cmdEditCmp.release());  // can throw
  transaction.commit();  // can throw

  request.send(details(*symbol));
}

void SymbolInstanceRpc::add_gate(GuiApplication& app,
                                 RpcObjectRegistry& registry,
                                 RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  Schematic& schematic = editor.getSchematic();
  ComponentInstance& cmp =
      getComponentInstanceArg(schematic.getProject(), request, "component");
  const Uuid gateUuid = getArg<Uuid>(request, "gate");
  const Point position = getArg<Point>(request, "position");

  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Add symbol to schematic"));
  auto cmdAddSym =
      new CmdAddSymbolToSchematic(editor.getProjectEditor().getWorkspace(),
                                  schematic, cmp, gateUuid, position);
  transaction.append(cmdAddSym);  // can throw
  SI_Symbol* symbol = cmdAddSym->getSymbolInstance();
  if (!symbol) throw RpcInternalError();
  placeSymbol(transaction, *symbol, request);  // can throw
  transaction.commit();  // can throw

  request.send(details(*symbol));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
