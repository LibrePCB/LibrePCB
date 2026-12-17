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

#ifndef LIBREPCB_EDITOR_SYMBOLEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_SYMBOLEDITORUNSTABLERPC_H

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
 *  Class SymbolEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~SymbolEditor RPC API
 *
 * Create and modify symbols. The handle is a `~LibraryElementEditor` handle of
 * a symbol editor. Use `~LibraryElementEditor` for opening, reading, saving and
 * closing.
 */
class SymbolEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(SymbolEditorUnstableRpc)

public:
  // Constructors / Destructor
  SymbolEditorUnstableRpc() = delete;

  /**
   * @brief Create a new symbol and open it in an editor tab. The symbol is
   *        empty and not saved yet (it will be saved to the given library by
   *        `~LibraryElementEditor.save`). Permissions: `library:write` for the
   *        target library.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set the metadata of the symbol. Only the passed properties are
   *        modified.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add, update and remove items of the symbol, as one undo command (see
   *        "Item editing" in the API conventions). Supported S-expression
   *        types: `pin`, `polygon`, `circle` and `text` (exactly as within the
   *        `symbol.lp` file, see `~LibraryElementEditor.get`). Note that
   *        updating an item keeps its UUID; pin UUIDs are referenced by
   *        components, so prefer updating pins over replacing them.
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
