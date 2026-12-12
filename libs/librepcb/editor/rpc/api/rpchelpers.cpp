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
#include "rpchelpers.h"

#include "../../guiapplication.h"
#include "../../library/cmd/cmdlibraryelementedit.h"
#include "../../library/libraryeditor.h"
#include "../../library/libraryeditortab.h"
#include "../../library/libraryelementcache.h"
#include "../../mainwindow.h"
#include "../../project/board/board2dtab.h"
#include "../../project/board/boardeditor.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../../project/schematic/schematictab.h"

#include <librepcb/core/attribute/attribute.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/geometry/path.h>
#include <librepcb/core/library/cat/componentcategory.h>
#include <librepcb/core/library/cat/packagecategory.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/dev/part.h>
#include <librepcb/core/library/library.h>
#include <librepcb/core/library/org/organization.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/circuit/componentassemblyoption.h>
#include <librepcb/core/project/circuit/componentinstance.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/schematic/schematic.h>
#include <librepcb/core/workspace/workspace.h>

#include <QtCore>

#include <utility>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Local Functions
 ******************************************************************************/

static std::unique_ptr<SExpression> parseSExpression(const QVariant& value,
                                                     int depth = 0) noexcept {
  if (depth > 32) {
    return nullptr;  // Avoid stack exhaustion.
  }
  if (value.userType() == QMetaType::QString) {
    return SExpression::createString(value.toString());
  }
  if (value.userType() == QMetaType::QVariantList) {
    const QVariantList list = value.toList();
    if ((!list.isEmpty()) && (list.first().userType() == QMetaType::QString) &&
        (!list.first().toString().isEmpty())) {
      auto node = SExpression::createList(list.first().toString());
      for (int i = 1; i < list.count(); ++i) {
        if (auto child = parseSExpression(list.at(i), depth + 1)) {
          node->appendChild(std::move(child));
        } else {
          return nullptr;
        }
      }
      return node;
    }
  }
  return nullptr;
}

template <typename T>
static std::optional<T> getInt(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::LongLong) {
    const int64_t val = v.toLongLong();
    return std::in_range<T>(val) ? std::make_optional(static_cast<T>(val))
                                 : std::nullopt;
  } else if (v.userType() == QMetaType::ULongLong) {
    const uint64_t val = v.toULongLong();
    return std::in_range<T>(val) ? std::make_optional(static_cast<T>(val))
                                 : std::nullopt;
  }
  return std::nullopt;
}

static std::optional<QString> getString(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QString) return v.toString();
  return std::nullopt;
}

static LibraryElementType getLibraryElementType(LibraryBaseElement& element) {
  if (dynamic_cast<Library*>(&element)) {
    return LibraryElementType::Library;
  } else if (dynamic_cast<ComponentCategory*>(&element)) {
    return LibraryElementType::ComponentCategory;
  } else if (dynamic_cast<PackageCategory*>(&element)) {
    return LibraryElementType::PackageCategory;
  } else if (dynamic_cast<Symbol*>(&element)) {
    return LibraryElementType::Symbol;
  } else if (dynamic_cast<Package*>(&element)) {
    return LibraryElementType::Package;
  } else if (dynamic_cast<Component*>(&element)) {
    return LibraryElementType::Component;
  } else if (dynamic_cast<Device*>(&element)) {
    return LibraryElementType::Device;
  } else if (dynamic_cast<Organization*>(&element)) {
    return LibraryElementType::Organization;
  } else {
    throw RpcInternalError();
  }
}

/// Get the directory of the edited element (or for new elements, the
/// directory where it will be saved to).
static FilePath getLibraryElementPath(LibraryEditorTab& tab) {
  if (!tab.isNewElement()) {
    return tab.getDirectoryPath();
  }
  LibraryBaseElement& element = getLibraryElement(tab);
  const Library& lib = tab.getEditor().getLibrary();
  QString dirName;
  switch (getLibraryElementType(element)) {
    case LibraryElementType::ComponentCategory:
      dirName = lib.getElementsDirectoryName<ComponentCategory>();
      break;
    case LibraryElementType::PackageCategory:
      dirName = lib.getElementsDirectoryName<PackageCategory>();
      break;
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
    case LibraryElementType::Organization:
      dirName = lib.getElementsDirectoryName<Organization>();
      break;
    default:
      throw RpcInternalError();
  }
  return tab.getEditor().getFilePath().getPathTo(dirName).getPathTo(
      element.getUuid().toStr());
}

