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

#ifndef LIBREPCB_EDITOR_RPCREQUEST_H
#define LIBREPCB_EDITOR_RPCREQUEST_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <librepcb/core/utils/signalslot.h>

#include <QtCore>

#include <functional>
#include <optional>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {

class RpcError;
class RpcNotification;

/*******************************************************************************
 *  Class RpcRequest
 ******************************************************************************/

/**
 * @brief An RPC command request, as handed to the command handlers
 *
 * A request object is created by ::librepcb::editor::RpcServer when a command
 * is dispatched. The handler must ensure that it is replied exactly once,
 * either synchronously (by calling #send()) or asynchronously (by calling
 * #makeAsync() and one of the #send() methods later). If a handler neither
 * replies nor makes the request asynchronous, the server replies automatically
 * with an internal error.
 *
 * Command handlers are structured in three steps (see the RPC guidelines):
 *
 * 1. Parsing the arguments with #getArg() and #getArgs()
 * 2. Checking the permissions with
 *    ::librepcb::editor::RpcAccessControl::require()
 * 3. Executing the command
 *
 * If the user has to be asked for a permission, the check aborts the handler
 * with an exception, and the whole handler is executed again once the user
 * allowed it. Therefore no side effects must happen before the permission
 * check. A successful response without having checked the permissions
 * specified for the method is replied with an internal error, see
 * #setSpecifiedPermissions().
 *
 * @note The class is fully decoupled from the ::librepcb::editor::RpcServer:
 *       Responses and request-scoped messages are sent through its public
 *       API, and the server is notified about the reply through the
 *       #onEvent signal (it removes the request from its pending-request
 *       registry then).
 *
 * @note The QObject base class does not serve the RPC internals, but
 *       allows connecting asynchronous tasks (e.g. a long-running
 *       operation which reports its progress) to a request: Qt signal/slot
 *       connections then automatically marshal emissions from worker
 *       threads to the GUI thread, and are dropped when the request is
 *       destroyed. Since the request is created and also destroyed on the
 *       GUI thread, Qt's thread affinity rules are fulfilled.
 */
class RpcRequest final : public QObject {
  Q_OBJECT

public:
  // Types
  enum class State {
    Dispatching,  ///< The command handler is being executed
    Waiting,  ///< Waiting for the user's decision, see #makeWaiting()
    Async,  ///< Running asynchronously, replied later, see #makeAsync()
    Finished,  ///< Replied (success or error)
  };

  // Signals
  enum class Event {
    Notification,
    Reply,
  };
  Signal<RpcRequest, Event, uint32_t, const QVariantMap&> onEvent;
  typedef Slot<RpcRequest, Event, uint32_t, const QVariantMap&> OnEventSlot;

  // Constructors / Destructor
  RpcRequest() = delete;
  RpcRequest(const RpcRequest& other) = delete;
  RpcRequest(uint32_t connId, uint32_t msgId, const QString& method,
             const QVariantMap& args) noexcept;

  // Getters
  uint32_t getConnId() const noexcept { return mConnId; }
  uint32_t getMsgId() const noexcept { return mMsgid; }
  const QString& getMethod() const noexcept { return mMethod; }
  const QVariantMap& getArgs() const noexcept { return mArgs; }
  QVariant getArg(const QString& key,
                  const QVariant& defaultValue = QVariant()) const noexcept {
    return mArgs.value(key, defaultValue);
  }
  State getState() const noexcept { return mState; }

  /**
   * @brief Check whether the command handler is dispatched the first time
   *
   * The handler is dispatched again if it had to wait for the user (see
   * #makeWaiting()), so this allows to perform side effects (e.g. sending
   * a notification) only on the first dispatch.
   */
  bool isFirstDispatch() const noexcept { return mDispatchCount == 1; }

  /**
   * @brief Check whether the client cancelled this request
   *
   * @note Cancellation is cooperative: The handler may poll this flag
   *       during long-running work and stop early (replying with the
   *       "cancelled" error). If it doesn't, the normal result is sent
   *       as usual — the client must handle both cases.
   */
  bool isCancelled() const noexcept { return mCancelled; }

