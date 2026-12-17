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
#include "rpcclientsmodel.h"

#include "../guiapplication.h"
#include "../utils/slinthelpers.h"
#include "api/rpctypes.h"

#include <librepcb/core/workspace/workspace.h>

#include <QtCore>

#include <algorithm>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

using namespace rpc;

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

static ui::RpcPermissionLevel l2s(RpcLevel level) noexcept {
  switch (level) {
    case RpcLevel::Read:
      return ui::RpcPermissionLevel::Read;
    case RpcLevel::Write:
      return ui::RpcPermissionLevel::Write;
    case RpcLevel::Admin:
      return ui::RpcPermissionLevel::Admin;
    default:
      return ui::RpcPermissionLevel::None;
  }
}

static RpcLevel s2l(ui::RpcPermissionLevel level) noexcept {
  switch (level) {
    case ui::RpcPermissionLevel::Read:
      return RpcLevel::Read;
    case ui::RpcPermissionLevel::Write:
      return RpcLevel::Write;
    case ui::RpcPermissionLevel::Admin:
      return RpcLevel::Admin;
    default:
      return RpcLevel::None;
  }
}

static ui::RpcPermissionLevel getLevel(
    const RpcAccessControl::Permissions& permissions, RpcScope scope) noexcept {
  return l2s(RpcAccessControl::getLevel(permissions, scope, "*"));
}

static void setLevel(RpcAccessControl::Permissions& permissions, RpcScope scope,
                     ui::RpcPermissionLevel level) noexcept {
  permissions[toString(scope)]["*"] = toString(s2l(level));
}

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

RpcClientsModel::RpcClientsModel(GuiApplication& app, QObject* parent) noexcept
  : QObject(parent), mApp(app), mWorkspace(app.getWorkspace()) {
  connect(&mWorkspace.getSettings().rpcClients, &WorkspaceSettingsItem::edited,
          this, &RpcClientsModel::refresh, Qt::QueuedConnection);
  refresh();
}

