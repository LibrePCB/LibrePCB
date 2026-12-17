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

#ifndef LIBREPCB_EDITOR_GRAPHICSEXPORTUNSTABLERPC_H
#define LIBREPCB_EDITOR_GRAPHICSEXPORTUNSTABLERPC_H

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
 *  Class GraphicsExportUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~GraphicsExport RPC API
 *
 * Provides access to 2D renderings of schematics, boards and library elements,
 * e.g. to review a design visually. The handle determines what is rendered: a
 * `~SchematicEditor` handle renders the schematic sheet, a `~BoardEditor`
 * handle the board, and a `~LibraryElementEditor` handle a symbol or a package
 * footprint (other library element types are not supported).
 */
class GraphicsExportUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(GraphicsExportUnstableRpc)

public:
  // Constructors / Destructor
  GraphicsExportUnstableRpc() = delete;

  /**
   * @brief Get all layers (color roles) which can be rendered for the given
   *        object, with their default colors, in their default paint order
   *        (top-most first). Permissions: `project:read` resp. `library:read`
   *        for the project or library of the object.
   */
  static void get_layers(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Render a schematic sheet, a board, a symbol or a package footprint
   *        into image files (or a PDF), returned as binary blobs (to write
   *        files into the project, use `~OutputJobs`). Rendering errors which
   *        allow a partial rendering are streamed in a notification (`errors`);
   *        if nothing can be rendered, an RPC error is returned instead.
   *        Permissions: `project:read` resp. `library:read` for the project or
   *        library of the object.
   */
  static void run(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
