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

#ifndef LIBREPCB_EDITOR_BOARDEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_BOARDEDITORUNSTABLERPC_H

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
 *  Class BoardEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~BoardEditor RPC API
 *
 * A board of an open project. The handles are obtained from
 * `~ProjectEditor.get`. A handle becomes invalid when the board is removed or
 * the project is closed. All modifications are done on the project's undo
 * stack.
 */
class BoardEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(BoardEditorUnstableRpc)

public:
  // Constructors / Destructor
  BoardEditorUnstableRpc() = delete;

  /**
   * @brief Create a new board, adding it to the project. The board is empty (no
   *        outline, no devices) and has the default settings.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get the content of a board.
   */
  static void get(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set board settings. Only the passed properties are modified.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Remove the board from the project.
   */
  static void remove(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add, update and remove items of the board, as one undo command (see
   *        "Item editing" in the API conventions). The items are exactly as
   *        within the `board.lp` file (see `get`). Devices are added and placed
   *        by `~DeviceInstance` instead. Without `device`, the supported
   *        S-expression types are `netsegment`, `plane`, `zone` (keep-out
   *        zones), `polygon` (including the board outline on layer
   *        `brd_outlines` and cutouts on layer `brd_cutouts`), `stroke_text`
   *        and `hole` (non-plated holes). With `device`, the items are
   *        `stroke_text` items of that device (e.g. to move, resize or hide its
   *        name and value texts). Net segments: Each segment belongs to one net
   *        (or none) and contains vias, junctions and traces. Trace ends refer
   *        to a junction or via of the same segment, or to a device pad
   *        (`(device <component-uuid>) (pad <footprint-pad-uuid>)`). Pads must
   *        belong to the net of the segment, otherwise the call fails. All
   *        traces attached to a pad must be in the same segment, so existing
   *        segments with traces attached to pads used by an added (or updated)
   *        segment are merged into it automatically. To modify a route, read
   *        the segment with `get`, modify it and pass it in `update`. In
   *        contrast to other editing methods, `remove` is applied first (then
   *        `add` and `update`), so a segment can be replaced by removing it and
   *        adding the new one in the same call. `remove` accepts UUIDs of
   *        devices (i.e. component instance UUIDs; the device is removed from
   *        the board only), net segments, vias, traces and junctions within net
   *        segments (remaining traces are split into separate net segments
   *        automatically), planes, zones, polygons, stroke texts (with
   *        `device`: device texts) and holes. All net segments modified by this
   *        call are cleaned up like the trace tool does (merge redundant
   *        junctions and collinear traces, remove zero-length traces, split
   *        traces at junctions on their path). This may change or remove
   *        junctions and traces passed in `add`. The UUIDs of new items (incl.
   *        pads, vias, junctions and traces of net segments) must be unique
   *        within the board.
   */
  static void edit(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get all pads of the board with their geometry in board coordinates
   *        (e.g. to find positions for traces, or to check for overlaps).
   */
  static void get_pads(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get all unrouted connections of the board (the air wires, which are
   *        rebuilt before returning them).
   */
  static void get_airwires(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Rebuild (fill) all planes of the board, and wait until it finished.
   *        Call this before generating production data if planes have been
   *        added or modified. The DRC rebuilds the planes automatically.
   */
  static void rebuild_planes(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Show the board to the user: open it in a tab of the current window
   *        (if not open yet) and switch to that tab. Useful to let the user
   *        watch the modifications done through the API live.
   */
  static void show(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Order the PCB, like the "Order" panel of the application does: The
   *        project is saved (only with a stable file format), exported as a
   *        `*.lppz` file (without the output directory, logs, user settings and
   *        other boards) and uploaded to the API server configured in the
   *        workspace settings. The order process is then continued in the web
   *        browser, at the returned URL. No rule checks are run, the client is
   *        responsible to check the project before ordering. The request is
   *        pending until the upload succeeded or failed (with progress
   *        notifications), the error message of a failure is returned in the
   *        error detail.
   */
  static void order(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