template <typename TTab, typename T>
static bool isCurrentProjectEditorTab(T& obj) noexcept {
  if (auto window = obj.getProjectEditor().getApp().getCurrentWindow()) {
    if (auto t = dynamic_cast<TTab*>(window->getCurrentTab().get())) {
      return (t->getProjectIndex() == obj.getProjectEditor().getUiIndex()) &&
          (t->getProjectObjectIndex() == obj.getUiIndex());
    }
  }
  return false;
}

/*******************************************************************************
 *  Argument Parsing
 ******************************************************************************/

std::optional<bool> RpcArgTraits<bool>::parse(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::Bool) return v.toBool();
  return std::nullopt;
}

std::optional<int32_t> RpcArgTraits<int32_t>::parse(
    const QVariant& v) noexcept {
  return getInt<int32_t>(v);
}

std::optional<uint32_t> RpcArgTraits<uint32_t>::parse(
    const QVariant& v) noexcept {
  return getInt<uint32_t>(v);
}

std::optional<QString> RpcArgTraits<QString>::parse(
    const QVariant& v) noexcept {
  return getString(v);
}

std::optional<QByteArray> RpcArgTraits<QByteArray>::parse(
    const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QByteArray) return v.toByteArray();
  return std::nullopt;
}

std::optional<QColor> RpcArgTraits<QColor>::parse(const QVariant& v) noexcept {
  const QString str = getString(v).value_or(QString());
  const QColor color(str);
  if (str.startsWith("#") && color.isValid()) return color;
  return std::nullopt;
}

std::optional<Length> RpcArgTraits<Length>::parse(const QVariant& v) noexcept {
  if (auto value = getInt<int64_t>(v)) return Length(*value);
  return std::nullopt;
}

std::optional<Point> RpcArgTraits<Point>::parse(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QVariantList) {
    const QVariantList list = v.toList();
    if (list.count() == 2) {
      const auto x = RpcArgTraits<Length>::parse(list.at(0));
      const auto y = RpcArgTraits<Length>::parse(list.at(1));
      if (x && y) return Point(*x, *y);
    }
  }
  return std::nullopt;
}

std::optional<Angle> RpcArgTraits<Angle>::parse(const QVariant& v) noexcept {
  if (auto value = getInt<int32_t>(v)) return Angle(*value);
  return std::nullopt;
}

std::optional<Uuid> RpcArgTraits<Uuid>::parse(const QVariant& v) noexcept {
  return Uuid::tryFromString(getString(v).value_or(QString()));
}

std::optional<Version> RpcArgTraits<Version>::parse(
    const QVariant& v) noexcept {
  return Version::tryFromString(getString(v).value_or(QString()));
}

std::optional<ElementName> RpcArgTraits<ElementName>::parse(
    const QVariant& v) noexcept {
  return parseElementName(getString(v).value_or(QString()));
}

std::optional<FileProofName> RpcArgTraits<FileProofName>::parse(
    const QVariant& v) noexcept {
  return parseFileProofName(getString(v).value_or(QString()));
}

std::optional<SExpression> RpcArgTraits<SExpression>::parse(
    const QVariant& v) noexcept {
  if (auto node = parseSExpression(v)) return *node;
  return std::nullopt;
}

std::optional<QVariantMap> RpcArgTraits<QVariantMap>::parse(
    const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QVariantMap) return v.toMap();
  return std::nullopt;
}

FilePath parseFilePath(const QString& path, const FilePath& base,
                       bool allowOutside) {
  FilePath fp(path);
  if ((!fp.isValid()) && base.isValid()) {
    fp = base.getPathTo(path);
  }
  const FilePath fpUnique = fp.toUnique();
  const FilePath baseUnique = base.toUnique();
  if ((!fp.isValid()) || (!fpUnique.isValid()) || (!baseUnique.isValid())) {
    throw RpcInvalidArgs(
        QString("The value '%1' is not a valid file path.").arg(path));
  }
  if (fpUnique == baseUnique) {
    throw RpcInvalidArgs(
        QString("The base directory '%1' cannot be used.").arg(fp.toNative()));
  }
  if ((!allowOutside) && (!fpUnique.isLocatedInDir(baseUnique))) {
    throw RpcInvalidArgs(
        QString("The path must be within '%1'.").arg(base.toNative()));
  }
  return fp;
}

/*******************************************************************************
 *  Value Conversion
 ******************************************************************************/

