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
#include "netrpc.h"

#include "../../project/cmd/cmdcombinenetsignals.h"
#include "../../project/cmd/cmdnetclassadd.h"
#include "../../project/cmd/cmdnetsignaladd.h"
#include "../../project/cmd/cmdnetsignaledit.h"
#include "../../project/cmd/cmdnetsignalremove.h"
#include "../../project/projecteditor.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/circuit/netclass.h>
#include <librepcb/core/project/circuit/netsignal.h>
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

static QVariantMap summary(const NetSignal& obj) {
  return {
      {"uuid", toVariant(obj.getUuid())},
      {"name", *obj.getName()},
      {"auto_name", obj.hasAutoName()},
  };
}

static NetSignal& getNet(Circuit& circuit, const RpcRequest& request,
                         const QString& argName) {
  const Uuid uuid = getArg<Uuid>(request, argName);
  if (NetSignal* net = circuit.getNetSignals().value(uuid)) {
    return *net;
  }
  throw RpcInvalidArgs(QString("Net '%1' does not exist.").arg(uuid.toStr()));
}

/// Parse the net name of a request, returning std::nullopt for an automatic
/// name (nil).
static std::optional<CircuitIdentifier> getNetName(const Circuit& circuit,
                                                   const RpcRequest& request) {
  const QVariant value = request.getArg("name");
  if (!value.isValid()) {
    return std::nullopt;
  }
  const auto name = parseCircuitIdentifier(
      cleanCircuitIdentifier(getArg<QString>(request, "name")));
  if (!name) {
    throw RpcInvalidArgs(
        QString("Invalid net name: '%1'").arg(value.toString()));
  }
  if (circuit.getNetSignalByName(**name)) {
    throw RpcInvalidArgs(
        QString("A net with the name '%1' exists already.").arg(**name));
  }
  return name;
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void NetRpc::add(GuiApplication& app, RpcObjectRegistry& registry,
                 RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Circuit& circuit = editor.getProject().getCircuit();
  const std::optional<CircuitIdentifier> name = getNetName(circuit, request);

  // Same as the schematic editor does: Use the net class "default".
  UndoStackTransaction transaction(editor.getUndoStack(), tr("Add Net"));
  NetClass* netclass = circuit.getNetClassByName(ElementName("default"));
  if (!netclass) {
    auto cmd = new CmdNetClassAdd(circuit, ElementName("default"));
    transaction.append(cmd);  // can throw
    netclass = cmd->getNetClass();
  }
  if (!netclass) throw RpcInternalError();
  auto cmd = new CmdNetSignalAdd(circuit, *netclass, name);
  transaction.append(cmd);  // can throw
  NetSignal* net = cmd->getNetSignal();
  if (!net) throw RpcInternalError();
  transaction.commit();  // can throw
  request.send(summary(*net));
}

void NetRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                 RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Circuit& circuit = editor.getProject().getCircuit();
  NetSignal& net = getNet(circuit, request, "uuid");
  if (!request.getArgs().contains("name")) {
    throw RpcInvalidArgs("Missing value for argument 'name'.");
  }
  const std::optional<CircuitIdentifier> name = getNetName(circuit, request);
  auto cmd = std::make_unique<CmdNetSignalEdit>(circuit, net);
  if (name) {
    cmd->setName(*name, false);
  } else {
    cmd->setName(CircuitIdentifier(circuit.generateAutoNetSignalName()), true);
  }
  editor.getUndoStack().execCmd(cmd.release());  // can throw
  request.send(summary(net));
}

void NetRpc::merge(GuiApplication& app, RpcObjectRegistry& registry,
                   RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Circuit& circuit = editor.getProject().getCircuit();
  NetSignal& net = getNet(circuit, request, "uuid");
  NetSignal& into = getNet(circuit, request, "into");
  if (&net == &into) {
    throw RpcInvalidArgs("A net cannot be merged into itself.");
  }
  editor.getUndoStack().execCmd(
      new CmdCombineNetSignals(circuit, net, into));  // can throw
  request.send(summary(into));
}

void NetRpc::remove(GuiApplication& app, RpcObjectRegistry& registry,
                    RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Circuit& circuit = editor.getProject().getCircuit();
  NetSignal& net = getNet(circuit, request, "uuid");
  if (net.isUsed()) {
    throw RpcUnexpectedState("The net is still in use.");
  }
  editor.getUndoStack().execCmd(
      new CmdNetSignalRemove(circuit, net));  // can throw
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
