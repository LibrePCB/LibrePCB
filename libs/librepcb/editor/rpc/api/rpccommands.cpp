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

// clang-format off

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "protocolrpc.h"

#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"

#include <QtCore>

#include <optional>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Command Dispatching
 ******************************************************************************/

void rpcDispatchCommand(RpcContext& ctx, RpcRequest& request) {
  struct RpcCommand {
    void (*func)(RpcContext&, RpcRequest&);
    std::optional<QSet<QString>> permissions;  // std::nullopt: Custom
  };
  static const QHash<QString, RpcCommand> sCommands = {
      // Protocol
      {"initialize", {&ProtocolRpc::initialize, QSet<QString>{
        // Permissions: None
      }}},
      {"authenticate", {&ProtocolRpc::authenticate, QSet<QString>{
        // Permissions: None
      }}},
      {"ping", {&ProtocolRpc::ping, QSet<QString>{
        // Permissions: None
      }}},
  };
  auto it = sCommands.find(request.getMethod());
  if (it == sCommands.end()) {
    throw RpcMethodNotFound(request.getMethod());
  }
  // The permissions are checked by the handler, the request only verifies that
  // they match the specification.
  request.setSpecifiedPermissions(it->permissions);
  it->func(ctx, request);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

// clang-format on

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
