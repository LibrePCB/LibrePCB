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

#ifndef LIBREPCB_EDITOR_PACKAGEEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_PACKAGEEDITORUNSTABLERPC_H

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
 *  Class PackageEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~PackageEditor RPC API
 *
 * Create and modify packages (with their footprints). The handle is a
 * `~LibraryElementEditor` handle of a package editor. Use
 * `~LibraryElementEditor` for opening, reading, saving and closing.
 */
class PackageEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(PackageEditorUnstableRpc)

public:
  // Constructors / Destructor
  PackageEditorUnstableRpc() = delete;

  /**
   * @brief Create a new package and open it in an editor tab. The package is
   *        empty and not saved yet (it will be saved to the given library by
   *        `~LibraryElementEditor.save`). Permissions: `library:write` for the
   *        target library.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set the metadata and properties of the package. Only the passed
   *        properties are modified.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add, update and remove items of the package, as one undo command
   *        (see "Item editing" in the API conventions). The items are exactly
   *        as within the `package.lp` file (see `~LibraryElementEditor.get`).
   *        Without `footprint`, the items are package-level items: `pad`
   *        (package pads, i.e. the logical pads with their names) and
   *        `footprint` (whole footprints including their children; updating a
   *        footprint replaces all its children, so prefer footprint-level edits
   *        instead). With `footprint`, the items are children of that
   *        footprint: `pad` (footprint pads, i.e. the copper of a package pad),
   *        `polygon`, `circle`, `stroke_text`, `zone` (keep-out zones) and
   *        `hole` (non-plated holes). Note that updating an item keeps its
   *        UUID; package pad UUIDs are referenced by devices, so prefer
   *        updating pads over replacing them.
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
