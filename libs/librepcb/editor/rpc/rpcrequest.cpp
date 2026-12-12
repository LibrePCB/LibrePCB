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
#include "rpcrequest.h"

#include "api/rpcerrors.h"
#include "rpcerror.h"
#include "rpcnotification.h"

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

using namespace rpc;

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

RpcRequest::RpcRequest(uint32_t connId, uint32_t msgId, const QString& method,
                       const QVariantMap& args) noexcept
  : onEvent(*this),
    mConnId(connId),
    mMsgid(msgId),
    mMethod(method),
    mArgs(args),
    mState(State::Dispatching),
    mCancelled(false),
    mSpecifiedPermissions(std::nullopt),  // Fail-closed until specified.
    mCheckedPermissions() {
}

/*******************************************************************************
 *  Permissions
 ******************************************************************************/

void RpcRequest::setSpecifiedPermissions(
    const std::optional<QSet<QString>>& permissions) noexcept {
  mSpecifiedPermissions = permissions;
}

void RpcRequest::addCheckedPermission(const QString& permission) noexcept {
  mCheckedPermissions.insert(permission);
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

void RpcRequest::beginDispatch() noexcept {
  if (mState != State::Finished) {
    mState = State::Dispatching;
    mCheckedPermissions.clear();
  }
}

void RpcRequest::cancel() noexcept {
  if (mState != State::Finished) {
    mCancelled = true;
    emit cancelled();
  }
}

void RpcRequest::makeWaiting(QObject& supervisor) noexcept {
  if (mState != State::Finished) {
    setSupervisor(supervisor);
    mState = State::Waiting;
  }
}

void RpcRequest::makeAsync(QObject& supervisor) noexcept {
  if (mState != State::Finished) {
    setSupervisor(supervisor);
    mState = State::Async;
  }
}

void RpcRequest::send(const RpcNotification& notification) noexcept {
  if ((mMsgid) && (mState != State::Finished)) {
    onEvent.notify(Event::Notification, 0, notification.toVariant());
  }
}

void RpcRequest::send(const QVariantMap& result) noexcept {
  if (!arePermissionsChecked()) {
    qCritical() << "RPC method" << mMethod
                << "replied without checking the specified permissions.";
    send(RpcInternalError("Permissions not checked."));
    return;
  }
  reply(0, QVariant(result));
}

void RpcRequest::send(const RpcError& error) noexcept {
  reply(static_cast<uint32_t>(error.getCode()), error.toVariant());
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

void RpcRequest::reply(uint32_t status, const QVariant& payload) noexcept {
  if (mState != State::Finished) {
    mState = State::Finished;
    disconnect(mSupervisorConnection);
    onEvent.notify(Event::Reply, status, payload);
  }
}

void RpcRequest::setSupervisor(QObject& supervisor) noexcept {
  disconnect(mSupervisorConnection);
  mSupervisorConnection = connect(
      &supervisor, &QObject::destroyed, this,
      [this]() {
        send(RpcInternalError("Supervisor got deleted before responding."));
      },
      Qt::QueuedConnection);  // Not sure if queued makes sense or not.
}

bool RpcRequest::arePermissionsChecked() const noexcept {
  if (mSpecifiedPermissions) {
    return mCheckedPermissions.contains(*mSpecifiedPermissions);
  } else {
    return !mCheckedPermissions.isEmpty();  // custom
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
