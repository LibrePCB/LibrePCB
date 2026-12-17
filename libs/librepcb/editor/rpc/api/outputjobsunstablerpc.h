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

#ifndef LIBREPCB_EDITOR_OUTPUTJOBSUNSTABLERPC_H
#define LIBREPCB_EDITOR_OUTPUTJOBSUNSTABLERPC_H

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
 *  Class OutputJobsUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~OutputJobs RPC API
 *
 * Generate production data (Gerber/Excellon, PDFs, pick&place, BOM, archives,
 * ...) with the output jobs of a project. The handle is a `~ProjectEditor`
 * handle.
 */
class OutputJobsUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(OutputJobsUnstableRpc)

public:
  // Constructors / Destructor
  OutputJobsUnstableRpc() = delete;

  /**
   * @brief List all output jobs of the project.
   */
  static void list(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Add the default set of output jobs to the project (the same as the
   *        output jobs dialog of the application adds) to a project which has
   *        no output jobs yet (fails otherwise). The jobs are added as one undo
   *        command; save the project to keep them.
   */
  static void add_defaults(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Run output jobs, writing the files into the output directory of the
   *        project. Note that planes are not rebuilt automatically, call
   *        `~BoardEditor.rebuild_planes` before if needed. This blocks the
   *        application until all jobs are finished, which may take some time.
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
