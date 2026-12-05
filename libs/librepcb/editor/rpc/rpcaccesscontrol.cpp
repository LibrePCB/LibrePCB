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
#include "rpcaccesscontrol.h"

#include "../guiapplication.h"
#include "api/rpcerrors.h"
#include "api/rpctypes.h"
#include "rpcnotification.h"
#include "rpcrequest.h"

#include <librepcb/core/exceptions.h>
#include <librepcb/core/workspace/workspace.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

using namespace rpc;

/*******************************************************************************
 *  Local Definitions
 ******************************************************************************/

static RpcLevel toLevel(const QString& level) noexcept {
  return fromString<RpcLevel>(level).value_or(RpcLevel::None);
}

static RpcAccessDenied accessDenied(const QString& msg, RpcScope scope,
                                    RpcLevel level,
                                    const QString& path) noexcept {
  return RpcAccessDenied(
      msg,
      {
          {"scope", RpcAccessControl::getPermissionName(scope, level)},
          {"path", path},
      });
}

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

RpcAccessControl::RpcAccessControl(GuiApplication& app,
                                   QObject* parent) noexcept
  : QObject(parent), mApp(app), mWorkspace(app.getWorkspace()) {
  // Apply changes of the permissions (e.g. made by the user) to the
  // connected clients and their waiting requests.
  connect(&mWorkspace.getSettings().rpcClients, &WorkspaceSettingsItem::edited,
          this, &RpcAccessControl::process, Qt::QueuedConnection);
}

RpcAccessControl::~RpcAccessControl() noexcept {
}

/*******************************************************************************
 *  Getters
 ******************************************************************************/

bool RpcAccessControl::isConnected(const QString& clientKey) const noexcept {
  return std::find(mConnections.begin(), mConnections.end(), clientKey) !=
      mConnections.end();
}

QStringList RpcAccessControl::getWaitingClients() const noexcept {
  QStringList keys;
  for (const WaitingRequest& w : mWaiting) {
    if (w.request && (w.request->getState() != RpcRequest::State::Finished) &&
        (!keys.contains(w.clientKey))) {
      keys.append(w.clientKey);
    }
  }
  return keys;
}

std::optional<RpcAccessControl::PendingApproval>
    RpcAccessControl::getNextPendingApproval(
        const QString& clientKey) const noexcept {
  for (const WaitingRequest& w : mWaiting) {
    if (w.request && (w.request->getState() != RpcRequest::State::Finished) &&
        (w.clientKey == clientKey)) {
      return w.approval;
    }
  }
  return std::nullopt;
}

/*******************************************************************************
 *  Connections
 ******************************************************************************/

void RpcAccessControl::authenticate(RpcRequest& request,
                                    const QString& clientKey,
                                    const QString& clientName) {
  if (findClient(clientKey)) {
    mConnections.insert(request.getConnId(), clientKey);
    emit changed();
    return;
  }
  // Unknown client: The user has to accept it.
  wait(request, clientKey,
       PendingApproval{clientName, true, RpcScope::Project, RpcLevel::None,
                       QString()});
}

void RpcAccessControl::removeConnection(uint32_t connId) noexcept {
  const QString key = mConnections.take(connId);
  if ((!key.isEmpty()) && (!isConnected(key))) {
    mSessions.remove(key);
  }
  emit changed();
}

/*******************************************************************************
 *  Permissions
 ******************************************************************************/

void RpcAccessControl::require(RpcRequest& request, RpcScope scope,
                               RpcLevel level, const FilePath& dir) {
  const QString key = mConnections.value(request.getConnId());
  const QString path = getPathKey(scope, dir);
  if ((scope == RpcScope::Library) && (level >= RpcLevel::Write) &&
      dir.isValid() &&
      (!dir.toUnique().isLocatedInDir(
          mWorkspace.getLocalLibrariesPath().toUnique()))) {
    throw accessDenied("Only local libraries of the workspace can be modified.",
                       scope, level, path);
  }
  QString reason;
  switch (evaluate(key, scope, level, path, &reason)) {
    case Decision::Allow:
      // Record the checked level and all lower levels it implies.
      for (int l = static_cast<int>(RpcLevel::Read);
           l <= static_cast<int>(level); ++l) {
        request.addCheckedPermission(
            getPermissionName(scope, static_cast<RpcLevel>(l)));
      }
      return;
    case Decision::Ask:
      wait(request, key,
           PendingApproval{findClient(key)->name, false, scope, level, path});
    default:
      throw accessDenied(reason, scope, level, path);
  }
}

void RpcAccessControl::requireCreate(RpcRequest& request, RpcScope scope,
                                     const FilePath& dir) {
  const QString key = mConnections.value(request.getConnId());
  const bool writable =
      getLevel(key, scope, getPathKey(scope, dir)) >= RpcLevel::Write;
  require(request, scope, writable ? RpcLevel::Write : RpcLevel::Admin, dir);
}

