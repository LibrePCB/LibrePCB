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

#include <librepcb/core/attribute/attributetype.h>
#include <librepcb/core/attribute/attributeunit.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/geometry/path.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/dev/part.h>
#include <librepcb/core/library/library.h>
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

#include <limits>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Local Functions
 ******************************************************************************/

/// Maximum nesting depth of `SExpr` arguments (to avoid stack exhaustion).
static constexpr int MAX_SEXPR_DEPTH = 64;

/// Convert the protocol's `SExpr` representation into an S-expression (see
/// toVariant(const SExpression&)). Throws InvalidArgs on invalid values.
static std::unique_ptr<SExpression> parseSExpr(const QVariant& value,
                                               const QString& argName,
                                               int depth = 0) {
  if (depth > MAX_SEXPR_DEPTH) {
    throw RpcInvalidArgs(
        QString("S-expression of argument '%1' is nested too deep.")
            .arg(argName));
  }
  if (value.userType() == QMetaType::QString) {
    return SExpression::createString(value.toString());
  }
  if (value.userType() == QMetaType::QVariantList) {
    const QVariantList list = value.toList();
    if ((!list.isEmpty()) && (list.first().userType() == QMetaType::QString) &&
        (!list.first().toString().isEmpty())) {
      std::unique_ptr<SExpression> node =
          SExpression::createList(list.first().toString());
      for (int i = 1; i < list.count(); ++i) {
        node->appendChild(parseSExpr(list.at(i), argName, depth + 1));
      }
      return node;
    }
  }
  throw RpcInvalidArgs(
      QString("Invalid S-expression in argument '%1' (expected an array with "
              "a name as first item, followed by arrays or strings).")
          .arg(argName));
}

static std::optional<qint64> getInt(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::LongLong) return v.toLongLong();
  return std::nullopt;
}

static std::optional<QString> getString(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QString) return v.toString();
  return std::nullopt;
}

static LibraryElementType getLibraryElementType(LibraryBaseElement& element) {
  if (dynamic_cast<Symbol*>(&element)) return LibraryElementType::Symbol;
  if (dynamic_cast<Package*>(&element)) return LibraryElementType::Package;
  if (dynamic_cast<Component*>(&element)) return LibraryElementType::Component;
  if (dynamic_cast<Device*>(&element)) return LibraryElementType::Device;
  throw RpcInternalError();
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
      element.getUuid().toStr());
}

template <typename TTab, typename T>
static bool isCurrentTab(T& obj) noexcept {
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

std::optional<QString> RpcArgTraits<QString>::tryFromVariant(
    const QVariant& v) noexcept {
  return getString(v);
}

std::optional<bool> RpcArgTraits<bool>::tryFromVariant(
    const QVariant& v) noexcept {
  if (v.userType() == QMetaType::Bool) return v.toBool();
  return std::nullopt;
}

std::optional<qint64> RpcArgTraits<qint64>::tryFromVariant(
    const QVariant& v) noexcept {
  return getInt(v);
}

std::optional<QByteArray> RpcArgTraits<QByteArray>::tryFromVariant(
    const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QByteArray) return v.toByteArray();
  return std::nullopt;
}

std::optional<QColor> RpcArgTraits<QColor>::tryFromVariant(
    const QVariant& v) noexcept {
  const QColor color(getString(v).value_or(QString()));
  if (color.isValid()) return color;
  return std::nullopt;
}

std::optional<QVariantMap> RpcArgTraits<QVariantMap>::tryFromVariant(
    const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QVariantMap) return v.toMap();
  return std::nullopt;
}

std::optional<Uuid> RpcArgTraits<Uuid>::tryFromVariant(
    const QVariant& v) noexcept {
  return Uuid::tryFromString(getString(v).value_or(QString()));
}

std::optional<Version> RpcArgTraits<Version>::tryFromVariant(
    const QVariant& v) noexcept {
  return Version::tryFromString(getString(v).value_or(QString()));
}

std::optional<Length> RpcArgTraits<Length>::tryFromVariant(
    const QVariant& v) noexcept {
  if (auto value = getInt(v)) return Length(*value);
  return std::nullopt;
}

std::optional<Angle> RpcArgTraits<Angle>::tryFromVariant(
    const QVariant& v) noexcept {
  if (auto value = getInt(v)) {
    if ((*value >= std::numeric_limits<qint32>::min()) &&
        (*value <= std::numeric_limits<qint32>::max())) {
      return Angle(static_cast<qint32>(*value));
    }
  }
  return std::nullopt;
}

std::optional<Point> RpcArgTraits<Point>::tryFromVariant(
    const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QVariantList) {
    const QVariantList list = v.toList();
    if (list.count() == 2) {
      const auto x = getInt(list.at(0));
      const auto y = getInt(list.at(1));
      if (x && y) return Point(Length(*x), Length(*y));
    }
  }
  return std::nullopt;
}

std::optional<ElementName> RpcArgTraits<ElementName>::tryFromVariant(
    const QVariant& v) noexcept {
  return parseElementName(getString(v).value_or(QString()));
}

std::optional<FileProofName> RpcArgTraits<FileProofName>::tryFromVariant(
    const QVariant& v) noexcept {
  return parseFileProofName(getString(v).value_or(QString()));
}

