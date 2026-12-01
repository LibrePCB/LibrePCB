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

#ifndef LIBREPCB_EDITOR_RPCLIBRARYHELPERS_H
#define LIBREPCB_EDITOR_RPCLIBRARYHELPERS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../../guiapplication.h"
#include "../../library/cmd/cmdlibraryelementedit.h"
#include "../../library/cmp/componenttab.h"
#include "../../library/dev/devicetab.h"
#include "../../library/libraryeditor.h"
#include "../../library/pkg/packagetab.h"
#include "../../library/sym/symboltab.h"
#include "../../mainwindow.h"
#include "../../undostack.h"
#include "../rpcclients.h"
#include "../rpcobjectregistry.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpctypes.h"

#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/library.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

#include <memory>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Library Element Editor Helpers
 ******************************************************************************/

/// Check whether a tab is a (supported) library element editor.
inline bool isLibraryElementTab(LibraryEditorTab& tab) noexcept {
  return dynamic_cast<SymbolTab*>(&tab) || dynamic_cast<PackageTab*>(&tab) ||
      dynamic_cast<ComponentTab*>(&tab) || dynamic_cast<DeviceTab*>(&tab);
}

/// Get the library element editor tab referenced by a handle, or nullptr if
/// the handle does not refer to a (supported) library element editor.
inline LibraryEditorTab* tryGetLibraryElementTab(RpcObjectRegistry& registry,
                                                 const QVariant& handle) {
  if (auto tab = registry.tryGetAs<SymbolTab>(handle)) return tab;
  if (auto tab = registry.tryGetAs<PackageTab>(handle)) return tab;
  if (auto tab = registry.tryGetAs<ComponentTab>(handle)) return tab;
  if (auto tab = registry.tryGetAs<DeviceTab>(handle)) return tab;
  return nullptr;
}

/// Get the library element editor tab referenced by a handle.
inline LibraryEditorTab& getLibraryElementTab(RpcObjectRegistry& registry,
                                              const QVariant& handle) {
  if (auto tab = tryGetLibraryElementTab(registry, handle)) {
    return *tab;
  }
  throw RpcInvalidHandle();
}

/// Get the edited library element of a library element editor tab.
inline LibraryBaseElement& getLibraryElement(LibraryEditorTab& tab) {
  if (auto t = dynamic_cast<SymbolTab*>(&tab)) return t->getSymbol();
  if (auto t = dynamic_cast<PackageTab*>(&tab)) return t->getPackage();
  if (auto t = dynamic_cast<ComponentTab*>(&tab)) return t->getComponent();
  if (auto t = dynamic_cast<DeviceTab*>(&tab)) return t->getDevice();
  throw RpcInvalidHandle();
}

inline LibraryElementType getLibraryElementType(LibraryEditorTab& tab) {
  if (dynamic_cast<SymbolTab*>(&tab)) return LibraryElementType::Symbol;
  if (dynamic_cast<PackageTab*>(&tab)) return LibraryElementType::Package;
  if (dynamic_cast<ComponentTab*>(&tab)) return LibraryElementType::Component;
  if (dynamic_cast<DeviceTab*>(&tab)) return LibraryElementType::Device;
  throw RpcInvalidHandle();
}

/// Get the directory of the edited element (or for new elements, the
/// directory where it will be saved to).
inline FilePath getLibraryElementPath(LibraryEditorTab& tab) {
  if (!tab.isNewElement()) {
    return tab.getDirectoryPath();
  }
  const Library& lib = tab.getEditor().getLibrary();
  QString dirName;
  switch (getLibraryElementType(tab)) {
    case LibraryElementType::Symbol:
      dirName = lib.getElementsDirectoryName<Symbol>();
      break;
    case LibraryElementType::Package:
      dirName = lib.getElementsDirectoryName<Package>();
      break;
    case LibraryElementType::Component:
      dirName = lib.getElementsDirectoryName<Component>();
      break;
    case LibraryElementType::Device:
      dirName = lib.getElementsDirectoryName<Device>();
      break;
    default:
      throw RpcInternalError();
  }
  return tab.getEditor().getFilePath().getPathTo(dirName).getPathTo(
      getLibraryElement(tab).getUuid().toStr());
}

