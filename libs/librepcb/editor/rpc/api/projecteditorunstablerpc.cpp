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
#include "projecteditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../mainwindow.h"
#include "../../project/board/boardeditor.h"
#include "../../project/cmd/cmdprojectedit.h"
#include "../../project/newprojectwizard/newprojectwizard.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpctypes.h"

#include <librepcb/core/application.h>
#include <librepcb/core/attribute/attribute.h>
#include <librepcb/core/fileio/filepath.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/projectlibrary.h>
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

static QVariantMap libraryElementDetails(const LibraryBaseElement* element) {
  if (!element) {
    throw RpcInvalidArgs(
        "The library element does not exist in the project library.");
  }
  return {
      {"uuid", element->getUuid().toStr()},
      {"version", element->getVersion().toStr()},
      {"name", *element->getNames().getDefaultValue()},
      {"content", toVariant(*element->serialize())},
  };
}

static QVariantMap summary(ProjectEditor& obj, RpcObjectRegistry& registry) {
  const Project& project = obj.getProject();
  bool current = false;
  if (auto window = obj.getApp().getCurrentWindow()) {
    current = window->getCurrentProject() == obj.getUiIndex();
  }
  return {
      {"obj", registry.getHandle(obj)},
      {"name", *project.getName()},
      {"path", project.getFilepath().toStr()},
      {"dirty", obj.hasUnsavedChanges()},
      {"current", current},
  };
}

static QVariantMap details(ProjectEditor& obj, RpcObjectRegistry& registry) {
  const Project& project = obj.getProject();
  const auto attributes = toVariant(project.getAttributes());
  const auto sheets = toVariant(
      obj.getSchematics(), [&](const std::shared_ptr<SchematicEditor>& obj) {
        return schematicEditorSummary(*obj, registry);
      });
  const auto boards =
      toVariant(obj.getBoards(), [&](const std::shared_ptr<BoardEditor>& obj) {
        return boardEditorSummary(*obj, registry);
      });
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", project.getUuid().toStr()},
      {"name", *project.getName()},
      {"path", project.getFilepath().toStr()},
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

void ProjectEditorUnstableRpc::list(RpcContext& ctx, RpcRequest& request) {
  ctx.perms.require(request, RpcScope::Project, RpcLevel::Read);
  QVariantList projects;
  for (const auto& editor : ctx.app.getProjects()) {
    projects.append(summary(*editor, ctx.registry));
  }
  request.send({{"projects", projects}});
}

void ProjectEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  // Parse arguments.
  const auto& ws = ctx.app.getWorkspace();
  const FilePath fp = parseFilePath(getArg<QString>(request, "path"),
                                    ws.getProjectsPath(), true);
  if (fp.getSuffix() != "lpp") {
    throw RpcInvalidArgs("The project file must have the suffix '.lpp'.");
  }
  const FilePath fpUnique = fp.toUnique();
  if (fpUnique.isLocatedInDir(ws.getPath().toUnique()) &&
      (!fpUnique.isLocatedInDir(ws.getProjectsPath().toUnique()))) {
    throw RpcInvalidArgs(
        "File path needs to be either inside the workspace's projects folder, "
        "or outside of the workspace's root folder.");
  }
  // Same as NewProjectWizardPage_Metadata::validatePage().
  const FilePath dir = fp.getParentDir();
  if ((dir.isExistingDir() && (!dir.isEmptyDir())) || dir.isExistingFile()) {
    throw RpcInvalidArgs(
        QString("The project directory '%1' exists already and is not empty.")
            .arg(dir.toNative()));
  }
  std::optional<ElementName> name =
      getOptionalArg<ElementName>(request, "name");
  if (!name) {
    name = parseElementName(cleanElementName(fp.getCompleteBasename()));
  }
  if (!name) {
    throw RpcInvalidArgs(
        "Could not derive the project name from the file name, specify the "
        "argument 'name'.");
  }
  const QString license =
      getOptionalArg<QString>(request, "license").value_or(QString()).toLower();
  if ((!license.isEmpty()) &&
      ((!QRegularExpression("^[a-z0-9.-]+$").match(license).hasMatch()) ||
       (!Application::getResourcesDir()
             .getPathTo("licenses/" % license % ".txt")
             .isExistingFile()))) {
    throw RpcInvalidArgs(QString("Unknown license: '%1'").arg(license));
  }

  // Check permissions.
  ctx.perms.requireCreate(request, RpcScope::Project, fp.getParentDir());

  // Create the project and grant full access to its creator.
  const auto& wsSettings = ws.getSettings();
  auto project = NewProjectWizard::createProject(wsSettings, fp, *name,
                                                 wsSettings.userName.get(),
                                                 license, nullptr, nullptr);
  project.reset();  // Release lock.
  ctx.perms.grant(request, RpcScope::Project, fp.getParentDir(),
                  RpcLevel::Admin);
  auto editor = ctx.app.openProjectNonInteractive(
      fp, &TransactionalFileSystem::RestoreMode::abort, nullptr);
  if (!editor) throw RpcInternalError();
  request.send(details(*editor, ctx.registry));
}

