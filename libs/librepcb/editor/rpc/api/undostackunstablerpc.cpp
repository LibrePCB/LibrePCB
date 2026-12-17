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
#include "undostackunstablerpc.h"

#include "../../library/libraryeditortab.h"
#include "../../project/projecteditor.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

static UndoStack& getUndoStack(RpcContext& ctx, RpcRequest& request,
                               RpcLevel level) {
  const QVariant handle = request.getArg("obj");
  if (auto editor = ctx.registry.tryGetAs<ProjectEditor>(handle)) {
    return requireObject(ctx, request, *editor, level).getUndoStack();
  } else {
    auto& tab = getLibraryElementTab(ctx.registry, handle);
    return requireObject(ctx, request, tab, level).getUndoStack();
  }
}

static QVariantMap details(UndoStack& obj) {
  return {
      {"id", obj.getUniqueStateId()},
      {"clean", obj.isClean()},
      {"prev", obj.canUndo() ? obj.getUndoCmdText() : QVariant()},
      {"next", obj.canRedo() ? obj.getRedoCmdText() : QVariant()},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void UndoStackUnstableRpc::get(RpcContext& ctx, RpcRequest& request) {
  auto& obj = getUndoStack(ctx, request, RpcLevel::Read);
  request.send(details(obj));
}

void UndoStackUnstableRpc::undo(RpcContext& ctx, RpcRequest& request) {
  auto& obj = getUndoStack(ctx, request, RpcLevel::Write);
  throwIfToolActive(obj);
  if (!obj.canUndo()) {
    throw RpcUnexpectedState(
        "There is no command on the stack which can be undone.");
  }
  obj.undo();  // Can throw.
  request.send(details(obj));
}

void UndoStackUnstableRpc::redo(RpcContext& ctx, RpcRequest& request) {
  auto& obj = getUndoStack(ctx, request, RpcLevel::Write);
  throwIfToolActive(obj);
  if (!obj.canRedo()) {
    throw RpcUnexpectedState(
        "There is no command on the stack which can be redone.");
  }
  obj.redo();  // Can throw.
  request.send(details(obj));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
