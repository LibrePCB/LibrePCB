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

#ifndef LIBREPCB_EDITOR_SCHEMATICEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_SCHEMATICEDITORUNSTABLERPC_H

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
 *  Class SchematicEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~SchematicEditor RPC API
 *
 * A schematic sheet of an open project. The handles are obtained from
 * `~ProjectEditor.get`. A handle becomes invalid when the schematic is removed
 * or the project is closed. All modifications are done on the project's undo
 * stack.
 */
class SchematicEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(SchematicEditorUnstableRpc)

public:
  // Constructors / Destructor
  SchematicEditorUnstableRpc() = delete;

  /**
   * @brief Create a new schematic sheet, adding it to the project.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get the content of a schematic.
   */
  static void get(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Remove the schematic sheet from the project, including all its
   *        content. Components whose last symbol is removed are removed from
   *        the circuit as well.
   */
  static void remove(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add, update and remove items of the schematic, as one undo command
   *        (see "Item editing" in the API conventions). The items are exactly
   *        as within the `schematic.lp` file (see `get`). Supported
   *        S-expression types for `add`: `netsegment`, `polygon` and `text`.
   *        For `update`: `polygon` and `text` (net segments can not be updated
   *        in place: to modify one, add the new one with a new UUID and remove
   *        the old one in the same call; the new one must connect all pins of
   *        the old one, and these pins keep their net and their board traces).
   *        Net segments: Each segment belongs to one existing net (see
   *        `~Net.add`), and contains junctions, lines and labels. Line ends
   *        refer to a junction of the same segment or to a symbol pin (`(symbol
   *        <symbol-uuid>) (pin <lib-pin-uuid>)`), which allows to draw any kind
   *        of wire, from pin to pin or between many pins. Pins which are not
   *        connected to any net yet are connected to the net of the segment
   *        automatically. Pins which are connected to another net cause an
   *        error (use `~Net.merge` first). All lines at a pin must be in the
   *        same segment: existing segments (of the same net) with lines at pins
   *        of a new segment are merged into the new segment, so wires, labels
   *        or supply symbols can be added to already wired pins. All lines of a
   *        segment must be connected to each other (this is not checked).
   *        `remove` accepts UUIDs of symbols (the symbol and the wires attached
   *        to its pins are removed; the component is removed when its last
   *        symbol is removed), net segments, lines, labels and junctions within
   *        net segments (remaining wires are split into separate net segments
   *        automatically), polygons and texts. Pins which lose their last wire
   *        are disconnected from their net, which also removes the board traces
   *        attached to the corresponding pads. All net segments modified by
   *        this call are cleaned up like the wire tool does (merge redundant
   *        junctions and collinear lines, remove zero-length lines, split lines
   *        at junctions on their path). This may change or remove junctions and
   *        lines passed in `add`. The UUIDs of new items (incl. junctions,
   *        lines and labels of net segments) must be unique within the
   *        schematic.
   */
  static void edit(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Show the schematic to the user: open it in a tab of the current
   *        window (if not open yet) and switch to that tab. Useful to let the
   *        user watch the modifications done through the API live.
   */
  static void show(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
