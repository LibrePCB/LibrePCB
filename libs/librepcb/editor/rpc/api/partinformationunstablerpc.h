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

#ifndef LIBREPCB_EDITOR_PARTINFORMATIONUNSTABLERPC_H
#define LIBREPCB_EDITOR_PARTINFORMATIONUNSTABLERPC_H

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
 *  Class PartInformationUnstableRpc
 ******************************************************************************/

/**
 * @brief The ~PartInformation RPC API
 *
 * Access to the live parts information (lifecycle status, availability, prices,
 * datasheets, ...) provided by the configured API server. Received information
 * is cached by the application for a few hours, so cached parts can be queried
 * without any limits. However, fetching parts which are not cached yet requests
 * them from the API server, which is rate limited. Thus the number of parts to
 * fetch is limited per call and by a global quota shared by all RPC clients.
 */
class PartInformationUnstableRpc final {
  Q_DECLARE_TR_FUNCTIONS(PartInformationUnstableRpc)

public:
  // Constructors / Destructor
  PartInformationUnstableRpc() = delete;

  /**
   * @brief Get the information about the given parts. Cached parts are returned
   *        immediately. If `fetch` is true, up to 10 parts which are not cached
   *        yet are fetched from the API server (limited by the remaining
   *        quota); then an (empty) notification is sent immediately and the
   *        response follows once the parts are received (or after a timeout).
   *        Parts which could not be fetched due to these limits are not
   *        scheduled for fetching, they are returned in `skipped`.
   */
  static void query(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
