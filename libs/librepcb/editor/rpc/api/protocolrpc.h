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
// Run `uv run rpc/gen.py` to re-generate.

#ifndef LIBREPCB_EDITOR_PROTOCOLRPC_H
#define LIBREPCB_EDITOR_PROTOCOLRPC_H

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
 *  Class ProtocolRpc
 ******************************************************************************/

/**
 * @brief The Protocol RPC API
 *
 * Protocol-level methods, which are not assigned to any other class.
 */
class ProtocolRpc final {
  Q_DECLARE_TR_FUNCTIONS(ProtocolRpc)

public:
  // Constructors / Destructor
  ProtocolRpc() = delete;

  /**
   * @brief Handshake and version negotiation. The first message of a connection
   *        must be this request, and its structure never changes (see the
   *        transport protocol documentation). It does not authenticate the
   *        connection — call `authenticate` afterwards.
   */
  static void initialize(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief Authenticate the connection (and verify the server's identity). Must
   *        be called after `initialize`, before any other request. Two
   *        mechanisms are planned: External clients prove that they have read
   *        the instance file (`proof`) and possession of an Ed25519 private key
   *        whose public key the user has accepted in the application (`pubkey`
   *        + `signature`). Unknown keys need to be accepted by the user
   *        interactively (who also chooses the permissions of the client, see
   *        the `interactive` notification), known keys are accepted silently.
   *        Processes spawned by the application itself simply pass the token
   *        they received out-of-band (e.g. by an environment variable). The
   *        spawned-process mechanism is not implemented yet, i.e. the token
   *        argument is currently always rejected. See the transport protocol
   *        documentation for details about the instance file, the proofs and
   *        the permissions.
   */
  static void authenticate(RpcContext& ctx, RpcRequest& request);

  /**
   * @brief A request which is answered with an empty result by the server
   *        itself, without any further processing. Useful to test a client
   *        connection.
   */
  static void ping(RpcContext& ctx, RpcRequest& request);
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
