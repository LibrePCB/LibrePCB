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

#ifndef LIBREPCB_EDITOR_PROJECTEDITORUNSTABLERPC_H
#define LIBREPCB_EDITOR_PROJECTEDITORUNSTABLERPC_H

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
 *  Class ProjectEditorUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~ProjectEditor RPC API
 *
 * A project opened in the application.
 */
class ProjectEditorUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(ProjectEditorUnstableRpc)

public:
  // Constructors / Destructor
  ProjectEditorUnstableRpc() = delete;

  /**
   * @brief List all open projects.
   */
  static void list(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Create a new project and open it. The project contains no schematic
   *        and no board yet, use `~SchematicEditor.create` and
   *        `~BoardEditor.create` to add them. Permissions: `project:write` for
   *        the new project directory, or `project:admin` (requested from the
   *        user) if the client has only `project:read`. Afterwards, the client
   *        has `project:admin` permission for the created project.
   */
  static void create(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Open a project by file path. If the project is already open, nothing
   *        is changed and the summary of the already open project is returned.
   *        Permissions: `project:read` for the project, or `project:admin` if
   *        `backup` is `discard`.
   */
  static void open(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get details about an open project.
   */
  static void get(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Set project metadata and settings.
   */
  static void set(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Save project to disk.
   */
  static void save(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Close project. If there are unsaved changes in the project, closing
   *        fails unless `discard` is set (call `save` first, if desired).
   *        Permissions: `project:read`, or `project:admin` to discard unsaved
   *        changes (they might have been made by the user).
   */
  static void close(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get the circuit of the project, i.e. all component instances (with
   *        their designators, values, attributes, assembly options and the nets
   *        of their signals) and all nets (with their names). This is the
   *        netlist of the project, e.g. to look up designators, pins and nets.
   */
  static void get_circuit(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Get a library element from the project's own library (the copies of
   *        the library elements used by the project, which may differ from the
   *        workspace libraries), e.g. to look up the signal names of a
   *        component or the courtyard of a package used on a board.
   */
  static void get_library_element(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