QVariant toVariant(const Length& obj) noexcept {
  return static_cast<qint64>(obj.toNm());
}

QVariant toVariant(const Point& obj) noexcept {
  return QVariantList{
      toVariant(obj.getX()),
      toVariant(obj.getY()),
  };
}

QVariant toVariant(const Angle& obj) noexcept {
  return obj.toMicroDeg();
}

QVariant toVariant(const Path& obj) noexcept {
  return toVariant(obj.getVertices(), [](const Vertex& vertex) {
    return QVariantList{
        toVariant(vertex.getPos().getX()),
        toVariant(vertex.getPos().getY()),
        toVariant(vertex.getAngle()),
    };
  });
}

QVariant toVariant(const Uuid& obj) noexcept {
  return obj.toStr();
}

QVariant toVariant(const FilePath& obj) noexcept {
  return obj.isValid() ? obj.toStr() : QVariant();
}

QVariant toVariant(const SExpression& node) {
  if (node.isList()) {
    QVariantList list{node.getName()};
    for (const SExpression* child :
         node.getChildren(SExpression::Type::List | SExpression::Type::Token |
                          SExpression::Type::String)) {
      list.append(toVariant(*child));
    }
    return list;
  } else {
    return node.getValue();
  }
}

QVariant toVariant(const QStringList& list) noexcept {
  return QVariant(list).value<QVariantList>();
}

QVariant toVariant(const QList<QByteArray>& list) noexcept {
  return toVariant(list, [](const QByteArray& item) { return item; });
}

/*******************************************************************************
 *  Item Editing
 ******************************************************************************/

EditArgs getEditArgs(const RpcRequest& request) {
  EditArgs args;
  args.add = getOptionalArg<QList<SExpression>>(request, "add")
                 .value_or(QList<SExpression>());
  args.update = getOptionalArg<QList<SExpression>>(request, "update")
                    .value_or(QList<SExpression>());
  args.remove =
      getOptionalArg<QList<Uuid>>(request, "remove").value_or(QList<Uuid>());
  return args;
}

void throwUnsupportedItem(const SExpression& node) {
  throw RpcInvalidArgs(QString("Unsupported item type '%1' in this context.")
                           .arg(node.getName()));
}

void throwUnknownItem(const Uuid& uuid) {
  throw RpcInvalidArgs(
      QString("Item '%1' does not exist in this context.").arg(uuid.toStr()));
}

/*******************************************************************************
 *  Permissions
 ******************************************************************************/

std::pair<RpcScope, FilePath> getPermissionTarget(ProjectEditor& obj) {
  return std::make_pair(RpcScope::Project, obj.getProject().getPath());
}

std::pair<RpcScope, FilePath> getPermissionTarget(SchematicEditor& obj) {
  return getPermissionTarget(obj.getProjectEditor());
}

std::pair<RpcScope, FilePath> getPermissionTarget(BoardEditor& obj) {
  return getPermissionTarget(obj.getProjectEditor());
}

std::pair<RpcScope, FilePath> getPermissionTarget(LibraryEditorTab& obj) {
  return std::make_pair(RpcScope::Library, obj.getEditor().getFilePath());
}

/*******************************************************************************
 *  Window Management
 ******************************************************************************/

void addTab(GuiApplication& app, std::shared_ptr<WindowTab> tab) {
  auto window = app.getCurrentWindow();
  if (!window) {
    throw RpcUnexpectedState("No application window available.");
  }
  window->addTab(tab);
}

/*******************************************************************************
 *  Library Element Editors
 ******************************************************************************/

LibraryEditorTab* tryGetLibraryElementTab(RpcObjectRegistry& registry,
                                          const QVariant& handle) noexcept {
  auto tab = registry.tryGetAs<LibraryEditorTab>(handle);
  return (tab && tab->getLibraryElement()) ? tab : nullptr;
}

LibraryEditorTab& getLibraryElementTab(RpcObjectRegistry& registry,
                                       const QVariant& handle) {
  if (auto tab = tryGetLibraryElementTab(registry, handle)) {
    return *tab;
  }
  throw RpcInvalidHandle();
}

LibraryBaseElement& getLibraryElement(LibraryEditorTab& tab) {
  if (auto element = tab.getLibraryElement()) {
    return *element;
  }
  throw RpcInvalidHandle();
}