void ProjectEditorUnstableRpc::open(RpcContext& ctx, RpcRequest& request) {
  const FilePath fp =
      parseFilePath(getArg<QString>(request, "path"),
                    ctx.app.getWorkspace().getProjectsPath(), true);
  // Note: Opening a non-existent project would create directories.
  if ((!fp.isExistingFile()) ||
      ((fp.getSuffix() != "lpp") && (fp.getSuffix() != "lppz"))) {
    throw RpcInvalidArgs("The path must be an existing *.lpp or *.lppz file.");
  }
  const auto backupRestoreMode =
      getOptionalArg<BackupRestoreMode>(request, "backup")
          .value_or(BackupRestoreMode::Abort);
  ctx.perms.require(request, RpcScope::Project,
                    (backupRestoreMode == BackupRestoreMode::Discard)
                        ? RpcLevel::Admin
                        : RpcLevel::Read,
                    (fp.getSuffix() == "lppz") ? fp : fp.getParentDir());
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
    throw RpcInternalError();
  };
  auto editor =
      ctx.app.openProjectNonInteractive(fp, askForRestoringBackup, nullptr);
  if (!editor) throw RpcInternalError();
  request.send(details(*editor, ctx.registry));
}

void ProjectEditorUnstableRpc::get(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Read);
  request.send(details(editor, ctx.registry));
}

void ProjectEditorUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Write);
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
  if (const auto v = getOptionalArg<QStringList>(request, "locale_order")) {
    static const QRegularExpression sRegex("^[a-z]{2,3}(_[A-Za-z]+)*$");
    for (const QString& locale : *v) {
      if ((!sRegex.match(locale).hasMatch()) ||
          (QLocale(locale).language() == QLocale::C)) {
        throw RpcInvalidArgs(QString("Invalid locale: '%1'").arg(locale));
      }
    }
    cmd->setLocaleOrder(*v);
  }
  if (const auto v = getOptionalArg<QStringList>(request, "norm_order")) {
    static const QRegularExpression sRegex("^[A-Za-z0-9. -]*$");
    for (const QString& norm : *v) {
      if (!sRegex.match(norm).hasMatch()) {
        throw RpcInvalidArgs(QString("Invalid norm: '%1'").arg(norm));
      }
    }
    cmd->setNormOrder(*v);
  }
  editor.getUndoStack().execCmd(cmd.release());
  request.send(details(editor, ctx.registry));
}

void ProjectEditorUnstableRpc::save(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Write);
  throwIfToolActive(editor.getUndoStack());
  editor.saveProjectNonInteractive();  // can throw
  request.send();
}

void ProjectEditorUnstableRpc::close(RpcContext& ctx, RpcRequest& request) {
  auto& editor = ctx.registry.getAs<ProjectEditor>(request.getArg("obj"));
  requireClosePermission(ctx, request, editor, editor.hasUnsavedChanges());
  ctx.app.closeProject(editor);
  request.send();
}

void ProjectEditorUnstableRpc::get_circuit(RpcContext& ctx,
                                           RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Read);
  std::unique_ptr<SExpression> root =
      SExpression::createList("librepcb_circuit");
  editor.getProject().getCircuit().serialize(*root);
  request.send({{"content", toVariant(*root)}});
}

void ProjectEditorUnstableRpc::get_library_element(RpcContext& ctx,
                                                   RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Read);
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
