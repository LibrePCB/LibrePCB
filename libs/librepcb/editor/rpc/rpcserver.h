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

#ifndef LIBREPCB_EDITOR_RPCSERVER_H
#define LIBREPCB_EDITOR_RPCSERVER_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "rpcrequest.h"

#include <librepcb/core/utils/rusthandle.h>
#include <librepcb/core/utils/signalslot.h>
#include <librepcb/rust-core/ffi.h>

#include <QtCore>

#include <memory>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {

class GuiApplication;
class RpcAccessControl;
class RpcObjectRegistry;
struct RpcContext;

/*******************************************************************************
 *  Class RpcServer
 ******************************************************************************/

/**
 * @brief The RPC server to control the application with external tools
 *
 * This class integrates the Rust RPC server (rust-core module `rpc_server`)
 * into the LibrePCB application:
 *
 * - It starts and stops the (Rust implemented) server, which listens on
 *   127.0.0.1 (on an ephemeral port) for msgpack-encoded RPC commands (see the
 *   specification in the Doxygen documentation).
 * - It provides the command dispatcher which marshals incoming commands to
 *   the GUI thread (via `Qt::QueuedConnection`) and dispatches them to the
 *   generated command classes (see `rpccommands.cpp`).
 * - Commands may reply synchronously (from within the handler) or later
 *   (e.g. after a long-running task finished), optionally emitting
 *   request-scoped messages (e.g. progress) in the meantime.
 *
 * @note The authentication is implemented in the `authenticate` handler,
 *       see `api/protocolrpc.cpp`.
 */
class RpcServer final : public QObject {
  Q_OBJECT

public:
  // Constructors / Destructor
  RpcServer() = delete;
  RpcServer(const RpcServer& other) = delete;

  /**
   * @brief Start the RPC server (listening on 127.0.0.1)
   *
   * @param app   The application to dispatch the commands to.
   *
   * @throws ::librepcb::Exception If the server could not be started.
   */
  explicit RpcServer(GuiApplication& app);

  /**
   * @brief Stop the RPC server (must be called while the application is
   *        still fully alive, i.e. as the first step of the teardown)
   */
  ~RpcServer() noexcept override;

  /**
   * @brief Get the TCP port the server is listening on (on 127.0.0.1)
   *
   * The port is assigned by the operating system. Clients discover it
   * through the instance file (see ::librepcb::editor::GuiApplication).
   */
  uint16_t getPort() const noexcept { return mPort; }

  /**
   * @brief Get the access control (authentication & permissions)
   *
   * Its lifetime is bound to the server, i.e. all connections and their
   * temporary permissions are dropped when the server is stopped.
   */
  RpcAccessControl& getAccessControl() noexcept { return *mAccessControl; }

signals:
  /**
   * @brief Emitted on any communication with clients (activity indicator)
   */
  void activity();

private:
  /**
   * @brief Register a new RPC request as pending and execute it
   *
   * Coming from a TCP thread, but marshalled to the GUI thread before
   * passed to this method.
   *
   * @param connId  Connection ID.
   * @param msgId   Message ID.
   * @param method  Method to call.
   * @param args    Method arguments.
   */
  void handleRequest(uint32_t connId, uint32_t msgId, const QString& method,
                     const QVariant& args) noexcept;

  /**
   * @brief Mark a pending request as cancelled
   *
   * If msgId is `0`, the connection got closed, so all its requests will be
   * cancelled. Coming from a TCP thread, but marshalled to the GUI thread
   * before passed to this method.
   *
   * @param connId  Connection ID.
   * @param msgId   Message ID.
   */
  void handleCancel(uint32_t connId, uint32_t msgId) noexcept;

  /**
   * @brief Execute a pending request
   *
   * Look up the command handler and execute it (or reply with an error).
   * Called again for requests which waited for the user, once the user
   * allowed them.
   *
   * Command handlers are never executed re-entrantly: If this is called
   * while a handler is being executed (i.e. from a nested event loop within
   * the handler), the request is queued and executed after that handler
   * returned. This guarantees that object references obtained by a handler
   * are not invalidated by other requests.
   *
   * In addition, requests are not executed while a modal dialog is open
   * (they are postponed until it is closed), since the GUI code which opened
   * the dialog holds references to objects the requests might modify.
   *
   * @param request   Request to execute.
   */
  void execute(const std::shared_ptr<RpcRequest>& request) noexcept;

  /**
   * @brief Execute the queued requests, see #execute()
   */
  void executeQueue() noexcept;

  /**
   * @brief Called by an ::librepcb::editor::RpcRequest on any event
   *
   * @param request Event source.
   * @param event   Event reason.
   * @param status  RPC message status code (0 = success).
   * @param payload RPC message payload (notification, result, or error).
   */
  void requestEvent(const RpcRequest& request, RpcRequest::Event event,
                    uint32_t status, const QVariantMap& payload) noexcept;

  // Callbacks from Rust TCP threads.
  static void onRequestCallback(void* ctx, uint32_t connId, uint32_t msgId,
                                const QString* method, const QVariant* params);
  static void onCancelCallback(void* ctx, uint32_t connId, uint32_t msgId);

private:
  /// The TCP port the server is listening on (coming from Rust side)
  uint16_t mPort;

  /// The registry of RPC object handles
  std::unique_ptr<RpcObjectRegistry> mObjectRegistry;

  /// Authentication & permissions of the clients
  std::unique_ptr<RpcAccessControl> mAccessControl;

  /// The context handed to the command handlers
  std::unique_ptr<RpcContext> mContext;

  /// Pending (dispatched, not yet replied) requests
  ///
  /// @note The msgId is not unique: Requests with msgId 0 (no response desired)
  ///       may be pending concurrently. Thus pointer as QHash key.
  QHash<const RpcRequest*, std::shared_ptr<RpcRequest>> mPendingRequests;

  /// Requests to be executed (FIFO), see #execute()
  QList<std::shared_ptr<RpcRequest>> mExecutionQueue;

  /// Whether a command handler is being executed, see #execute()
  bool mExecuting;

  /// Timer to retry executing the queue while a modal dialog is open
  QTimer mDeferTimer;

  /// The FFI handle of the (Rust implemented) server
  ///
  /// @attention Must be the last member (except slots)! So the server is
  ///            started after all other members were constructed, and
  ///            stopped (i.e. callbacks are no longer invoked) before any
  ///            other member is destroyed.
  RustHandle<rs::RpcServer> mHandle;

  // Slots
  RpcRequest::OnEventSlot mRequestEventSlot;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