/// A list of maps with `name`, `type`, `value` and `unit`.
std::optional<AttributeList> RpcArgTraits<AttributeList>::tryFromVariant(
    const QVariant& v) noexcept {
  if (v.userType() != QMetaType::QVariantList) return std::nullopt;
  try {
    AttributeList list;
    for (const QVariant& item : v.toList()) {
      const QVariantMap map = item.toMap();
      const ::librepcb::AttributeType& type =
          ::librepcb::AttributeType::fromString(
              map.value("type").toString());  // throws
      list.append(std::make_shared<Attribute>(
          AttributeKey(map.value("name").toString()),  // can throw
          type, map.value("value").toString(),
          type.getUnitFromString(map.value("unit").toString())));  // throws
    }
    return list;
  } catch (const Exception&) {
    return std::nullopt;
  }
}

std::unique_ptr<SExpression> getOptionalSExprArg(const RpcRequest& request,
                                                 const QString& argName) {
  const auto& args = request.getArgs();
  const auto it = args.constFind(argName);
  if (it == args.constEnd()) {
    return nullptr;
  }
  return parseSExpr(*it, argName);
}

std::vector<std::unique_ptr<SExpression>> getSExprListArg(
    const RpcRequest& request, const QString& argName) {
  std::vector<std::unique_ptr<SExpression>> result;
  const auto& args = request.getArgs();
  const auto it = args.constFind(argName);
  if (it == args.constEnd()) {
    return result;
  }
  if (it->userType() != QMetaType::QVariantList) {
    throw RpcInvalidArgs(
        QString("Invalid value for argument '%1' (expected array).")
            .arg(argName));
  }
  for (const QVariant& item : it->toList()) {
    result.push_back(parseSExpr(item, argName));
  }
  return result;
}

Uuid getSExprUuid(const SExpression& node) {
  return deserialize<Uuid>(node.getChild("@0"));  // can throw
}

FilePath parseFilePath(const QString& path, const FilePath& base) {
  FilePath fp = FilePath(path);
  if ((!fp.isValid()) && base.isValid()) {
    fp = base.getPathTo(path);
  }
  if (fp.isValid() && (fp != base)) {
    return fp;
  }
  throw RpcInvalidArgs(
      QString("The value '%1' is not a valid file path.").arg(path));
}

FilePath parseLibraryPath(const QString& path, const FilePath& librariesDir) {
  const FilePath fp = parseFilePath(path, librariesDir);
  if (!fp.isLocatedInDir(librariesDir)) {
    throw RpcInvalidArgs(
        QString("The path '%1' is not located in the libraries directory.")
            .arg(path));
  }
  return fp;
}

/*******************************************************************************
 *  Value Conversion
 ******************************************************************************/

QVariant toPrivacyPath(const FilePath& fp, const FilePath& base) noexcept {
  if (fp.isValid() && base.isValid() && fp.isLocatedInDir(base)) {
    return fp.toRelative(base);
  } else {
    return fp.toStr();
  }
}

QVariant toVariant(const QStringList& list) noexcept {
  return QVariant(list).value<QVariantList>();
}

QVariant toVariant(const QList<QByteArray>& list) noexcept {
  return toVariant(list, [](const QByteArray& item) { return item; });
}

QVariant toVariant(const Uuid& obj) noexcept {
  return obj.toStr();
}

QVariant toVariant(const FilePath& obj) noexcept {
  return obj.isValid() ? obj.toStr() : QVariant();
}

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

QVariant toVariant(const Attribute& obj) {
  return QVariantMap{
      {"name", *obj.getKey()},
      {"type", obj.getType().getName()},
      {"value", obj.getValue()},
      {"unit", obj.getUnit() ? obj.getUnit()->getName() : QVariant()},
  };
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

QVariant toVariant(const std::unique_ptr<SExpression>& node) {
  return node ? toVariant(*node) : QVariant();
}

/*******************************************************************************
 *  Item Editing
 ******************************************************************************/

EditArgs getEditArgs(const RpcRequest& request) {
  EditArgs args;
  args.add = getSExprListArg(request, "add");
  args.update = getSExprListArg(request, "update");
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
      {"path", toPrivacyPath(getLibraryElementPath(tab), libsPath)},
      {"library", toPrivacyPath(tab.getEditor().getFilePath(), libsPath)},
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
      parseLibraryPath(getArg<QString>(request, "library"),
                       ctx.app.getWorkspace().getLibrariesPath());
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Write, libDir);
  LibraryEditor& editor = openLibraryEditor(ctx.app, libDir);  // can throw
  if (!editor.isWritable()) {
    throw RpcUnexpectedState("The library is read-only.");
  }
  return editor;
}

void addTab(GuiApplication& app, std::shared_ptr<WindowTab> tab) {
  auto window = app.getCurrentWindow();
  if (!window) {
    throw RpcUnexpectedState("No application window available.");
  }
  window->addTab(tab);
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
      {"current", isCurrentTab<SchematicTab>(obj)},
  };
}

QVariantMap boardEditorSummary(BoardEditor& obj,
                               RpcObjectRegistry& registry) noexcept {
  const Board& board = obj.getBoard();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(board.getUuid())},
      {"name", *board.getName()},
      {"current", isCurrentTab<Board2dTab>(obj)},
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
