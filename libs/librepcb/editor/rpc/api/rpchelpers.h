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

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class Attribute;
class BoardHoleData;
class BoardPolygonData;
class BoardStrokeTextData;
class BoardZoneData;
class Circle;
class ComponentAssemblyOption;
class ComponentInstance;
class Footprint;
class FootprintPad;
class Hole;
class LibraryBaseElement;
class Path;
class Polygon;
class Project;
class SI_NetLabel;
class SI_NetLine;
class SI_NetPoint;
class SI_Polygon;
class SI_Symbol;
class SI_Text;
class Schematic;
class StrokeText;
class Text;
class Zone;

namespace editor {

class BoardEditor;
class CmdLibraryElementEdit;
class CmdRemoveSchematicItems;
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
 * @brief Helper to read an argument of type T from an RPC request
 *
 * Specialized for every supported RPC argument type.
 */
template <typename T>
struct RpcArgTraits;

template <>
struct RpcArgTraits<bool> {
  static constexpr const char* NAME = "bool";
  static std::optional<bool> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<uint32_t> {
  static constexpr const char* NAME = "uint";
  static std::optional<uint32_t> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QString> {
  static constexpr const char* NAME = "string";
  static std::optional<QString> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QColor> {
  static constexpr const char* NAME = "color";
  static std::optional<QColor> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<Length> {
  static constexpr const char* NAME = "length";
  static std::optional<Length> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<Point> {
  static constexpr const char* NAME = "point";
  static std::optional<Point> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<Angle> {
  static constexpr const char* NAME = "angle";
  static std::optional<Angle> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<Uuid> {
  static constexpr const char* NAME = "uuid";
  static std::optional<Uuid> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<Version> {
  static constexpr const char* NAME = "version";
  static std::optional<Version> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<ElementName> {
  static constexpr const char* NAME = "name";
  static std::optional<ElementName> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<FileProofName> {
  static constexpr const char* NAME = "filename";
  static std::optional<FileProofName> parse(const QVariant& v) noexcept;
};

/// @note Temporary hack until we have a proper RPC API for this.
template <>
struct RpcArgTraits<SExpression> {
  static constexpr const char* NAME = "sexpr";
  static std::optional<SExpression> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QVariantList> {
  static constexpr const char* NAME = "array";
  static std::optional<QVariantList> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QVariantMap> {
  static constexpr const char* NAME = "map";
  static std::optional<QVariantMap> parse(const QVariant& v) noexcept;
};

template <typename T>
  requires std::is_enum_v<T>
struct RpcArgTraits<T> {
  static constexpr const char* NAME = RpcEnumTraits<T>::NAME;
  static std::optional<T> parse(const QVariant& v) noexcept {
    if (v.userType() == QMetaType::QString) {
      return fromString<T>(v.toString());
    }
    return std::nullopt;
  }
};

template <typename T>
struct RpcArgTraits<QList<T>> {
  static constexpr const char* NAME = "array";
  static std::optional<QList<T>> parse(const QVariant& v) noexcept {
    if (v.userType() != QMetaType::QVariantList) return std::nullopt;
    const QVariantList items = v.toList();
    QList<T> result;
    for (const auto& item : items) {
      if (auto converted = RpcArgTraits<T>::parse(item)) {
        result.append(*converted);
      } else {
        return std::nullopt;
      }
    }
    return result;
  }
};

template <typename T>
struct RpcArgTraits<QSet<T>> {
  static constexpr const char* NAME = "array";
  static std::optional<QSet<T>> parse(const QVariant& v) noexcept {
    if (auto list = RpcArgTraits<QList<T>>::parse(v)) {
      const QSet<T> set(list->begin(), list->end());
      if (set.count() == list->count()) {
        return set;
      }
    }
    return std::nullopt;
  }
};

/// @note Temporary hack until we have a proper RPC API for this.
template <typename T, typename P, typename... E>
struct RpcArgTraits<SerializableObjectList<T, P, E...>> {
  static constexpr const char* NAME = "array";
  static std::optional<SerializableObjectList<T, P, E...>> parse(
      const QVariant& v) noexcept {
    if (const auto items = RpcArgTraits<QList<SExpression>>::parse(v)) {
      try {
        SerializableObjectList<T, P, E...> list;
        for (const SExpression& node : *items) {
          if ((!node.isList()) || (node.getName() != P::TAGNAME)) {
            return std::nullopt;
          }
          auto obj = std::make_shared<T>(node);  // can throw
          if constexpr (std::is_same_v<T, Attribute>) {
            if (list.contains(obj->getName())) {
              return std::nullopt;  // Duplicate key.
            }
          }
          list.append(obj);
        }
        return list;
      } catch (const Exception&) {
        return std::nullopt;
      }
    }
    return std::nullopt;
  }
};

/**
 * @brief Read an optional RPC request argument
 *
 * @param request   RPC request object.
 * @param argName   Argument name to read.
 * @return Argument value, or `std::nullopt` if not provided.
 * @throws ::librepcb::editor::rpc::RpcInvalidArgs if the argument is provided,
 *         but contains an invalid value.
 */
template <typename T>
std::optional<T> getOptionalArg(const RpcRequest& request,
                                const QString& argName) {
  const auto& args = request.getArgs();
  const auto it = args.constFind(argName);
  if (it == args.constEnd()) {
    return std::nullopt;
  }
  if (auto converted = RpcArgTraits<T>::parse(*it)) {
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

/**
 * @brief Read a required RPC request argument
 *
 * @param request   RPC request object.
 * @param argName   Argument name to read.
 * @return Argument value.
 * @throws ::librepcb::editor::rpc::RpcInvalidArgs if the argument is not
 *         provided or contains an invalid value.
 */
template <typename T>
T getArg(const RpcRequest& request, const QString& argName) {
  if (auto value = getOptionalArg<T>(request, argName)) {
    return *value;
  }
  throw RpcInvalidArgs(QString("Missing value for argument '%1' (expected %2).")
                           .arg(argName, RpcArgTraits<T>::NAME));
}

/**
 * @brief Parse a file path argument, either absolute or relative to `base`
 *
 * @param path          Provided RPC argument.
 * @param base          Base file path for relative paths.
 * @param allowOutside  If `true`, paths outside of the base directory are
 *                      allowed. Otherwise, an exception is thrown if the
 *                      path is not located within `base`. Note that
 *                      `path==base` is always rejected.
 * @return Absolute file path.
 * @throws ::librepcb::editor::rpc::RpcInvalidArgs if the path is invalid or
 *         not within `base`.
 */
FilePath parseFilePath(const QString& path, const FilePath& base,
                       bool allowOutside);

/*******************************************************************************
 *  Value Conversion
 ******************************************************************************/

QVariant toVariant(const Length& obj) noexcept;
QVariant toVariant(const Point& obj) noexcept;
QVariant toVariant(const Angle& obj) noexcept;
QVariant toVariant(const Path& obj) noexcept;
/// @note Temporary hack until we have a proper RPC API for this.
QVariant toVariant(const SExpression& node);
QVariant toVariant(const QStringList& list) noexcept;
QVariant toVariant(const QList<QByteArray>& list) noexcept;

template <typename T>
  requires std::is_enum_v<T>
QVariant toVariant(T value) noexcept {
  return toString(value);
}

template <typename T, typename F>
QVariantList toVariant(const T& list, F convertItem) {
  QVariantList result;
  for (const auto& obj : list) {
    // Note: Explicit QVariant to append lists as one item (not flattened).
    result.append(QVariant(convertItem(obj)));
  }
  return result;
}

/// @note Temporary hack until we have a proper RPC API for this.
template <typename T, typename P, typename... E>
QVariantList toVariant(const SerializableObjectList<T, P, E...>& list) {
  return toVariant(list, [](const T& obj) {
    auto node = SExpression::createList(P::TAGNAME);
    obj.serialize(*node);  // can throw
    return toVariant(*node);
  });
}

/*******************************************************************************
 *  Item Editing (`edit` methods)
 *
 *  NOTE: Temporary hack until we have a proper RPC API for this.
 ******************************************************************************/

struct EditArgs {
  QList<SExpression> add;
  QList<SExpression> update;
  QList<Uuid> remove;

  bool isEmpty() const noexcept {
    return add.isEmpty() && update.isEmpty() && remove.isEmpty();
  }
};

EditArgs getEditArgs(const RpcRequest& request);
[[noreturn]] void throwUnsupportedItem(const SExpression& node);
[[noreturn]] void throwUnknownItem(const Uuid& uuid);

/// Check that the UUIDs of new (added or updated) items are unique.
///
/// @param args       The edit arguments.
/// @param existing   UUIDs of all existing items, mapped to the UUID of their
///                   top-level item (or to themselves for top-level items).
///                   Removed and updated items (incl. their children) are
///                   ignored.
/// @param childTypes Types of child items of the added or updated items
///                   whose UUIDs must be unique too (e.g. junctions of net
///                   segments).
/// @throws ::librepcb::editor::rpc::RpcInvalidArgs if a UUID is not unique.
void checkUuidsUnique(const EditArgs& args, const QHash<Uuid, Uuid>& existing,
                      const QStringList& childTypes = {});

/// Add the UUIDs of a list of top-level items to a map for
/// #checkUuidsUnique().
template <typename T, typename P, typename... E>
void addUuids(QHash<Uuid, Uuid>& uuids,
              const SerializableObjectList<T, P, E...>& list) {
  for (const T& obj : list) {
    uuids.insert(obj.getUuid(), obj.getUuid());
  }
}

/// Layers allowed for the items of a library element or project document.
enum class LayerScope { Schematic, Board };

// Sanitize and validate items received from a client the same way as the
// GUI tools create them (e.g. clean paths, restrict layers). Throws on
// invalid items. Add an overload for each type of item which needs it.
void sanitizeItem(Polygon& obj, LayerScope scope);
void sanitizeItem(Circle& obj, LayerScope scope);
void sanitizeItem(Text& obj, LayerScope scope);
void sanitizeItem(StrokeText& obj, LayerScope scope);
void sanitizeItem(Zone& obj, LayerScope scope);
void sanitizeItem(Hole& obj, LayerScope scope);
void sanitizeItem(FootprintPad& obj, LayerScope scope);
void sanitizeItem(Footprint& obj, LayerScope scope);
void sanitizeItem(BoardPolygonData& obj);
void sanitizeItem(BoardStrokeTextData& obj);
void sanitizeItem(BoardZoneData& obj);
void sanitizeItem(BoardHoleData& obj);
template <typename T>
void sanitizeItem(T& obj, LayerScope scope) noexcept {
  Q_UNUSED(obj);  // Nothing to sanitize for this type of item.
  Q_UNUSED(scope);
}

/// Apply edit arguments with the given functions. `add` throws on
/// unsupported items, `update` and `remove` return false if the item
/// was not found.
template <typename FnAdd, typename FnUpdate, typename FnRemove>
void applyEditArgs(const EditArgs& args, FnAdd add, FnUpdate update,
                   FnRemove remove) {
  for (const SExpression& node : args.add) {
    add(node);  // can throw
  }
  for (const SExpression& node : args.update) {
    if (!update(node)) {  // can throw
      throwUnknownItem(deserialize<Uuid>(node.getChild("@0")));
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
                 const SExpression& node, LayerScope scope) {
  auto obj = std::make_shared<T>(node);  // can throw
  sanitizeItem(*obj, scope);  // can throw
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
                    const SExpression& node, LayerScope scope) {
  auto obj = std::make_shared<T>(node);  // can throw
  sanitizeItem(*obj, scope);  // can throw
  const std::optional<int> index = list.indexOf(obj->getUuid());
  if (!index) {
    return false;
  }
  transaction.append(
      new CmdListElementRemove<T, P, E...>(list, list.at(*index).get()));
  transaction.append(new CmdListElementInsert<T, P, E...>(list, obj, *index));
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

/**
 * @brief Require the permission to close an object
 *
 * Unsaved changes are only discarded if the `discard` argument is `true`,
 * which requires the given level (by default admin, since the changes might
 * be made by the user and cannot be restored). Otherwise the read level is
 * required.
 *
 * @param ctx           Context.
 * @param request       Request object.
 * @param obj           Object to require the permission for.
 * @param dirty         Whether the object contains unsaved changes.
 * @param discardLevel  The level required to discard unsaved changes.
 *
 * @throws ::librepcb::editor::RpcError If not allowed.
 * @throws ::librepcb::editor::RpcAccessControl::Deferred If the user is
 *         asked for the permission.
 */
template <typename T>
void requireClosePermission(RpcContext& ctx, RpcRequest& request, T& obj,
                            bool dirty,
                            RpcLevel discardLevel = RpcLevel::Admin) {
  const bool discard = getOptionalArg<bool>(request, "discard").value_or(false);
  requireObject(ctx, request, obj,
                (dirty && discard) ? discardLevel : RpcLevel::Read);
  if (dirty && (!discard)) {
    throw RpcUnexpectedState(
        "There are unsaved changes. Save them first, or pass 'discard: true' "
        "to discard them.");
  }
}

/// Throw an error if a command group is active on an undo stack (e.g. a
/// tool is active in the GUI), so the document is in an intermediate state.
void throwIfToolActive(UndoStack& stack);

/*******************************************************************************
 *  Window Management
 ******************************************************************************/

/// Add a tab to the current window.
void addTab(GuiApplication& app, std::shared_ptr<WindowTab> tab);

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

/// Get the edited library element of a library element editor tab, or
/// nullptr if the tab does not edit a (supported) library element.
LibraryBaseElement* tryGetLibraryElement(LibraryEditorTab& tab) noexcept;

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

/// Get a shared pointer to a project editor, e.g. to keep it alive during a
/// nested event loop (the user could close the project in the meantime).
std::shared_ptr<ProjectEditor> getSharedProjectEditor(GuiApplication& app,
                                                      ProjectEditor& editor);

QVariantMap schematicEditorSummary(SchematicEditor& obj,
                                   RpcObjectRegistry& registry) noexcept;
QVariantMap boardEditorSummary(BoardEditor& obj,
                               RpcObjectRegistry& registry) noexcept;

/// Get a component instance by the UUID of an argument.
ComponentInstance& getComponentInstanceArg(Project& project,
                                           const RpcRequest& request,
                                           const QString& argName);

/// Build the assembly option for a library device of a library component
/// and an optional `Part` argument (a map with `mpn` and `manufacturer`).
std::shared_ptr<ComponentAssemblyOption> buildAssemblyOption(
    GuiApplication& app, Project& project, const Uuid& componentUuid,
    const Uuid& deviceUuid, const std::optional<QVariantMap>& part);

/// Schematic items to remove, see #createRemoveSchematicItemsCmd().
struct SchematicItemsToRemove {
  QSet<SI_Symbol*> symbols;
  QSet<SI_NetPoint*> netpoints;
  QSet<SI_NetLine*> netlines;
  QSet<SI_NetLabel*> netlabels;
  QSet<SI_Polygon*> polygons;
  QSet<SI_Text*> texts;
};

/// Create a command to remove schematic items. Attached items are removed
/// with the same rules as when removing selected items in the schematic
/// editor: The net lines of symbol pins and of net points, and net points
/// without any remaining net line.
std::unique_ptr<CmdRemoveSchematicItems> createRemoveSchematicItemsCmd(
    Schematic& schematic, const SchematicItemsToRemove& items);

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
