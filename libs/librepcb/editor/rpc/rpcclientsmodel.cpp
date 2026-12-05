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

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

using namespace rpc;

/*******************************************************************************
 *  Local Definitions
 ******************************************************************************/

static ui::RpcPermissionLevel toUi(RpcLevel level) noexcept {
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

static RpcLevel fromUi(ui::RpcPermissionLevel level) noexcept {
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
  return toUi(RpcAccessControl::getLevel(permissions, scope, "*"));
}

static void setLevel(RpcAccessControl::Permissions& permissions, RpcScope scope,
                     ui::RpcPermissionLevel level) noexcept {
  permissions[toString(scope)]["*"] = toString(fromUi(level));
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
  const QString key = mKeys.at(i);
  auto applyPermissions = [&data](WorkspaceSettings::RpcClient& client) {
    setLevel(client.permissions, RpcScope::Project, data.project);
    setLevel(client.permissions, RpcScope::Library, data.library);
    setLevel(client.permissions, RpcScope::RemoteLibrary, data.remote_library);
    client.permissionsOnDemand = data.permissions_on_demand;
  };
  const bool isNew = (data.status == ui::RpcClientStatus::New);
  if (isNew && mNewClients.contains(key)) {
    applyPermissions(mNewClients[key]);
  }
  switch (data.action) {
    case ui::RpcClientAction::Accept:
      if (isNew && mAccessControl && mNewClients.contains(key)) {
        mAccessControl->acceptConnection(mNewClients.value(key));
      } else if (mAccessControl) {
        mAccessControl->acceptRequest(key);
      }
      break;
    case ui::RpcClientAction::Deny:
      if (mAccessControl) {
        mAccessControl->denyRequest(key);
      }
      break;
    case ui::RpcClientAction::ResetDirectories:
      modifyClient(key, [](WorkspaceSettings::RpcClient& client) {
        for (auto& paths : client.permissions) {
          paths.removeIf([](const auto& p) { return p.key() != "*"; });
        }
      });
      break;
    case ui::RpcClientAction::Remove:
      modifyClient(key, {}, true);
      break;
    default:
      if (!isNew) {
        modifyClient(key, applyPermissions);
      }
      break;
  }
  refresh();
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

void RpcClientsModel::refresh() noexcept {
  const QList<WorkspaceSettings::RpcClient>& clients =
      mWorkspace.getSettings().rpcClients.get();

  // Determine the clients in their order.
  QStringList keys =
      mAccessControl ? mAccessControl->getWaitingClients() : QStringList();
  for (int pass = 0; pass < 2; ++pass) {
    for (const WorkspaceSettings::RpcClient& client : clients) {
      const bool connected =
          mAccessControl && mAccessControl->isConnected(client.key);
      if ((connected == (pass == 0)) && (!keys.contains(client.key))) {
        keys.append(client.key);
      }
    }
  }

  // Build the items.
  QStringList itemKeys;
  std::vector<ui::RpcClientData> items;
  QHash<QString, WorkspaceSettings::RpcClient> newClients;
  for (const QString& key : keys) {
    const auto request = mAccessControl
        ? mAccessControl->getNextPendingApproval(key)
        : std::nullopt;
    const WorkspaceSettings::RpcClient* client = nullptr;
    for (const WorkspaceSettings::RpcClient& c : clients) {
      if (c.key == key) client = &c;
    }
    ui::RpcClientData data{};
    if (client) {
      data.status = (mAccessControl && mAccessControl->isConnected(key))
          ? ui::RpcClientStatus::Connected
          : ui::RpcClientStatus::Disconnected;
    } else if (request && request->connect) {
      // A new client, with the permissions chosen in the UI.
      newClients.insert(
          key,
          mNewClients.value(key,
                            WorkspaceSettings::RpcClient{
                                key, request->clientName, true,
                                RpcAccessControl::getDefaultPermissions()}));
      client = &newClients[key];
      data.status = ui::RpcClientStatus::New;
    } else {
      continue;  // A removed client whose requests are being rejected.
    }
    data.name = q2s(client->name);
    data.project = getLevel(client->permissions, RpcScope::Project);
    data.library = getLevel(client->permissions, RpcScope::Library);
    data.remote_library =
        getLevel(client->permissions, RpcScope::RemoteLibrary);
    data.permissions_on_demand = client->permissionsOnDemand;
    data.request = q2s(request ? getRequestText(*request) : QString());
    data.directory_permissions = 0;
    for (const auto& paths : client->permissions) {
      data.directory_permissions +=
          paths.count() - (paths.contains("*") ? 1 : 0);
    }
    data.action = ui::RpcClientAction::None;
    itemKeys.append(key);
    items.push_back(data);
  }
  mNewClients = newClients;

  // Notify the UI.
  const QStringList oldKeys = mKeys;
  if (itemKeys == oldKeys) {
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (!(items.at(i) == mItems.at(i))) {
        mItems.at(i) = items.at(i);
        notify_row_changed(i);
      }
    }
  } else {
    mKeys = itemKeys;
    mItems = items;
    notify_reset();
    emit keysChanged(oldKeys, mKeys);
  }
}

QString RpcClientsModel::getRequestText(
    const RpcAccessControl::PendingApproval& request) const noexcept {
  if (request.connect) {
    return tr("Requests to connect to LibrePCB.");
  }
  QString level;
  switch (request.level) {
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
  const bool all = (request.path == "*");
  switch (request.scope) {
    case RpcScope::Project:
      return all ? tr("Requests %1 access to all projects.").arg(level)
                 : tr("Requests %1 access to the project '%2'.")
                       .arg(level, request.path);
    case RpcScope::Library:
      return all ? tr("Requests %1 access to all libraries.").arg(level)
                 : tr("Requests %1 access to the library '%2'.")
                       .arg(level, request.path);
    default:
      return tr("Requests %1 access to remote libraries.").arg(level);
  }
}

void RpcClientsModel::modifyClient(
    const QString& key,
    const std::function<void(WorkspaceSettings::RpcClient&)>& modifier,
    bool remove) noexcept {
  auto clients = mWorkspace.getSettings().rpcClients.get();
  for (int i = 0; i < clients.count(); ++i) {
    if (clients.at(i).key == key) {
      if (remove) {
        clients.removeAt(i);
      } else {
        modifier(clients[i]);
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
