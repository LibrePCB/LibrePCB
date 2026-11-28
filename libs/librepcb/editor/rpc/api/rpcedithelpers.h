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

#ifndef LIBREPCB_EDITOR_RPCEDITHELPERS_H
#define LIBREPCB_EDITOR_RPCEDITHELPERS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../../cmd/cmdlistelementinsert.h"
#include "../../cmd/cmdlistelementremove.h"
#include "../../undostack.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/serialization/serializableobjectlist.h>
#include <librepcb/core/serialization/sexpression.h>

#include <QtCore>

#include <memory>
#include <vector>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Edit Arguments
 ******************************************************************************/

/**
 * @brief The arguments of the `edit` methods (see "Item editing" in the API
 *        specification)
 */
struct EditArgs {
  std::vector<std::unique_ptr<SExpression>> add;
  std::vector<std::unique_ptr<SExpression>> update;
  QList<Uuid> remove;

  bool isEmpty() const noexcept {
    return add.empty() && update.empty() && remove.isEmpty();
  }
};

inline EditArgs getEditArgs(const RpcRequest& request) {
  EditArgs args;
  args.add = getSExprListArg(request, "add");
  args.update = getSExprListArg(request, "update");
  args.remove =
      getOptionalArg<QList<Uuid>>(request, "remove").value_or(QList<Uuid>());
  return args;
}

[[noreturn]] inline void throwUnsupportedItem(const SExpression& node) {
  throw RpcInvalidArgs(QString("Unsupported item type '%1' in this context.")
                           .arg(node.getName()));
}

[[noreturn]] inline void throwUnknownItem(const Uuid& uuid) {
  throw RpcInvalidArgs(
      QString("Item '%1' does not exist in this context.").arg(uuid.toStr()));
}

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

/*******************************************************************************
 *  List Editing
 ******************************************************************************/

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
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
