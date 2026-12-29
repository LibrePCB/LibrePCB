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
#include "symboleditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../library/cmd/cmdlibraryelementedit.h"
#include "../../library/libraryeditor.h"
#include "../../library/sym/symboltab.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpchelpers.h"

#include <librepcb/core/geometry/circle.h>
#include <librepcb/core/geometry/polygon.h>
#include <librepcb/core/geometry/text.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/library/sym/symbolpin.h>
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

void SymbolEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  LibraryEditor& editor = getTargetLibraryEditor(ctx, request);
  auto element = std::make_unique<Symbol>(
      Uuid::createRandom(), Version::fromString("0.1"),
      ctx.app.getWorkspace().getSettings().userName.get(),
      QDateTime::currentDateTime(), getArg<ElementName>(request, "name"),
      QString(), QString());  // can throw
  SymbolTab& tab =
      addLibraryElementTab<SymbolTab>(ctx.app, editor, std::move(element));
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void SymbolEditorUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  SymbolTab& tab = getObject<SymbolTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  auto cmd = std::make_unique<CmdLibraryElementEdit>(
      tab.getSymbol(), tr("Edit Symbol Properties"));
  setLibraryElementMetadata(*cmd, request);
  tab.getUndoStack().execCmd(cmd.release());  // can throw
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void SymbolEditorUnstableRpc::edit(RpcContext& ctx, RpcRequest& request) {
  SymbolTab& tab = getObject<SymbolTab>(ctx, request, RpcLevel::Write);
  checkWritable(tab);
  Symbol& symbol = tab.getSymbol();
  const EditArgs args = getEditArgs(request);
  if (args.isEmpty()) {
    request.send();
    return;
  }

  QHash<Uuid, Uuid> uuids;
  addUuids(uuids, symbol.getPins());
  addUuids(uuids, symbol.getPolygons());
  addUuids(uuids, symbol.getCircles());
  addUuids(uuids, symbol.getTexts());
  checkUuidsUnique(args, uuids);  // can throw

  UndoStackTransaction transaction(tab.getUndoStack(), tr("Edit Symbol"));
  applyEditArgs(
      args,
      [&](const SExpression& node) {
        const QString& type = node.getName();
        if (type == "pin") {
          addListItem(transaction, symbol.getPins(), node,
                      LayerScope::Schematic);
        } else if (type == "polygon") {
          addListItem(transaction, symbol.getPolygons(), node,
                      LayerScope::Schematic);
        } else if (type == "circle") {
          addListItem(transaction, symbol.getCircles(), node,
                      LayerScope::Schematic);
        } else if (type == "text") {
          addListItem(transaction, symbol.getTexts(), node,
                      LayerScope::Schematic);
        } else {
          throwUnsupportedItem(node);
        }
      },
      [&](const SExpression& node) {
        const QString& type = node.getName();
        if (type == "pin") {
          return updateListItem(transaction, symbol.getPins(), node,
                                LayerScope::Schematic);
        } else if (type == "polygon") {
          return updateListItem(transaction, symbol.getPolygons(), node,
                                LayerScope::Schematic);
        } else if (type == "circle") {
          return updateListItem(transaction, symbol.getCircles(), node,
                                LayerScope::Schematic);
        } else if (type == "text") {
          return updateListItem(transaction, symbol.getTexts(), node,
                                LayerScope::Schematic);
        } else {
          throwUnsupportedItem(node);
        }
      },
      [&](const Uuid& uuid) {
        return removeListItem(transaction, symbol.getPins(), uuid) ||
            removeListItem(transaction, symbol.getPolygons(), uuid) ||
            removeListItem(transaction, symbol.getCircles(), uuid) ||
            removeListItem(transaction, symbol.getTexts(), uuid);
      });
  transaction.commit();  // can throw
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
