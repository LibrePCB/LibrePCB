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

// GENERATED FILE! DO NOT MODIFY!
// Run `uv run --directory rpc gen.py` to re-generate.

#ifndef LIBREPCB_EDITOR_COMPONENTEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_COMPONENTEDITORUNSTABLERPC_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <QtCore>

/*******************************************************************************
 *  Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {

class RpcRequest;
struct RpcContext;

namespace rpc {

/*******************************************************************************
 *  Class ComponentEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~ComponentEditor RPC API
 *
 * Create and modify components. The handle is a `~LibraryElementEditor` handle
 * of a component editor. Use `~LibraryElementEditor` for opening, reading,
 * saving and closing.
 */
class ComponentEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(ComponentEditorUnstableRpc)

public:
  // Constructors / Destructor
  ComponentEditorUnstableRpc() = delete;

  /**
   * @brief Create a new component and open it in an editor tab. The component
   *        is empty and not saved yet (it will be saved to the given library by
   *        `~LibraryElementEditor.save`). Permissions: `library:write` for the
   *        target library.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set the metadata and properties of the component. Only the passed
   *        properties are modified.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add, update and remove items of the component, as one undo command
   *        (see "Item editing" in the API conventions). The items are exactly
   *        as within the `component.lp` file (see `~LibraryElementEditor.get`).
   *        Without `variant`, the items are component-level items: `signal` and
   *        `variant` (symbol variants, including their gates; updating a
   *        variant replaces all its gates). With `variant`, the items are
   *        `gate` items of that symbol variant (each with its symbol UUID,
   *        placement, suffix and the mapping of all symbol pins to component
   *        signals). Gates of multi-gate components need distinct suffixes
   *        (e.g. "A", "B"). Note that updating an item keeps its UUID; signal
   *        UUIDs are referenced by devices and projects, so prefer updating
   *        signals over replacing them.
   */
  static void edit(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
