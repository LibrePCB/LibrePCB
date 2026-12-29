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
#include "libraryelementeditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../library/cmp/componenttab.h"
#include "../../library/dev/devicetab.h"
#include "../../library/libraryeditor.h"
#include "../../library/pkg/packagetab.h"
#include "../../library/sym/symboltab.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpctypes.h"

#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacelibrarydb.h>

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

template <typename TElement, typename TTab>
static TTab& openElement(RpcContext& ctx, RpcRequest& request) {
  GuiApplication& app = ctx.app;
  Workspace& ws = app.getWorkspace();
  FilePath fp;
  if (auto path = getOptionalArg<QString>(request, "path")) {
    fp = parseFilePath(*path, ws.getLibrariesPath(), false);
  } else if (auto uuid = getOptionalArg<Uuid>(request, "uuid")) {
    fp = ws.getLibraryDb().getLatest<TElement>(*uuid);  // can throw
    if (!fp.isValid()) {
      throw RpcInvalidArgs(
          QString("Library element '%1' not found.").arg(uuid->toStr()));
    }
  } else {
    throw RpcInvalidArgs("Either 'path' or 'uuid' must be provided.");
  }
  if (!LibraryBaseElement::isValidElementDirectory<TElement>(fp)) {
    throw RpcInvalidArgs(QString("Not a valid library element directory: '%1'")
                             .arg(fp.toNative()));
  }
  const FilePath libDir = fp.getParentDir().getParentDir();

  // Check permissions.
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Read, libDir);

  // If the element is already open, return its editor.
  for (const auto& lib : app.getLibraries()) {
    const QVector<LibraryEditorTab*> tabs = lib->getTabs();
    for (LibraryEditorTab* tab : tabs) {
      if (auto t = dynamic_cast<TTab*>(tab)) {
        if (t->getDirectoryPath() == fp) {
          return *t;
        }
      }
    }
  }

  // Open the library and the element.
  LibraryEditor& editor = openLibraryEditor(app, libDir);  // can throw
  auto fs = TransactionalFileSystem::open(
      fp, editor.isWritable(),
      &TransactionalFileSystem::RestoreMode::abort);  // can throw
  std::unique_ptr<TElement> element = TElement::open(
      std::make_unique<TransactionalDirectory>(fs));  // can throw
  return addLibraryElementTab<TTab>(app, editor, std::move(element));
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void LibraryElementEditorUnstableRpc::list(RpcContext& ctx,
                                           RpcRequest& request) {
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Read);
  QVariantList editors;
  for (const auto& lib : ctx.app.getLibraries()) {
    const QVector<LibraryEditorTab*> tabs = lib->getTabs();
    for (LibraryEditorTab* tab : tabs) {
      if (tryGetLibraryElement(*tab)) {
        editors.append(
            libraryElementEditorSummary(ctx.app, ctx.registry, *tab));
      }
    }
  }
  request.send({{"editors", editors}});
}

void LibraryElementEditorUnstableRpc::open(RpcContext& ctx,
                                           RpcRequest& request) {
  LibraryEditorTab* tab = nullptr;
  switch (getArg<LibraryElementType>(request, "type")) {
    case LibraryElementType::Symbol:
      tab = &openElement<Symbol, SymbolTab>(ctx, request);
      break;
    case LibraryElementType::Package:
      tab = &openElement<Package, PackageTab>(ctx, request);
      break;
    case LibraryElementType::Component:
      tab = &openElement<Component, ComponentTab>(ctx, request);
      break;
    case LibraryElementType::Device:
      tab = &openElement<Device, DeviceTab>(ctx, request);
      break;
    default:
      throw RpcInvalidArgs(
          "Only symbols, packages, components and devices can be opened.");
  }
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, *tab));
}

void LibraryElementEditorUnstableRpc::get(RpcContext& ctx,
                                          RpcRequest& request) {
  LibraryEditorTab& tab = requireObject(
      ctx, request, getLibraryElementTab(ctx.registry, request.getArg("obj")),
      RpcLevel::Read);
  const LibraryBaseElement& element = getLibraryElement(tab);
  QVariantMap result = libraryElementEditorSummary(ctx.app, ctx.registry, tab);
  result.insert("content", toVariant(*element.serialize()));
  request.send(result);
}

void LibraryElementEditorUnstableRpc::save(RpcContext& ctx,
                                           RpcRequest& request) {
  LibraryEditorTab& tab = requireObject(
      ctx, request, getLibraryElementTab(ctx.registry, request.getArg("obj")),
      RpcLevel::Write);
  checkWritable(tab);
  throwIfToolActive(tab.getUndoStack());
  if (auto t = dynamic_cast<SymbolTab*>(&tab)) {
    t->saveNonInteractive();  // can throw
  } else if (auto t = dynamic_cast<PackageTab*>(&tab)) {
    t->saveNonInteractive();  // can throw
  } else if (auto t = dynamic_cast<ComponentTab*>(&tab)) {
    t->saveNonInteractive();  // can throw
  } else if (auto t = dynamic_cast<DeviceTab*>(&tab)) {
    t->saveNonInteractive();  // can throw
  } else {
    throw RpcInvalidHandle();
  }
  request.send(libraryElementEditorSummary(ctx.app, ctx.registry, tab));
}

void LibraryElementEditorUnstableRpc::close(RpcContext& ctx,
                                            RpcRequest& request) {
  LibraryEditorTab& tab =
      getLibraryElementTab(ctx.registry, request.getArg("obj"));
  // Discarding a new element which was never saved requires only the write
  // permission, since nothing in the library is lost (e.g. for cleaning up
  // after a failed creation).
  requireClosePermission(
      ctx, request, tab, tab.isDirty(),
      tab.isNewElement() ? RpcLevel::Write : RpcLevel::Admin);
  emit tab.closeEnforced();
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