RpcClientsModel::~RpcClientsModel() noexcept {
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

void RpcClientsModel::setAccessControl(RpcAccessControl* ac) noexcept {
  if (mAccessControl) {
    disconnect(mAccessControl, &RpcAccessControl::changed, this,
               &RpcClientsModel::refresh);
  }
  mAccessControl = ac;
  if (mAccessControl) {
    connect(mAccessControl, &RpcAccessControl::changed, this,
            &RpcClientsModel::refresh, Qt::QueuedConnection);
  }
  refresh();
}

/*******************************************************************************
 *  Implementations
 ******************************************************************************/

std::size_t RpcClientsModel::row_count() const {
  return mItems.size();
}

std::optional<ui::RpcClientData> RpcClientsModel::row_data(
    std::size_t i) const {
  return (i < mItems.size()) ? std::make_optional(mItems.at(i)) : std::nullopt;
}

void RpcClientsModel::set_row_data(std::size_t i,
                                   const ui::RpcClientData& data) noexcept {
  if (i >= mItems.size()) {
    return;
  }
  const QString clientKey = mClientKeys.at(i);
  const bool isNew = (data.status == ui::RpcClientStatus::New);

  auto applyPermissions = [&data](WorkspaceSettings::RpcClient& client) {
    setLevel(client.permissions, RpcScope::Project, data.project);
    setLevel(client.permissions, RpcScope::Library, data.library);
    setLevel(client.permissions, RpcScope::RemoteLibrary, data.remote_library);
    client.permissionsOnDemand = data.permissions_on_demand;
  };

  if (isNew && mNewClients.contains(clientKey)) {
    applyPermissions(mNewClients[clientKey]);
  }

  switch (data.action) {
    case ui::RpcClientAction::Accept:
      if (mAccessControl) {
        const auto newClient = (isNew && mNewClients.contains(clientKey))
            ? std::make_optional(mNewClients.value(clientKey))
            : std::nullopt;
        mAccessControl->acceptRequest(clientKey, newClient);
      }
      break;
    case ui::RpcClientAction::Deny:
      if (mAccessControl) {
        mAccessControl->denyRequest(clientKey);
      }
      break;
    case ui::RpcClientAction::ResetDirectories:
      modifyClientSettings(clientKey, [](WorkspaceSettings::RpcClient& client) {
        for (auto& paths : client.permissions) {
          paths.removeIf([](const auto& p) { return p.key() != "*"; });
        }
      });
      break;
    case ui::RpcClientAction::Remove:
      modifyClientSettings(clientKey, nullptr);
      break;
    default:
      if (!isNew) {
        modifyClientSettings(clientKey, applyPermissions);
      }
      break;
  }
  refresh();
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

void RpcClientsModel::refresh() noexcept {
  QList<WorkspaceSettings::RpcClient> clients =
      mWorkspace.getSettings().rpcClients.get();
  const QStringList waiting =
      mAccessControl ? mAccessControl->getWaitingClients() : QStringList();

  // Determine the new clients requesting a connection, with the permissions
  // chosen in the UI.
  QHash<QString, WorkspaceSettings::RpcClient> newClients;
  for (const QString& key : waiting) {
    const auto request = mAccessControl->getNextPendingApproval(key);
    const bool known = std::any_of(
        clients.begin(), clients.end(),
        [&key](const WorkspaceSettings::RpcClient& c) { return c.key == key; });
    if (request && (!request->permission) && (!known)) {
      newClients.insert(
          key,
          mNewClients.value(key,
                            WorkspaceSettings::RpcClient{
                                key, request->clientName, true,
                                RpcAccessControl::getDefaultPermissions()}));
    }
  }
  mNewClients = newClients;
  clients += mNewClients.values();

  // Sort the clients: Waiting for the user's decision (oldest request first),
  // then connected, then disconnected.
  auto rank = [this, &waiting](const WorkspaceSettings::RpcClient& client) {
    const qsizetype index = waiting.indexOf(client.key);
    if (index >= 0) {
      return index;
    }
    const bool connected =
        mAccessControl && mAccessControl->isConnected(client.key);
    return waiting.count() + (connected ? 0 : 1);
  };
  std::stable_sort(
      clients.begin(), clients.end(),
      [&rank](const auto& a, const auto& b) { return rank(a) < rank(b); });

  // Build the items.
  QStringList keys;
  std::vector<ui::RpcClientData> items;
  for (const WorkspaceSettings::RpcClient& client : std::as_const(clients)) {
    keys.append(client.key);
    items.push_back(buildItem(client));
  }

  // Notify the UI.
  if (keys == mClientKeys) {
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (!(items.at(i) == mItems.at(i))) {
        mItems.at(i) = items.at(i);
        notify_row_changed(i);
      }
    }
  } else {
    mClientKeys = keys;
    mItems = items;
    notify_reset();
  }
}

ui::RpcClientData RpcClientsModel::buildItem(
    const WorkspaceSettings::RpcClient& client) const noexcept {
  const auto request = mAccessControl
      ? mAccessControl->getNextPendingApproval(client.key)
      : std::nullopt;
  ui::RpcClientData data{};
  data.name = q2s(client.name);
  if (mNewClients.contains(client.key)) {
    data.status = ui::RpcClientStatus::New;
  } else if (mAccessControl && mAccessControl->isConnected(client.key)) {
    data.status = ui::RpcClientStatus::Connected;
  } else {
    data.status = ui::RpcClientStatus::Disconnected;
  }
  data.project = getLevel(client.permissions, RpcScope::Project);
  data.library = getLevel(client.permissions, RpcScope::Library);
  data.remote_library = getLevel(client.permissions, RpcScope::RemoteLibrary);
  data.permissions_on_demand = client.permissionsOnDemand;
  data.directory_permissions = 0;
  for (const auto& paths : client.permissions) {
    data.directory_permissions += paths.count() - (paths.contains("*") ? 1 : 0);
  }
  data.request = q2s(request ? getRequestText(*request) : QString());
  data.action = ui::RpcClientAction::None;
  return data;
}

QString RpcClientsModel::getRequestText(
    const RpcAccessControl::PendingApproval& request) const noexcept {
  if (!request.permission) {
    return tr("An external application, which identifies itself as '%1', wants "
              "to connect through the RPC interface to LibrePCB for the first "
              "time. Only accept this if you trust that application and the "
              "request was triggered by yourself.")
        .arg(request.clientName);
  }
  QString level;
  switch (request.permission->level) {
    case RpcLevel::Read:
      level = tr("read");
      break;
    case RpcLevel::Write:
      level = tr("write");
      break;
    default:
      level = tr("admin");
      break;
  }
  const bool all = (request.permission->path == "*");
  switch (request.permission->scope) {
    case RpcScope::Project:
      return all ? tr("Client requests %1 access to all projects.").arg(level)
                 : tr("Client requests %1 access to the project '%2'.")
                       .arg(level, request.permission->path);
    case RpcScope::Library:
      return all ? tr("Client requests %1 access to all libraries.").arg(level)
                 : tr("Client requests %1 access to the library '%2'.")
                       .arg(level, request.permission->path);
    case RpcScope::RemoteLibrary:
      return tr("Client requests %1 access to remote libraries.").arg(level);
  }
  Q_ASSERT(false);
  return QString();
}

void RpcClientsModel::modifyClientSettings(
    const QString& key,
    const std::function<void(WorkspaceSettings::RpcClient&)>&
        modifier) noexcept {
  auto clients = mWorkspace.getSettings().rpcClients.get();
  for (int i = 0; i < clients.count(); ++i) {
    if (clients.at(i).key == key) {
      if (modifier) {
        modifier(clients[i]);
      } else {
        clients.removeAt(i);
      }
      mWorkspace.getSettings().rpcClients.set(clients);
      mApp.scheduleWorkspaceSettingsSave();
      return;
    }
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