  // Permissions

  /**
   * @brief Set the permissions specified for the method (in `rpc/api/`)
   *
   * Called by the dispatcher. Successful responses are only sent if the
   * command handler checked (at least) these permissions, or any permission
   * for `custom` methods. This ensures that the specification matches the
   * implementation.
   *
   * @param permissions The specified permissions like "project:write"
   *                    (empty for `none`), or `std::nullopt` for `custom`.
   */
  void setSpecifiedPermissions(
      const std::optional<QSet<QString>>& permissions) noexcept;

  /**
   * @brief Record a checked (granted) permission like "project:write"
   *
   * Called by ::librepcb::editor::RpcAccessControl::require(), for the
   * checked level and all lower levels it implies.
   */
  void addCheckedPermission(const QString& permission) noexcept;

  // General Methods

  /**
   * @brief Start (or restart) the execution of the command handler
   *
   * Called by the ::librepcb::editor::RpcServer before dispatching the
   * request.
   */
  void beginDispatch() noexcept;

  /**
   * @brief Mark the request as cancelled
   *
   * Called by the ::librepcb::editor::RpcServer when the client cancelled this
   * request. See #isCancelled() for the cooperative cancellation semantics.
   */
  void cancel() noexcept;

  /**
   * @brief Mark the request as waiting for a permission
   *
   * Called by ::librepcb::editor::RpcAccessControl.
   *
   * @param supervisor  The object which replies the request. If it is
   *                    destroyed before replying, the request is replied
   *                    with an internal error.
   */
  void makeWaiting(QObject& supervisor) noexcept;

  /**
   * @brief Mark the request as asynchronous, i.e. replied later
   *
   * @param supervisor  The object which replies the request. If it is
   *                    destroyed before replying, the request is replied
   *                    with an internal error.
   */
  void makeAsync(QObject& supervisor) noexcept;

  /**
   * @brief Run (a part of) the command handler, replying thrown errors
   *
   * Any exception thrown by the function is caught and replied as an error,
   * just like for the synchronous part of the handler. Asynchronous
   * continuations of a handler (e.g. slots connected to a long-running
   * operation) must run their code within this method, since an exception
   * escaping into the Qt event loop would terminate the application.
   *
   * @note The request might be deleted when the function returns (i.e. after
   *       it has been replied), so the caller must not access it anymore.
   *
   * @param func  The function to run.
   */
  void run(const std::function<void()>& func) noexcept;

  /**
   * @brief Send a notification to the client (e.g. progress)
   *
   * May be called any number of times while the request is pending, i.e.
   * before it is replied.
   */
  void send(const RpcNotification& notification) noexcept;

  /**
   * @brief Reply with a result (finishes the request)
   *
   * @note  If the permissions were not checked, an internal error is replied
   *        instead.
   *
   * @param result  The result map, with the fields documented for the
   *                method in the specification.
   */
  void send(const QVariantMap& result = QVariantMap()) noexcept;

  /**
   * @brief Reply with an error thrown by a command implementation
   *
   * @param error  The error which was thrown (see rpcerrors.h).
   */
  void send(const RpcError& error) noexcept;

  // Operator Overloadings
  RpcRequest& operator=(const RpcRequest& rhs) = delete;

signals:
  void cancelled();

private:  // Methods
  void reply(uint32_t status, const QVariantMap& payload) noexcept;
  void setSupervisor(QObject& supervisor) noexcept;
  bool arePermissionsChecked() const noexcept;

private:  // Data
  const uint32_t mConnId;
  const uint32_t mMsgid;
  const QString mMethod;
  const QVariantMap mArgs;
  State mState;
  int mDispatchCount;
  bool mCancelled;
  std::optional<QSet<QString>> mSpecifiedPermissions;
  QSet<QString> mCheckedPermissions;
  QMetaObject::Connection mSupervisorConnection;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