QVariantMap libraryElementEditorSummary(GuiApplication& app,
                                        RpcObjectRegistry& registry,
                                        LibraryEditorTab& tab) {
  LibraryBaseElement& element = getLibraryElement(tab);
  const FilePath libsPath = app.getWorkspace().getLibrariesPath();
  bool current = false;
  if (auto window = app.getCurrentWindow()) {
    current = (window->getCurrentTab().get() == &tab);
  }
  return {
      {"obj", registry.getHandle(tab)},
      {"type", toVariant(getLibraryElementType(element))},
      {"uuid", toVariant(element.getUuid())},
      {"name", *element.getNames().getDefaultValue()},
      {"path", getLibraryElementPath(tab).toRelative(libsPath)},
      {"library", tab.getEditor().getFilePath().toRelative(libsPath)},
      {"new", tab.isNewElement()},
      {"dirty", tab.isDirty()},
      {"writable", tab.getEditor().isWritable()},
      {"current", current},
  };
}

void checkWritable(LibraryEditorTab& tab) {
  if (!tab.getEditor().isWritable()) {
    throw RpcUnexpectedState(
        "The library element is read-only (e.g. it is located in a remote "
        "library).");
  }
}

LibraryEditor& openLibraryEditor(GuiApplication& app, const FilePath& libDir) {
  if (!LibraryBaseElement::isValidElementDirectory<Library>(libDir)) {
    throw RpcInvalidArgs(
        QString("The directory '%1' is not a library.").arg(libDir.toNative()));
  }
  auto editor = app.openLibraryNonInteractive(
      libDir, &TransactionalFileSystem::RestoreMode::abort);  // can throw
  if (!editor) throw RpcInternalError();
  return *editor;
}

LibraryEditor& getTargetLibraryEditor(RpcContext& ctx, RpcRequest& request) {
  const FilePath libDir =
      parseFilePath(getArg<QString>(request, "library"),
                    ctx.app.getWorkspace().getLibrariesPath(), false);
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Write, libDir);
  LibraryEditor& editor = openLibraryEditor(ctx.app, libDir);  // can throw
  if (!editor.isWritable()) {
    throw RpcUnexpectedState("The library is read-only.");
  }
  return editor;
}

void setLibraryElementMetadata(CmdLibraryElementEdit& cmd,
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

/*******************************************************************************
 *  Project Editors
 ******************************************************************************/

QVariantMap schematicEditorSummary(SchematicEditor& obj,
                                   RpcObjectRegistry& registry) noexcept {
  const Schematic& schematic = obj.getSchematic();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(schematic.getUuid())},
      {"name", *schematic.getName()},
      {"current", isCurrentProjectEditorTab<SchematicTab>(obj)},
  };
}

QVariantMap boardEditorSummary(BoardEditor& obj,
                               RpcObjectRegistry& registry) noexcept {
  const Board& board = obj.getBoard();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(board.getUuid())},
      {"name", *board.getName()},
      {"current", isCurrentProjectEditorTab<Board2dTab>(obj)},
  };
}

ComponentInstance& getComponentInstanceArg(Project& project,
                                           const RpcRequest& request,
                                           const QString& argName) {
  const Uuid uuid = getArg<Uuid>(request, argName);
  if (ComponentInstance* cmp =
          project.getCircuit().getComponentInstanceByUuid(uuid)) {
    return *cmp;
  }
  throw RpcInvalidArgs(
      QString("Component instance '%1' does not exist.").arg(uuid.toStr()));
}

std::shared_ptr<ComponentAssemblyOption> buildAssemblyOption(
    GuiApplication& app, Project& project, const Uuid& deviceUuid,
    const std::optional<QVariantMap>& part) {
  const auto& cache = app.getLibraryElementCache();
  auto libDev = cache.get<Device>(deviceUuid, true);  // can throw
  PartList parts;
  if (part) {
    parts.append(std::make_shared<Part>(
        SimpleString(part->value("mpn").toString()),
        SimpleString(part->value("manufacturer").toString()), AttributeList()));
  }
  QSet<Uuid> assemblyVariants;
  if (auto libPkg = cache.get<Package>(libDev->getPackageUuid(), false)) {
    if (libPkg->getAssemblyType(true) != Package::AssemblyType::None) {
      assemblyVariants =
          project.getCircuit().getAssemblyVariants().getUuidSet();
    }
  }
  return std::make_shared<ComponentAssemblyOption>(
      libDev->getUuid(), libDev->getAttributes(), assemblyVariants, parts);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
