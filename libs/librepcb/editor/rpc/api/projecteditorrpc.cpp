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
#include "projecteditorrpc.h"

#include "../../guiapplication.h"
#include "../../mainwindow.h"
#include "../../project/board/board2dtab.h"
#include "../../project/board/board3dtab.h"
#include "../../project/board/boardeditor.h"
#include "../../project/cmd/cmdprojectedit.h"
#include "../../project/newprojectwizard/newprojectwizard.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../../project/schematic/schematictab.h"
#include "../../undostack.h"
#include "../rpcclients.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpctypes.h"

#include <librepcb/core/attribute/attribute.h>
#include <librepcb/core/attribute/attributetype.h>
#include <librepcb/core/attribute/attributeunit.h>
#include <librepcb/core/fileio/filepath.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/projectlibrary.h>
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

template <typename T, typename U>
static bool isCurrentTab(T& obj) {
  if (auto window = obj.getProjectEditor().getApp().getCurrentWindow()) {
    if (auto t = dynamic_cast<U*>(window->getCurrentTab().get())) {
      return (t->getProjectIndex() == obj.getProjectEditor().getUiIndex()) &&
          (t->getProjectObjectIndex() == obj.getUiIndex());
    }
  }
  return false;
}

template <typename T>
static QVariantMap libraryElementDetails(const T* element) {
  if (!element) {
    throw RpcInvalidArgs(
        "The library element does not exist in the project library.");
  }
  return {
      {"uuid", toVariant(element->getUuid())},
      {"version", element->getVersion().toStr()},
      {"name", *element->getNames().getDefaultValue()},
      {"content",
       toVariant(static_cast<const LibraryBaseElement&>(*element).serialize())},
  };
}

static QVariantMap summary(SchematicEditor& obj, RpcObjectRegistry& registry) {
  Schematic& schematic = obj.getSchematic();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(schematic.getUuid())},
      {"name", *schematic.getName()},
      {"current", isCurrentTab<SchematicEditor, SchematicTab>(obj)},
  };
}

static QVariantMap summary(BoardEditor& obj, RpcObjectRegistry& registry) {
  Board& board = obj.getBoard();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(board.getUuid())},
      {"name", *board.getName()},
      {"current", isCurrentTab<BoardEditor, Board2dTab>(obj)},
  };
}

static QVariantMap summary(ProjectEditor& obj, RpcObjectRegistry& registry) {
  const Project& project = obj.getProject();
  bool current = false;
  if (auto window = obj.getApp().getCurrentWindow()) {
    current = window->getCurrentProjectIndex() == obj.getUiIndex();
  }
  return {
      {"obj", registry.getHandle(obj)},
      {"name", *project.getName()},
      {"path", toVariant(project.getFilepath())},
      {"dirty", obj.hasUnsavedChanges()},
      {"current", current},
  };
}

static QVariantMap details(ProjectEditor& obj, RpcObjectRegistry& registry) {
  const Project& project = obj.getProject();
  const auto attributes =
      toVariant(project.getAttributes(),
                [&](const Attribute& obj) { return toVariant(obj); });
  const auto sheets = toVariant(
      obj.getSchematics(), [&](const std::shared_ptr<SchematicEditor>& obj) {
        return summary(*obj, registry);
      });
  const auto boards =
      toVariant(obj.getBoards(), [&](const std::shared_ptr<BoardEditor>& obj) {
        return summary(*obj, registry);
      });
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(project.getUuid())},
      {"name", *project.getName()},
      {"path", toVariant(project.getFilepath())},
      {"dirty", obj.hasUnsavedChanges()},
      {"author", project.getAuthor()},
      {"version", *project.getVersion()},
      {"attributes", attributes},
      {"locale_order", toVariant(project.getLocaleOrder())},
      {"norm_order", toVariant(project.getNormOrder())},
      {"sheets", sheets},
      {"boards", boards},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void ProjectEditorRpc::list(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  QVariantList projects;
  for (const auto& editor : app.getProjects()) {
    projects.append(summary(*editor, registry));
  }
  request.send({{"projects", projects}});
}

