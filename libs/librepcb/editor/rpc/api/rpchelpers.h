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

#ifndef LIBREPCB_EDITOR_RPCHELPERS_H
#define LIBREPCB_EDITOR_RPCHELPERS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../../cmd/cmdlistelementinsert.h"
#include "../../cmd/cmdlistelementremove.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpctypes.h"

#include <librepcb/core/attribute/attribute.h>
#include <librepcb/core/serialization/serializableobjectlist.h>
#include <librepcb/core/serialization/sexpression.h>
#include <librepcb/core/types/angle.h>
#include <librepcb/core/types/elementname.h>
#include <librepcb/core/types/fileproofname.h>
#include <librepcb/core/types/point.h>
#include <librepcb/core/types/uuid.h>
#include <librepcb/core/types/version.h>
#include <type_traits>

#include <QColor>
#include <QtCore>

#include <memory>
#include <optional>
#include <vector>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class ComponentAssemblyOption;
class ComponentInstance;
class LibraryBaseElement;
class Path;
class Project;

namespace editor {

class BoardEditor;
class CmdLibraryElementEdit;
class LibraryEditor;
class LibraryEditorTab;
class ProjectEditor;
class SchematicEditor;
class WindowTab;

namespace rpc {

/*******************************************************************************
 *  Argument Parsing
 ******************************************************************************/

/**
 * @brief How to read an argument of type T from a request
 *
 * Specialized for every supported argument type (see the API
 * specification). Arguments of any other type fail to compile.
 */
template <typename T>
struct RpcArgTraits;

template <>
struct RpcArgTraits<QString> {
  static constexpr const char* NAME = "string";
  static std::optional<QString> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<bool> {
  static constexpr const char* NAME = "bool";
  static std::optional<bool> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<qint64> {
  static constexpr const char* NAME = "int";
  static std::optional<qint64> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QByteArray> {
  static constexpr const char* NAME = "binary";
  static std::optional<QByteArray> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QColor> {
  static constexpr const char* NAME = "color";
  static std::optional<QColor> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QVariantMap> {
  static constexpr const char* NAME = "map";
  static std::optional<QVariantMap> tryFromVariant(const QVariant& v) noexcept;
};

/// A UUID, as its canonical 36-character string.
template <>
struct RpcArgTraits<Uuid> {
  static constexpr const char* NAME = "UUID";
  static std::optional<Uuid> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<Version> {
  static constexpr const char* NAME = "version";
  static std::optional<Version> tryFromVariant(const QVariant& v) noexcept;
};

/// A length in nanometers.
template <>
struct RpcArgTraits<Length> {
  static constexpr const char* NAME = "Length";
  static std::optional<Length> tryFromVariant(const QVariant& v) noexcept;
};

/// An angle in microdegrees.
template <>
struct RpcArgTraits<Angle> {
  static constexpr const char* NAME = "Angle";
  static std::optional<Angle> tryFromVariant(const QVariant& v) noexcept;
};

/// A point as array `[<x>, <y>]` in nanometers.
template <>
struct RpcArgTraits<Point> {
  static constexpr const char* NAME = "Point";
  static std::optional<Point> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<ElementName> {
  static constexpr const char* NAME = "ElementName";
  static std::optional<ElementName> tryFromVariant(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<FileProofName> {
  static constexpr const char* NAME = "FileProofName";
  static std::optional<FileProofName> tryFromVariant(
      const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<AttributeList> {
  static constexpr const char* NAME = "AttributeList";
  static std::optional<AttributeList> tryFromVariant(
      const QVariant& v) noexcept;
};

/// Any enum type — delegates to the generated RpcEnumTraits.
template <typename T>
  requires std::is_enum_v<T>
struct RpcArgTraits<T> {
  static constexpr const char* NAME = RpcEnumTraits<T>::NAME;
  static std::optional<T> tryFromVariant(const QVariant& v) noexcept {
    if (v.userType() == QMetaType::QString) {
      return fromString<T>(v.toString());
    }
    return std::nullopt;
  }
};

/// A list of any supported type.
template <typename T>
struct RpcArgTraits<QList<T>> {
  static constexpr const char* NAME = "array";
  static std::optional<QList<T>> tryFromVariant(const QVariant& v) noexcept {
    if (v.userType() != QMetaType::QVariantList) return std::nullopt;
    QList<T> result;
    for (const auto& item : v.toList()) {
      if (auto converted = RpcArgTraits<T>::tryFromVariant(item)) {
        result.append(*converted);
      } else {
        return std::nullopt;
      }
    }
    return result;
  }
};

/// A set of any supported type (duplicates are not allowed).
template <typename T>
struct RpcArgTraits<QSet<T>> {
  static constexpr const char* NAME = "array";
  static std::optional<QSet<T>> tryFromVariant(const QVariant& v) noexcept {
    if (auto list = RpcArgTraits<QList<T>>::tryFromVariant(v)) {
      const QSet<T> set(list->begin(), list->end());
      if (set.count() == list->count()) {
        return set;
      }
    }
    return std::nullopt;
  }
};

/// Read an optional argument, returning std::nullopt if it is not
/// provided at all. If it is provided but has an invalid value, an
/// InvalidArgs error is thrown.
template <typename T>
std::optional<T> getOptionalArg(const RpcRequest& request,
                                const QString& argName) {
  const auto& args = request.getArgs();
  const auto it = args.constFind(argName);
  if (it == args.constEnd()) {
    return std::nullopt;
  }
  if (auto converted = RpcArgTraits<T>::tryFromVariant(*it)) {
    return *converted;
  }
  if constexpr (std::is_enum_v<T>) {
    throw RpcInvalidArgs(
        QString("Unknown value '%1' for argument '%2' of enum %3. "
                "Supported values are [%4].")
            .arg(it->toString(), argName, RpcEnumTraits<T>::NAME,
                 RpcEnumTraits<T>::mapFromString().keys().join(", ")));
  } else {
    throw RpcInvalidArgs(
        QString("Invalid value '%1' for argument '%2' (expected %3).")
            .arg(it->toString(), argName, RpcArgTraits<T>::NAME));
  }
}

/// Read a mandatory argument. If it is not provided, an InvalidArgs error
/// is thrown. If it is provided but has an invalid value (e.g. nil, or a
/// wrong type), an InvalidArgs error is thrown as well.
template <typename T>
T getArg(const RpcRequest& request, const QString& argName) {
  if (auto value = getOptionalArg<T>(request, argName)) {
    return *value;
  }
  throw RpcInvalidArgs(QString("Missing value for argument '%1' (expected %2).")
                           .arg(argName, RpcArgTraits<T>::NAME));
}

/// Read an optional `SExpr` argument (nullptr if not provided).
std::unique_ptr<SExpression> getOptionalSExprArg(const RpcRequest& request,
                                                 const QString& argName);

/// Read an optional array of `SExpr` (empty if not provided).
std::vector<std::unique_ptr<SExpression>> getSExprListArg(
    const RpcRequest& request, const QString& argName);

/// Get the UUID of an S-expression item (its first child).
Uuid getSExprUuid(const SExpression& node);

/// Parse a file path argument, either absolute or relative to `base`.
FilePath parseFilePath(const QString& path, const FilePath& base);

/// Parse a file path argument which is relative to the workspace libraries
/// directory (absolute paths are accepted too, but they must be located
/// within the libraries directory as well).
FilePath parseLibraryPath(const QString& path, const FilePath& librariesDir);

/*******************************************************************************
 *  Value Conversion
 ******************************************************************************/

/// A path relative to `base` if located within it, otherwise absolute.
QVariant toPrivacyPath(const FilePath& fp, const FilePath& base) noexcept;

/// Convert a string list into the protocol's list-of-strings
/// representation (QStringList is not part of the protocol's value
/// domain, see the RPC API specification).
QVariant toVariant(const QStringList& list) noexcept;
QVariant toVariant(const QList<QByteArray>& list) noexcept;

/// UUIDs are transferred as their canonical 36-character string form.
QVariant toVariant(const Uuid& obj) noexcept;
QVariant toVariant(const FilePath& obj) noexcept;
QVariant toVariant(const Length& obj) noexcept;
QVariant toVariant(const Point& obj) noexcept;
QVariant toVariant(const Angle& obj) noexcept;
QVariant toVariant(const Path& obj) noexcept;
QVariant toVariant(const Attribute& obj);

/// Convert an S-expression into the protocol's `SExpr` representation: A
/// list node becomes an array with the name as first item, followed by its
/// children. Tokens and strings both become strings, line breaks are dropped.
QVariant toVariant(const SExpression& node);
QVariant toVariant(const std::unique_ptr<SExpression>& node);

/// Convert any enum of the specification into its wire string.
template <typename T>
  requires std::is_enum_v<T>
QVariant toVariant(T value) noexcept {
  return toString(value);
}

/// Convert a list with a conversion function for its items.
template <typename T, typename F>
QVariantList toVariant(const T& list, F convertItem) {
  QVariantList result;
  for (const auto& obj : list) {
    result.append(convertItem(obj));
  }
  return result;
}

/*******************************************************************************
 *  Item Editing
 ******************************************************************************/

/// The arguments of the `edit` methods.
struct EditArgs {
  std::vector<std::unique_ptr<SExpression>> add;
  std::vector<std::unique_ptr<SExpression>> update;
  QList<Uuid> remove;

  bool isEmpty() const noexcept {
    return add.empty() && update.empty() && remove.isEmpty();
  }
};

EditArgs getEditArgs(const RpcRequest& request);
[[noreturn]] void throwUnsupportedItem(const SExpression& node);
[[noreturn]] void throwUnknownItem(const Uuid& uuid);

/// Apply edit arguments with the given functions. `add` throws on
/// unsupported items, `update` and `remove` return false if the item
/// was not found.
template <typename FAdd, typename FUpdate, typename FRemove>
void applyEditArgs(const EditArgs& args, FAdd add, FUpdate update,
                   FRemove remove) {
  for (const auto& node : args.add) {
    add(*node);  // can throw
  }
  for (const auto& node : args.update) {
    if (!update(*node)) {  // can throw
      throwUnknownItem(getSExprUuid(*node));
    }
  }
  for (const Uuid& uuid : args.remove) {
    if (!remove(uuid)) {  // can throw
      throwUnknownItem(uuid);
    }
  }
}

/// Add a new item, parsed from an S-expression, to a list.
template <typename T, typename P, typename... E>
void addListItem(UndoStackTransaction& transaction,
                 SerializableObjectList<T, P, E...>& list,
                 const SExpression& node) {
  auto obj = std::make_shared<T>(node);  // can throw
  if (list.contains(obj->getUuid())) {
    throw RpcInvalidArgs(
        QString("The item '%1' exists already.").arg(obj->getUuid().toStr()));
  }
  transaction.append(new CmdListElementInsert<T, P, E...>(list, obj));
}

/// Replace an existing item of a list in place by an item parsed from an
/// S-expression with the same UUID. Returns false if the list does not
/// contain an item with that UUID.
template <typename T, typename P, typename... E>
bool updateListItem(UndoStackTransaction& transaction,
                    SerializableObjectList<T, P, E...>& list,
                    const SExpression& node) {
  auto obj = std::make_shared<T>(node);  // can throw
  const int index = list.indexOf(obj->getUuid());
  if (index < 0) {
    return false;
  }
  transaction.append(
      new CmdListElementRemove<T, P, E...>(list, list.at(index).get()));
  transaction.append(new CmdListElementInsert<T, P, E...>(list, obj, index));
  return true;
}

/// Remove an item from a list. Returns false if the list does not contain
/// an item with that UUID.
template <typename T, typename P, typename... E>
bool removeListItem(UndoStackTransaction& transaction,
                    SerializableObjectList<T, P, E...>& list,
                    const Uuid& uuid) {
  if (std::shared_ptr<T> obj = list.find(uuid)) {
    transaction.append(new CmdListElementRemove<T, P, E...>(list, obj.get()));
    return true;
  }
  return false;
}

/// Replace all items of a list by the given items.
template <typename T, typename P, typename... E>
void replaceListItems(UndoStackTransaction& transaction,
                      SerializableObjectList<T, P, E...>& list,
                      const QVector<std::shared_ptr<T>>& items) {
  while (list.count() > 0) {
    transaction.append(new CmdListElementRemove<T, P, E...>(
        list, list.at(list.count() - 1).get()));
  }
  for (const auto& item : items) {
    transaction.append(new CmdListElementInsert<T, P, E...>(list, item));
  }
}

/*******************************************************************************
 *  Permissions
 ******************************************************************************/

// The scope and directory of objects, for checking the permissions to access
// them. Add an overload for each new type of object handle.
std::pair<RpcScope, FilePath> getPermissionTarget(ProjectEditor& obj);
std::pair<RpcScope, FilePath> getPermissionTarget(SchematicEditor& obj);
std::pair<RpcScope, FilePath> getPermissionTarget(BoardEditor& obj);
std::pair<RpcScope, FilePath> getPermissionTarget(LibraryEditorTab& obj);

/**
 * @brief Require a permission level for the project or library of an object
 *
 * @throws ::librepcb::editor::RpcError If the permission is denied.
 * @throws ::librepcb::editor::RpcAccessControl::Deferred If the user is
 *         asked for the permission (the handler is executed again later).
 */
template <typename T>
T& requireObject(RpcContext& ctx, RpcRequest& request, T& obj, RpcLevel level) {
  const auto [scope, dir] = getPermissionTarget(obj);
  ctx.perms.require(request, scope, level, dir);
  return obj;
}

/**
 * @brief Get the object of a handle argument, after checking the permission
 *        level for its project or library
 *
 * @see #requireObject()
 */
template <typename T>
T& getObject(RpcContext& ctx, RpcRequest& request, RpcLevel level,
             const QString& arg = "obj") {
  return requireObject(ctx, request, ctx.registry.getAs<T>(request.getArg(arg)),
                       level);
}

/*******************************************************************************
 *  Library Element Editors
 ******************************************************************************/

/// Get the library element editor tab referenced by a handle, or nullptr if
/// the handle does not refer to a (supported) library element editor.
LibraryEditorTab* tryGetLibraryElementTab(RpcObjectRegistry& registry,
                                          const QVariant& handle) noexcept;

/// Get the library element editor tab referenced by a handle.
LibraryEditorTab& getLibraryElementTab(RpcObjectRegistry& registry,
                                       const QVariant& handle);

/// Get the edited library element of a library element editor tab.
LibraryBaseElement& getLibraryElement(LibraryEditorTab& tab);

QVariantMap libraryElementEditorSummary(GuiApplication& app,
                                        RpcObjectRegistry& registry,
                                        LibraryEditorTab& tab);

/// Throw an error if the library element of an editor must not be modified.
void checkWritable(LibraryEditorTab& tab);

/// Get the (opened) library editor of a library directory, opening it if
/// needed.
LibraryEditor& openLibraryEditor(GuiApplication& app, const FilePath& libDir);

/// Get the writable library editor of the `library` argument of the
/// `create` methods (opening it if needed), after checking the permission
/// to modify it.
LibraryEditor& getTargetLibraryEditor(RpcContext& ctx, RpcRequest& request);

/// Add a tab to the current window.
void addTab(GuiApplication& app, std::shared_ptr<WindowTab> tab);

/// Open a library element in a new editor tab (of the current window).
template <typename TTab, typename TElement>
TTab& addLibraryElementTab(GuiApplication& app, LibraryEditor& editor,
                           std::unique_ptr<TElement> element) {
  // Note: The mode "Open" skips the wizard mode also for new elements (new
  // elements are detected by their directory, not by the mode).
  auto tab =
      std::make_shared<TTab>(editor, std::move(element), TTab::Mode::Open);
  addTab(app, tab);  // can throw
  return *tab;
}

/// Apply the common metadata arguments of the `set` methods.
void setLibraryElementMetadata(CmdLibraryElementEdit& cmd,
                               const RpcRequest& request);

/*******************************************************************************
 *  Project Editors
 ******************************************************************************/

QVariantMap schematicEditorSummary(SchematicEditor& obj,
                                   RpcObjectRegistry& registry) noexcept;
QVariantMap boardEditorSummary(BoardEditor& obj,
                               RpcObjectRegistry& registry) noexcept;

/// Get a component instance by the UUID of an argument.
ComponentInstance& getComponentInstanceArg(Project& project,
                                           const RpcRequest& request,
                                           const QString& argName);

/// Build the assembly option for a library device and an optional `Part`
/// argument (a map with `mpn` and `manufacturer`).
std::shared_ptr<ComponentAssemblyOption> buildAssemblyOption(
    GuiApplication& app, Project& project, const Uuid& deviceUuid,
    const std::optional<QVariantMap>& part);

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
