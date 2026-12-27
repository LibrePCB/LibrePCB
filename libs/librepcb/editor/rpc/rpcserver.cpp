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

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "rpcserver.h"

#include "../guiapplication.h"
#include "api/rpcerrors.h"
#include "rpcaccesscontrol.h"
#include "rpccontext.h"
#include "rpcobjectregistry.h"

#include <librepcb/core/exceptions.h>

#include <QtCore>
#include <QtWidgets>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

// Defined in rpccommands.cpp (a generated file): Dispatches an RPC command
// by its method name to the corresponding generated command class. Throws
// an RpcError if the method was not found.
namespace rpc {
void rpcDispatchCommand(RpcContext& ctx, RpcRequest& request);
}

using namespace rpc;

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

static RustHandle<rs::RpcServer> construct(rs::RpcOnRequestCallback onRequest,
                                           rs::RpcOnCancelCallback onCancel,
                                           void* ctx, uint16_t& port) {
  if (auto obj = rs::ffi_rpc_server_new(onRequest, onCancel, ctx, &port)) {
    return RustHandle<rs::RpcServer>(*obj, &rs::ffi_rpc_server_delete);
  } else {
    throw RuntimeError(__FILE__, __LINE__, "Failed to create RpcServer");
  }
}

RpcServer::RpcServer(GuiApplication& app)
  : QObject(&app),
    mPort(0),  // Will be initialized by construct()
    mObjectRegistry(new RpcObjectRegistry(this)),
    mAccessControl(new RpcAccessControl(app)),
    mContext(new RpcContext{app, *mObjectRegistry, *mAccessControl}),
    mExecuting(false),
    mHandle(construct(&onRequestCallback, &onCancelCallback, this, mPort)),
    mRequestEventSlot(*this, &RpcServer::requestEvent) {
  mDeferTimer.setSingleShot(true);
  mDeferTimer.setInterval(100);
  connect(&mDeferTimer, &QTimer::timeout, this, &RpcServer::executeQueue);
  connect(mAccessControl.get(), &RpcAccessControl::executeRequested, this,
          [this](RpcRequest& req) {
            // May be already replied in the meantime.
            if (auto request = mPendingRequests.value(&req)) {
              execute(request);
            }
          });
  connect(
      mAccessControl.get(), &RpcAccessControl::closeRequested, this,
      [this](uint32_t connId) { rs::ffi_rpc_server_close(*mHandle, connId); });
  qInfo().nospace() << "RPC server is listening on 127.0.0.1, port " << mPort
                    << ".";
}

RpcServer::~RpcServer() noexcept {
}

/*******************************************************************************
 *  Command Handling
 ******************************************************************************/

void RpcServer::handleRequest(uint32_t connId, uint32_t msgId,
                              const QString& method,
                              const QVariant& args) noexcept {
  // Create the request context and register it as pending.
  // Note: The Rust server guarantees that params is a map.
  const auto request =
      std::make_shared<RpcRequest>(connId, msgId, method, args.toMap());
  request->onEvent.attach(mRequestEventSlot);
  mPendingRequests.insert(request.get(), request);
  execute(request);
  emit activity();
}

void RpcServer::handleCancel(uint32_t connId, uint32_t msgId) noexcept {
  // The reserved msgId 0 signals that the connection was closed, then all
  // its requests are cancelled. Note: The Rust server only forwards cancels
  // for requests which are still pending, but the request might have been
  // replied in the meantime (between marshalling and executing this call),
  // so the lookup may just fail — that's fine, then the work is already
  // done. Requests with msgId 0 can't be cancelled (they are not pending on
  // Rust side). Iterate over a copy since cancelling may reply the request.
  const auto requests = mPendingRequests;
  for (const auto& request : requests) {
    if ((request->getConnId() == connId) &&
        ((msgId == 0) || (request->getMsgId() == msgId))) {
      request->cancel();
    }
  }
  if (msgId == 0) {
    mAccessControl->removeConnection(connId);
  }
}

void RpcServer::execute(const std::shared_ptr<RpcRequest>& request) noexcept {
  // Avoid re-entrancy: If a handler runs a nested event loop, requests
  // received in the meantime are executed after it returned (in their
  // original order).
  mExecutionQueue.append(request);
  executeQueue();
}

void RpcServer::executeQueue() noexcept {
  if (mExecuting) {
    return;
  }

  mExecuting = true;
  while (!mExecutionQueue.isEmpty()) {
    // While a modal dialog or a popup (e.g. context menu) is open, the GUI
    // code which opened it holds references to objects which the requests
    // might delete or modify. So postpone the execution until it is closed.
    if (QApplication::activeModalWidget() ||
        QApplication::activePopupWidget()) {
      mDeferTimer.start();
      break;
    }

    const std::shared_ptr<RpcRequest> req = mExecutionQueue.takeFirst();
    if (req->getState() == RpcRequest::State::Finished) {
      continue;  // Replied in the meantime (e.g. denied by the user).
    }
    if (req->isCancelled()) {
      req->send(RpcCancelled());  // Cancelled while waiting for execution.
      continue;
    }

    // Dispatch the command to its handler. Thrown errors are replied as error
    // responses.
    req->beginDispatch();
    req->run([&]() {
      try {
        rpcDispatchCommand(*mContext, *req);
      } catch (const RpcAccessControl::Deferred&) {
        // Waiting for the user, executed again once allowed.
      }
    });

    // Safety net: If the command handler did not respond, and did not make
    // the request async (which requires a supervisor object to be
    // registered), respond with an error now instead of risking the request
    // to be hanging forever.
    if (req->getState() == RpcRequest::State::Dispatching) {
      req->send(RpcInternalError("Request not handled."));
    }
  }
  mExecuting = false;
}

void RpcServer::requestEvent(const RpcRequest& request, RpcRequest::Event event,
                             uint32_t status,
                             const QVariantMap& payload) noexcept {
  const QVariant value(payload);
  switch (event) {
    case RpcRequest::Event::Notification:
      rs::ffi_rpc_server_notify(*mHandle, request.getConnId(),
                                request.getMsgId(), &value);
      break;
    case RpcRequest::Event::Reply:
      rs::ffi_rpc_server_reply(*mHandle, request.getConnId(),
                               request.getMsgId(), status, &value);
      mPendingRequests.remove(&request);
      break;
  }
  emit activity();
}

// ATTENTION: This function is called from other threads (from Rust side)!
void RpcServer::onRequestCallback(void* ctx, uint32_t connId, uint32_t msgId,
                                  const QString* method,
                                  const QVariant* params) {
  Q_ASSERT(ctx && method && params);
  auto* server = static_cast<RpcServer*>(ctx);
  if (!QMetaObject::invokeMethod(
          server,
          [server, connId, msgId, method = *method, params = *params]() {
            server->handleRequest(connId, msgId, method, params);
          },
          Qt::QueuedConnection)) {
    qCritical() << "Failed to marshal RPC request to the GUI thread.";
  }
}

// ATTENTION: This function is called from other threads (from Rust side)!
void RpcServer::onCancelCallback(void* ctx, uint32_t connId, uint32_t msgId) {
  Q_ASSERT(ctx);
  auto* server = static_cast<RpcServer*>(ctx);
  if (!QMetaObject::invokeMethod(
          server,
          [server, connId, msgId]() { server->handleCancel(connId, msgId); },
          Qt::QueuedConnection)) {
    qCritical() << "Failed to marshal RPC cancel request to the GUI thread.";
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