void ProjectEditorRpc::create(GuiApplication& app, RpcObjectRegistry& registry,
                              RpcRequest& request) {
  Q_UNUSED(registry);
  const auto& ws = app.getWorkspace();
  const FilePath fp = parseFilePath(getArg<QString>(request, "path"),
                                    app.getWorkspace().getProjectsPath());
  if (fp.isLocatedInDir(ws.getPath()) &&
      (!fp.isLocatedInDir(ws.getProjectsPath()))) {
    throw RpcInvalidArgs(
        "File path needs to be either inside the workspace's projects folder, "
        "or outside of the workspace's root folder.");
  }
  app.getRpcClients().check(request, "project:create",
                            fp.getParentDir());  // can throw
  const auto name = getOptionalArg<ElementName>(request, "name")
                        .value_or(ElementName(fp.getCompleteBasename()));
  const auto license =
      getOptionalArg<QString>(request, "license").value_or(QString());
  const auto& wsSettings = ws.getSettings();
  auto project = NewProjectWizard::createProject(wsSettings, fp, name,
                                                 wsSettings.userName.get(),
                                                 license, nullptr, nullptr);
  project.reset();  // Release lock.
  app.getRpcClients().grant(request, "project:write", fp.getParentDir());
  auto editor = app.openProjectNonInteractive(
      fp, &TransactionalFileSystem::RestoreMode::abort);
  if (!editor) throw RpcInternalError();
  request.send(details(*editor, registry));
}

void ProjectEditorRpc::open(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  const FilePath fp = parseFilePath(getArg<QString>(request, "path"),
                                    app.getWorkspace().getProjectsPath());
  const auto backupRestoreMode =
      getOptionalArg<BackupRestoreMode>(request, "backup")
          .value_or(BackupRestoreMode::Abort);
  app.getRpcClients().check(
      request,
      (backupRestoreMode == BackupRestoreMode::Discard) ? "project:write"
                                                        : "project:read",
      (fp.getSuffix() == "lppz") ? fp : fp.getParentDir());  // can throw
  auto askForRestoringBackup = [backupRestoreMode](const FilePath&) {
    switch (backupRestoreMode) {
      case BackupRestoreMode::Restore:
        return true;
      case BackupRestoreMode::Discard:
        return false;
      case BackupRestoreMode::Abort:
        throw RpcCommandFailed(
            "The project directory contains an auto-save backup (possibly from "
            "a previous application crash while having unsaved changes). Pass "
            "the 'backup' argument to specify how to proceed in this case.");
    }
  };
  auto editor = app.openProjectNonInteractive(fp, askForRestoringBackup);
  if (!editor) throw RpcInternalError();
  request.send(details(*editor, registry));
}

void ProjectEditorRpc::get(GuiApplication& app, RpcObjectRegistry& registry,
                           RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  request.send(details(editor, registry));
}

void ProjectEditorRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                           RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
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
}

void ProjectEditorRpc::save(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  editor.saveProjectNonInteractive();  // can throw
  request.send();
}

void ProjectEditorRpc::close(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  app.getRpcClients().check(
      request, editor.hasUnsavedChanges() ? "project:write" : "project:read",
      editor.getProject().getPath());  // can throw
  const auto& projects = app.getProjects();
  for (int i = 0; i < projects.count(); ++i) {
    if (projects.at(i).get() == &editor) {
      app.closeProject(i);
      request.send();
      return;
    }
  }
  throw RpcInternalError();
}

void ProjectEditorRpc::get_circuit(GuiApplication& app,
                                   RpcObjectRegistry& registry,
                                   RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  std::unique_ptr<SExpression> root =
      SExpression::createList("librepcb_circuit");
  editor.getProject().getCircuit().serialize(*root);
  request.send({{"content", toVariant(*root)}});
}

void ProjectEditorRpc::get_library_element(GuiApplication& app,
                                           RpcObjectRegistry& registry,
                                           RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  const Uuid uuid = getArg<Uuid>(request, "uuid");
  const ProjectLibrary& lib = editor.getProject().getLibrary();
  switch (getArg<LibraryElementType>(request, "type")) {
    case LibraryElementType::Symbol:
      request.send(libraryElementDetails(lib.getSymbol(uuid)));
      break;
    case LibraryElementType::Package:
      request.send(libraryElementDetails(lib.getPackage(uuid)));
      break;
    case LibraryElementType::Component:
      request.send(libraryElementDetails(lib.getComponent(uuid)));
      break;
    case LibraryElementType::Device:
      request.send(libraryElementDetails(lib.getDevice(uuid)));
      break;
    default:
      throw RpcInvalidArgs(
          "Only symbols, packages, components and devices are supported.");
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