inline QVariantMap libraryElementEditorSummary(GuiApplication& app,
                                               RpcObjectRegistry& registry,
                                               LibraryEditorTab& tab) {
  const LibraryBaseElement& element = getLibraryElement(tab);
  const FilePath libsPath = app.getWorkspace().getLibrariesPath();
  bool current = false;
  if (auto window = app.getCurrentWindow()) {
    current = (window->getCurrentTab().get() == &tab);
  }
  return {
      {"obj", registry.getHandle(tab)},
      {"type", toVariant(getLibraryElementType(tab))},
      {"uuid", toVariant(element.getUuid())},
      {"name", *element.getNames().getDefaultValue()},
      {"path", toPrivacyPath(getLibraryElementPath(tab), libsPath)},
      {"library", toPrivacyPath(tab.getEditor().getFilePath(), libsPath)},
      {"new", tab.isNewElement()},
      {"dirty", tab.isDirty()},
      {"writable", tab.getEditor().isWritable()},
      {"current", current},
  };
}

/// Throw an error if the library element of an editor must not be modified.
inline void checkWritable(LibraryEditorTab& tab) {
  if (!tab.getEditor().isWritable()) {
    throw RpcUnexpectedState(
        "The library element is read-only (e.g. it is located in a remote "
        "library).");
  }
}

/// Get the (opened) library editor of a library directory, opening it if
/// needed.
inline LibraryEditor& openLibraryEditor(GuiApplication& app,
                                        const QString& path) {
  const FilePath libDir =
      parseLibraryPath(path, app.getWorkspace().getLibrariesPath());
  if (!LibraryBaseElement::isValidElementDirectory<Library>(libDir)) {
    throw RpcInvalidArgs(
        QString("The directory '%1' is not a library.").arg(path));
  }
  auto editor = app.openLibraryNonInteractive(
      libDir, &TransactionalFileSystem::RestoreMode::abort);  // can throw
  if (!editor) throw RpcInternalError();
  return *editor;
}

/// Open a library element in a new editor tab (of the current window).
template <typename TElement, typename TTab>
TTab& addLibraryElementTab(GuiApplication& app, LibraryEditor& editor,
                           std::unique_ptr<TElement> element) {
  auto window = app.getCurrentWindow();
  if (!window) {
    throw RpcUnexpectedState("No application window available.");
  }
  // Note: The mode "Open" skips the wizard mode also for new elements (new
  // elements are detected by their directory, not by the mode).
  auto tab =
      std::make_shared<TTab>(editor, std::move(element), TTab::Mode::Open);
  window->addTab(tab);
  return *tab;
}

/// Apply the common metadata arguments of the `set` methods.
inline void setLibraryElementMetadata(CmdLibraryElementEdit& cmd,
                                      const RpcRequest& request) {
  if (auto v = getOptionalArg<ElementName>(request, "name")) {
    cmd.setName(QString(), *v);
  }
  if (auto v = getOptionalArg<QString>(request, "description")) {
    cmd.setDescription(QString(), v->trimmed());
  }
  if (auto v = getOptionalArg<QString>(request, "keywords")) {
    cmd.setKeywords(QString(), v->trimmed());
  }
  if (auto v = getOptionalArg<QString>(request, "author")) {
    cmd.setAuthor(v->trimmed());
  }
  if (auto v = getOptionalArg<Version>(request, "version")) {
    cmd.setVersion(*v);
  }
  if (auto v = getOptionalArg<bool>(request, "deprecated")) {
    cmd.setDeprecated(*v);
  }
  if (auto v = getOptionalArg<QSet<Uuid>>(request, "categories")) {
    cmd.setCategories(*v);
  }
}

/// Get the writable library editor of the `library` argument of the
/// `create` methods (opening it if needed).
inline LibraryEditor& getTargetLibraryEditor(GuiApplication& app,
                                             RpcRequest& request) {
  const FilePath libDir =
      parseLibraryPath(getArg<QString>(request, "library"),
                       app.getWorkspace().getLibrariesPath());
  app.getRpcClients().check(request, "library:write", libDir);  // can throw
  LibraryEditor& editor = openLibraryEditor(app, libDir.toStr());
  if (!editor.isWritable()) {
    throw RpcUnexpectedState("The library is read-only.");
  }
  return editor;
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
