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
#include "libraryelementeditorrpc.h"

#include "../../dialogs/directorylockhandlerdialog.h"
#include "../../guiapplication.h"
#include "../rpcclients.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpclibraryhelpers.h"
#include "rpctypes.h"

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
static TTab& openElement(GuiApplication& app, const RpcRequest& request) {
  Workspace& ws = app.getWorkspace();
  FilePath fp;
  if (auto path = getOptionalArg<QString>(request, "path")) {
    fp = parseLibraryPath(*path, ws.getLibrariesPath());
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

  // If the element is already open, return its editor.
  for (const auto& lib : app.getLibraries()) {
    for (LibraryEditorTab* tab : lib->getTabs()) {
      if (auto t = dynamic_cast<TTab*>(tab)) {
        if (t->getDirectoryPath() == fp) {
          return *t;
        }
      }
    }
  }

  // Open the library and the element.
  const FilePath libDir = fp.getParentDir().getParentDir();
  LibraryEditor& editor = openLibraryEditor(app, libDir.toStr());  // can throw
  auto fs = TransactionalFileSystem::open(
      fp, editor.isWritable(), &TransactionalFileSystem::RestoreMode::abort,
      DirectoryLockHandlerDialog::createDirectoryLockCallback());  // can throw
  std::unique_ptr<TElement> element = TElement::open(
      std::make_unique<TransactionalDirectory>(fs));  // can throw
  return addLibraryElementTab<TElement, TTab>(app, editor, std::move(element));
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void LibraryElementEditorRpc::list(GuiApplication& app,
                                   RpcObjectRegistry& registry,
                                   RpcRequest& request) {
  QVariantList editors;
  for (const auto& lib : app.getLibraries()) {
    for (LibraryEditorTab* tab : lib->getTabs()) {
      if (isLibraryElementTab(*tab)) {
        editors.append(libraryElementEditorSummary(app, registry, *tab));
      }
    }
  }
  request.send({{"editors", editors}});
}

void LibraryElementEditorRpc::open(GuiApplication& app,
                                   RpcObjectRegistry& registry,
                                   RpcRequest& request) {
  LibraryEditorTab* tab = nullptr;
  switch (getArg<LibraryElementType>(request, "type")) {
    case LibraryElementType::Symbol:
      tab = &openElement<Symbol, SymbolTab>(app, request);
      break;
    case LibraryElementType::Package:
      tab = &openElement<Package, PackageTab>(app, request);
      break;
    case LibraryElementType::Component:
      tab = &openElement<Component, ComponentTab>(app, request);
      break;
    case LibraryElementType::Device:
      tab = &openElement<Device, DeviceTab>(app, request);
      break;
    default:
      throw RpcInvalidArgs(
          "Only symbols, packages, components and devices can be opened.");
  }
  request.send(libraryElementEditorSummary(app, registry, *tab));
}

void LibraryElementEditorRpc::get(GuiApplication& app,
                                  RpcObjectRegistry& registry,
                                  RpcRequest& request) {
  LibraryEditorTab& tab = getLibraryElementTab(registry, request.getArg("obj"));
  const LibraryBaseElement& element = getLibraryElement(tab);
  QVariantMap result = libraryElementEditorSummary(app, registry, tab);
  result.insert("content", toVariant(element.serialize()));
  request.send(result);
}

void LibraryElementEditorRpc::save(GuiApplication& app,
                                   RpcObjectRegistry& registry,
                                   RpcRequest& request) {
  LibraryEditorTab& tab = getLibraryElementTab(registry, request.getArg("obj"));
  checkWritable(tab);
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
  request.send(libraryElementEditorSummary(app, registry, tab));
}

void LibraryElementEditorRpc::close(GuiApplication& app,
                                    RpcObjectRegistry& registry,
                                    RpcRequest& request) {
  LibraryEditorTab& tab = getLibraryElementTab(registry, request.getArg("obj"));
  if (tab.isDirty()) {
    app.getRpcClients().check(request, "library:write",
                              tab.getEditor().getFilePath());  // can throw
  }
  emit tab.closeEnforced();
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
