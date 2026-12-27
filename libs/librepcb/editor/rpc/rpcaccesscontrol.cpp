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

static RpcAccessDenied accessDenied(
    const QString& msg,
    const std::optional<RpcAccessControl::Permission>& permission =
        std::nullopt) noexcept {
  QVariantMap payload;
  if (permission) {
    payload["scope"] = RpcAccessControl::getPermissionName(permission->scope,
                                                           permission->level);
    payload["path"] = permission->path;
  }
  return RpcAccessDenied(msg, payload);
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
  QStringList clientKeys;
  for (const WaitingRequest& w : mWaiting) {
    if (w.request && (w.request->getState() != RpcRequest::State::Finished) &&
        (!clientKeys.contains(w.clientKey))) {
      clientKeys.append(w.clientKey);
    }
  }
  return clientKeys;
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

void RpcAccessControl::setNonce(uint32_t connId,
                                const QString& nonce) noexcept {
  mNonces.insert(connId, nonce);
}

QString RpcAccessControl::getNonce(uint32_t connId) const noexcept {
  return mNonces.value(connId);
}

void RpcAccessControl::authenticate(RpcRequest& request,
                                    const QString& clientKey,
                                    const QString& clientName) {
  if (mConnections.contains(request.getConnId())) {
    throw RpcUnexpectedState("The connection is already authenticated.");
  } else if (getClientSettings(clientKey)) {
    // Known client: Just register the connection (the nonce is consumed).
    mNonces.remove(request.getConnId());
    mConnections.insert(request.getConnId(), clientKey);
    emit changed();
    return;
  } else {
    // Unknown client: The user has to accept it.
    wait(request, clientKey, PendingApproval{clientName, std::nullopt});
  }
}

void RpcAccessControl::removeConnection(uint32_t connId) noexcept {
  mNonces.remove(connId);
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
  const QString clientKey = mConnections.value(request.getConnId());
  const QString path = getPathKey(scope, dir);
  if ((scope == RpcScope::Library) && (level >= RpcLevel::Write) &&
      dir.isValid() &&
      (!dir.toUnique().isLocatedInDir(
          mWorkspace.getLocalLibrariesPath().toUnique()))) {
    throw accessDenied("Only local libraries of the workspace can be modified.",
                       Permission{scope, level, path});
  }
  QString reason;
  switch (evaluate(clientKey, scope, level, path, reason)) {
    case Decision::Allow:
      // Record the checked level and all lower levels it implies.
      for (int l = static_cast<int>(RpcLevel::Read);
           l <= static_cast<int>(level); ++l) {
        request.addCheckedPermission(
            getPermissionName(scope, static_cast<RpcLevel>(l)));
      }
      return;
    case Decision::Ask: {
      const auto* settings = getClientSettings(clientKey);
      Q_ASSERT(settings);
      wait(request, clientKey,
           PendingApproval{settings->name, Permission{scope, level, path}});
    }
    default:
      throw accessDenied(reason, Permission{scope, level, path});
  }
}

void RpcAccessControl::requireCreate(RpcRequest& request, RpcScope scope,
                                     const FilePath& dir) {
  const QString clientKey = mConnections.value(request.getConnId());
  const bool writable =
      getLevel(clientKey, scope, getPathKey(scope, dir)) >= RpcLevel::Write;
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

void RpcAccessControl::acceptRequest(
    const QString& clientKey,
    const std::optional<WorkspaceSettings::RpcClient>& newClient) noexcept {
  const WaitingRequest* request = getNextWaitingRequest(clientKey);
  if (!request) {
    return;
  }
  const PendingApproval approval = request->approval;
  if (!approval.permission) {
    // Approval for a new connection -> add client to workspace settings.
    auto clients = mWorkspace.getSettings().rpcClients.get();
    clients.removeIf([&](const WorkspaceSettings::RpcClient& c) {
      return c.key == clientKey;
    });
    WorkspaceSettings::RpcClient client =
        newClient.value_or(WorkspaceSettings::RpcClient{
            clientKey, approval.clientName, true, getDefaultPermissions()});
    client.key = clientKey;
    clients.append(client);
    mWorkspace.getSettings().rpcClients.set(clients);
    mApp.scheduleWorkspaceSettingsSave();
  } else if (approval.permission->path == "*") {
    // Approvals for a whole scope are valid until disconnect.
    QString& value =
        mSessions[clientKey].grants[toString(approval.permission->scope)]["*"];
    if (toLevel(value) < approval.permission->level) {
      value = toString(approval.permission->level);
    }
    scheduleProcess();
  } else {
    // Approvals for a directory are stored persistently.
    setLevel(clientKey, approval.permission->scope, approval.permission->path,
             approval.permission->level);
  }
}

void RpcAccessControl::denyRequest(const QString& clientKey) noexcept {
  const WaitingRequest* waiting = getNextWaitingRequest(clientKey);
  if (!waiting) {
    return;
  }
  const PendingApproval approval = waiting->approval;
  if (!approval.permission) {
    // Denial for a connection request -> respond "access denied" to all
    // requests of that client.
    for (int i = mWaiting.count() - 1; i >= 0; --i) {
      const WaitingRequest w = mWaiting.at(i);
      if (w.clientKey == clientKey) {
        mWaiting.removeAt(i);
        if (w.request) {
          w.request->send(
              RpcAccessDenied("The connection was denied by the user."));
        }
      }
    }
  } else {
    // Denials are valid until disconnect.
    QString& value =
        mSessions[clientKey].denials[toString(approval.permission->scope)]
                                    [approval.permission->path.toCaseFolded()];
    if (value.isEmpty() || (toLevel(value) > approval.permission->level)) {
      value = toString(approval.permission->level);
    }
  }
  scheduleProcess();
}

/*******************************************************************************
 *  Static Methods
 ******************************************************************************/

RpcAccessControl::Permissions
    RpcAccessControl::getDefaultPermissions() noexcept {
  Permissions permissions;
  for (const QString& scope : RpcEnumTraits<RpcScope>::mapToString()) {
    permissions[scope]["*"] = toString(RpcLevel::Read);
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

void RpcAccessControl::scheduleProcess() noexcept {
  // Queued since released requests are executed synchronously, which must
  // not happen within the UI callback which accepted or denied a request.
  QMetaObject::invokeMethod(this, &RpcAccessControl::process,
                            Qt::QueuedConnection);
}

void RpcAccessControl::process() noexcept {
  // Disconnect clients which have been removed.
  for (auto it = mConnections.begin(); it != mConnections.end();) {
    if (!getClientSettings(it.value())) {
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
    } else if (!it->approval.permission) {
      if (getClientSettings(it->clientKey)) {
        released.append(request);
        it = mWaiting.erase(it);
      } else {
        ++it;
      }
    } else {
      const PendingApproval& approval = it->approval;
      QString reason;
      switch (evaluate(it->clientKey, approval.permission->scope,
                       approval.permission->level, approval.permission->path,
                       reason)) {
        case Decision::Allow:
          released.append(request);
          it = mWaiting.erase(it);
          break;
        case Decision::Deny:
          request->send(accessDenied(reason, approval.permission));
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

void RpcAccessControl::wait(RpcRequest& request, const QString& clientKey,
                            const PendingApproval& approval) {
  if (request.getState() != RpcRequest::State::Dispatching) {
    qCritical() << "RPC request cannot wait for the user in its state.";
    throw RpcInternalError("The permission needs to be granted first.");
  }
  mWaiting.append(WaitingRequest{&request, clientKey, approval});
  request.makeWaiting(*this);
  connect(&request, &RpcRequest::cancelled, this, &RpcAccessControl::process,
          Qt::UniqueConnection);
  request.send(RpcNotification().interactive(true).message(
      "Waiting for user confirmation..."));
  emit changed();
  throw Deferred();
}

RpcAccessControl::Decision RpcAccessControl::evaluate(
    const QString& clientKey, RpcScope scope, RpcLevel level,
    const QString& path, QString& reason) const noexcept {
  const WorkspaceSettings::RpcClient* client = getClientSettings(clientKey);
  if (!client) {
    reason = "The client is no longer accepted.";
    return Decision::Deny;
  }
  if (getLevel(clientKey, scope, path) >= level) {
    return Decision::Allow;
  }
  const QString denied = mSessions.value(clientKey)
                             .denials.value(toString(scope))
                             .value(path.toCaseFolded());
  if ((!denied.isEmpty()) && (level >= toLevel(denied))) {
    reason = QString("The permission '%1' for '%2' was denied by the user.")
                 .arg(getPermissionName(scope, level), path);
    return Decision::Deny;
  }
  if (!client->permissionsOnDemand) {
    reason = QString(
                 "The permission '%1' for '%2' is not granted, and on-demand "
                 "requests are disabled.")
                 .arg(getPermissionName(scope, level), path);
    return Decision::Deny;
  }
  return Decision::Ask;
}

RpcLevel RpcAccessControl::getLevel(const QString& clientKey, RpcScope scope,
                                    const QString& path) const noexcept {
  if (const auto* client = getClientSettings(clientKey)) {
    return std::max(getLevel(client->permissions, scope, path),
                    getLevel(mSessions.value(clientKey).grants, scope, path));
  } else {
    return RpcLevel::None;
  }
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

RpcAccessControl::WaitingRequest* RpcAccessControl::getNextWaitingRequest(
    const QString& clientKey) noexcept {
  for (WaitingRequest& w : mWaiting) {
    if (w.request && (w.request->getState() != RpcRequest::State::Finished) &&
        (w.clientKey == clientKey)) {
      return &w;
    }
  }
  return nullptr;
}

const WorkspaceSettings::RpcClient* RpcAccessControl::getClientSettings(
    const QString& clientKey) const noexcept {
  for (const auto& client : mWorkspace.getSettings().rpcClients.get()) {
    if ((!clientKey.isEmpty()) && (client.key == clientKey)) {
      return &client;
    }
  }
  return nullptr;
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