void RpcAccessControl::grant(const RpcRequest& request, RpcScope scope,
                             const FilePath& dir, RpcLevel level) noexcept {
  setLevel(mConnections.value(request.getConnId()), scope,
           getPathKey(scope, dir), level);
}

/*******************************************************************************
 *  User Decisions
 ******************************************************************************/

void RpcAccessControl::acceptConnection(
    const WorkspaceSettings::RpcClient& client) noexcept {
  auto clients = mWorkspace.getSettings().rpcClients.get();
  clients.removeIf([&](const WorkspaceSettings::RpcClient& c) {
    return c.key == client.key;
  });
  clients.append(client);
  mWorkspace.getSettings().rpcClients.set(clients);
  mApp.scheduleWorkspaceSettingsSave();
  process();
}

void RpcAccessControl::acceptRequest(const QString& clientKey) noexcept {
  const WaitingRequest* waiting = findWaiting(clientKey);
  if (!waiting) {
    return;
  }
  const PendingApproval approval = waiting->approval;
  if (approval.connect) {
    acceptConnection(WorkspaceSettings::RpcClient{
        clientKey, approval.clientName, true, getDefaultPermissions()});
  } else if (approval.path == "*") {
    // Approvals for a whole scope are valid until disconnect.
    QString& value = mSessions[clientKey].grants[toString(approval.scope)]["*"];
    if (toLevel(value) < approval.level) {
      value = toString(approval.level);
    }
    process();
  } else {
    // Approvals for a directory are stored persistently.
    setLevel(clientKey, approval.scope, approval.path, approval.level);
    process();
  }
}

void RpcAccessControl::denyRequest(const QString& clientKey) noexcept {
  const WaitingRequest* waiting = findWaiting(clientKey);
  if (!waiting) {
    return;
  }
  const PendingApproval approval = waiting->approval;
  if (approval.connect) {
    for (int i = mWaiting.count() - 1; i >= 0; --i) {
      const WaitingRequest w = mWaiting.at(i);
      if ((w.clientKey == clientKey) && w.approval.connect) {
        mWaiting.removeAt(i);
        if (w.request) {
          w.request->send(
              RpcAccessDenied("The connection was denied by the user."));
        }
      }
    }
    emit changed();
  } else {
    // Denials are valid until disconnect.
    QString& value =
        mSessions[clientKey].denials[toString(approval.scope)][approval.path];
    if (value.isEmpty() || (toLevel(value) > approval.level)) {
      value = toString(approval.level);
    }
    process();
  }
}

/*******************************************************************************
 *  Static Methods
 ******************************************************************************/

RpcAccessControl::Permissions
    RpcAccessControl::getDefaultPermissions() noexcept {
  Permissions permissions;
  for (RpcScope scope : RpcEnumTraits<RpcScope>::mapToString().keys()) {
    permissions[toString(scope)]["*"] = toString(RpcLevel::Read);
  }
  return permissions;
}

RpcLevel RpcAccessControl::getLevel(const Permissions& permissions,
                                    RpcScope scope,
                                    const QString& path) noexcept {
  RpcLevel level = RpcLevel::None;
  const auto paths = permissions.value(toString(scope));
  for (auto it = paths.begin(); it != paths.end(); ++it) {
    const QString& p = it.key();
    if ((p == "*") ||
        ((path != "*") &&
         ((path.compare(p, Qt::CaseInsensitive) == 0) ||
          path.startsWith(p % "/", Qt::CaseInsensitive)))) {
      level = std::max(level, toLevel(it.value()));
    }
  }
  return level;
}

