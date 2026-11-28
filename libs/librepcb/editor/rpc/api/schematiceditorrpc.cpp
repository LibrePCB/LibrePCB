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
#include "schematiceditorrpc.h"

#include "../../guiapplication.h"
#include "../../project/board/boardeditor.h"
#include "../../project/cmd/cmdprojectedit.h"
#include "../../project/newprojectwizard/newprojectwizard.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpctypes.h"

#include <librepcb/core/attribute/attribute.h>
#include <librepcb/core/attribute/attributetype.h>
#include <librepcb/core/attribute/attributeunit.h>
#include <librepcb/core/fileio/filepath.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/schematic/schematic.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacesettings.h>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

// TODO

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void SchematicEditorRpc::create(GuiApplication& app,
                                RpcObjectRegistry& registry,
                                RpcRequest& request) {
  auto& obj = registry.getAs<ProjectEditor>(request.getArg("obj"));
  // TODO: Add new schematic to project. If called without args, use default
  // dirname and name.
}

void SchematicEditorRpc::get(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  Q_UNUSED(app);
  auto& obj = registry.getAs<SchematicEditor>(request.getArg("obj"));
  // TODO
}

/*void SchematicEditorRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                           RpcRequest& request) {
  Q_UNUSED(app);
  auto& obj = registry.getAs<SchematicEditor>(request.getArg("obj"));
  // TODO: Apply properties using the scheme below.
  auto cmd = std::make_unique<CmdProjectEdit>(editor.getProject());
  if (auto v = getOptionalArg<ElementName>(request, "name")) {
    cmd->setName(*v);
  }
  if (auto v = getOptionalArg<QString>(request, "author")) {
    cmd->setAuthor(*v);
  }
  if (auto v = getOptionalArg<FileProofName>(request, "version")) {
    cmd->setVersion(*v);
  }
  if (auto v = getOptionalArg<AttributeList>(request, "attributes")) {
    cmd->setAttributes(*v);
  }
  if (auto v = getOptionalArg<QStringList>(request, "locale_order")) {
    cmd->setLocaleOrder(*v);  // TODO: Some more validation?
  }
  if (auto v = getOptionalArg<QStringList>(request, "norm_order")) {
    cmd->setNormOrder(*v);  // TODO: Some more validation?
  }
  editor.getUndoStack().execCmd(cmd.release());
  request.send(details(editor, registry));
}*/

void SchematicEditorRpc::remove(GuiApplication& app,
                                RpcObjectRegistry& registry,
                                RpcRequest& request) {
  auto& obj = registry.getAs<SchematicEditor>(request.getArg("obj"));
  // TODO: remove schematic from project.
  throw RpcInternalError();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