QString RpcAccessControl::getPermissionName(RpcScope scope,
                                            RpcLevel level) noexcept {
  return toString(scope) % ":" % toString(level);
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

RpcAccessControl::Decision RpcAccessControl::evaluate(
    const QString& clientKey, RpcScope scope, RpcLevel level,
    const QString& path, QString* reason) const noexcept {
  const WorkspaceSettings::RpcClient* client = findClient(clientKey);
  if (!client) {
    if (reason) *reason = "The client is no longer accepted.";
    return Decision::Deny;
  }
  if (getLevel(clientKey, scope, path) >= level) {
    return Decision::Allow;
  }
  const QString denied =
      mSessions.value(clientKey).denials.value(toString(scope)).value(path);
  if ((!denied.isEmpty()) && (level >= toLevel(denied))) {
    if (reason) {
      *reason = QString("The permission '%1' for '%2' was denied by the user.")
                    .arg(getPermissionName(scope, level), path);
    }
    return Decision::Deny;
  }
  if (!client->permissionsOnDemand) {
    if (reason) {
      *reason = QString("The permission '%1' for '%2' is not granted.")
                    .arg(getPermissionName(scope, level), path);
    }
    return Decision::Deny;
  }
  return Decision::Ask;
}

RpcLevel RpcAccessControl::getLevel(const QString& clientKey, RpcScope scope,
                                    const QString& path) const noexcept {
  const WorkspaceSettings::RpcClient* client = findClient(clientKey);
  if (!client) {
    return RpcLevel::None;
  }
  return std::max(getLevel(client->permissions, scope, path),
                  getLevel(mSessions.value(clientKey).grants, scope, path));
}

void RpcAccessControl::wait(RpcRequest& request, const QString& clientKey,
                            const PendingApproval& approval) {
  if (request.getState() != RpcRequest::State::Dispatching) {
    qWarning() << "RPC request cannot wait for the user in its state.";
    throw accessDenied("The permission needs to be granted first.",
                       approval.scope, approval.level, approval.path);
  }
  mWaiting.append(WaitingRequest{&request, clientKey, approval});
  request.makeWaiting(*this);
  connect(&request, &RpcRequest::cancelled, this, &RpcAccessControl::process,
          Qt::UniqueConnection);
  RpcNotification notification;
  notification.interactive(true).message("Waiting for user confirmation...");
  request.send(notification);
  emit changed();
  throw Deferred();
}

void RpcAccessControl::process() noexcept {
  // Disconnect clients which have been removed.
  for (auto it = mConnections.begin(); it != mConnections.end();) {
    if (!findClient(it.value())) {
      emit closeRequested(it.key());
      mSessions.remove(it.value());
      it = mConnections.erase(it);
    } else {
      ++it;
    }
  }

  // Release or reject waiting requests.
  QList<QPointer<RpcRequest>> released;
  for (auto it = mWaiting.begin(); it != mWaiting.end();) {
    RpcRequest* request = it->request.data();
    if ((!request) || (request->getState() == RpcRequest::State::Finished)) {
      it = mWaiting.erase(it);
    } else if (request->isCancelled()) {
      request->send(RpcCancelled());
      it = mWaiting.erase(it);
    } else if (it->approval.connect) {
      if (findClient(it->clientKey)) {
        released.append(request);
        it = mWaiting.erase(it);
      } else {
        ++it;
      }
    } else {
      const PendingApproval& approval = it->approval;
      QString reason;
      switch (evaluate(it->clientKey, approval.scope, approval.level,
                       approval.path, &reason)) {
        case Decision::Allow:
          released.append(request);
          it = mWaiting.erase(it);
          break;
        case Decision::Deny:
          request->send(accessDenied(reason, approval.scope, approval.level,
                                     approval.path));
          it = mWaiting.erase(it);
          break;
        default:
          ++it;
          break;
      }
    }
  }
  emit changed();

  // Execute the released requests again, in their original order.
  for (const QPointer<RpcRequest>& request : released) {
    if (request && (request->getState() != RpcRequest::State::Finished)) {
      request->send(RpcNotification().interactive(false));
      emit executeRequested(*request);
    }
  }
}

RpcAccessControl::WaitingRequest* RpcAccessControl::findWaiting(
    const QString& clientKey) noexcept {
  for (WaitingRequest& w : mWaiting) {
    if (w.request && (w.request->getState() != RpcRequest::State::Finished) &&
        (w.clientKey == clientKey)) {
      return &w;
    }
  }
  return nullptr;
}

const WorkspaceSettings::RpcClient* RpcAccessControl::findClient(
    const QString& clientKey) const noexcept {
  for (const auto& client : mWorkspace.getSettings().rpcClients.get()) {
    if ((!clientKey.isEmpty()) && (client.key == clientKey)) {
      return &client;
    }
  }
  return nullptr;
}

void RpcAccessControl::setLevel(const QString& clientKey, RpcScope scope,
                                const QString& path, RpcLevel level) noexcept {
  auto clients = mWorkspace.getSettings().rpcClients.get();
  for (auto& client : clients) {
    if ((!clientKey.isEmpty()) && (client.key == clientKey)) {
      if (getLevel(client.permissions, scope, path) >= level) {
        return;  // Nothing to do.
      }
      client.permissions[toString(scope)][path] = toString(level);
      mWorkspace.getSettings().rpcClients.set(clients);
      mApp.scheduleWorkspaceSettingsSave();
      return;
    }
  }
}

QString RpcAccessControl::getPathKey(RpcScope scope,
                                     FilePath fp) const noexcept {
  FilePath base;
  switch (scope) {
    case RpcScope::Project:
      base = mWorkspace.getPath();
      break;
    case RpcScope::Library:
      base = mWorkspace.getDataPath();
      break;
    case RpcScope::RemoteLibrary:
      break;  // No per-path permissions supported.
  }
  fp = fp.toUnique();
  base = base.toUnique();
  if ((!fp.isValid()) || (!base.isValid())) {
    return "*";
  }
  return fp.isLocatedInDir(base) ? fp.toRelative(base) : fp.toStr();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
