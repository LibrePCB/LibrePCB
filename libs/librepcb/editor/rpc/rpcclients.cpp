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
#include "rpcclients.h"

#include "../guiapplication.h"
#include "../notification.h"
#include "../notificationsmodel.h"
#include "../project/board/boardeditor.h"
#include "../project/projecteditor.h"
#include "../project/schematic/schematiceditor.h"
#include "../utils/slinthelpers.h"
#include "api/rpcerrors.h"
#include "api/rpclibraryhelpers.h"
#include "rpcnotification.h"
#include "rpcobjectregistry.h"
#include "rpcrequest.h"

#include <librepcb/core/project/project.h>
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

/// The scopes shown in the UI, with their default value.
struct ScopeInfo {
  const char* scope;
  const char* defaultValue;
  ui::RpcPermission ui::RpcClientData::*field;
};
static const ScopeInfo sScopes[] = {
    {"project:read", "allow", &ui::RpcClientData::project_read},
    {"project:write", "ask", &ui::RpcClientData::project_write},
    {"project:create", "allow", &ui::RpcClientData::project_create},
    {"project:order", "allow", &ui::RpcClientData::project_order},
    {"library:write", "ask", &ui::RpcClientData::library_write},
    {"library:create", "allow", &ui::RpcClientData::library_create},
    {"library:manage", "allow", &ui::RpcClientData::library_manage},
};

static QMap<QString, QString> getDefaultScopes() noexcept {
  QMap<QString, QString> scopes;
  for (const ScopeInfo& s : sScopes) {
    scopes.insert(s.scope, s.defaultValue);
  }
  return scopes;
}

static ui::RpcPermission toUi(const QString& value) noexcept {
  if (value == "allow") return ui::RpcPermission::Allow;
  if (value == "ask") return ui::RpcPermission::Ask;
  return ui::RpcPermission::Deny;
}

static QString fromUi(ui::RpcPermission value) noexcept {
  switch (value) {
    case ui::RpcPermission::Allow:
      return "allow";
    case ui::RpcPermission::Ask:
      return "ask";
    default:
      return "deny";
  }
}

/// Resolve symbolic links of the longest existing part of a path.
static FilePath canonicalize(const FilePath& fp) noexcept {
  QString suffix;
  QFileInfo info(fp.toStr());
  while ((!info.exists()) && (!info.isRoot())) {
    suffix.prepend("/" % info.fileName());
    info.setFile(info.absolutePath());
  }
  const QString path = info.canonicalFilePath();
  return path.isEmpty() ? fp : FilePath(path % suffix);
}

static QVariantMap errorProperties(const QString& scope,
                                   const QString& path) noexcept {
  return {{"scope", scope}, {"path", path}};
}

/*******************************************************************************
 *  Non-Member Functions
 ******************************************************************************/

namespace rpc {

void checkRpcPermissions(GuiApplication& app, RpcObjectRegistry& registry,
                         RpcRequest& request, const QStringList& permissions) {
  // Determine the resource of the receiver handle (if any).
  const QVariant handle = request.getArg("obj");
  ProjectEditor* project = registry.tryGetAs<ProjectEditor>(handle);
  if (auto editor = registry.tryGetAs<SchematicEditor>(handle)) {
    project = &editor->getProjectEditor();
  } else if (auto editor = registry.tryGetAs<BoardEditor>(handle)) {
    project = &editor->getProjectEditor();
  }
  LibraryEditorTab* tab = tryGetLibraryElementTab(registry, handle);
  const FilePath path = project ? project->getProject().getPath()
      : tab                     ? tab->getEditor().getFilePath()
                                : FilePath();

  for (const QString& permission : permissions) {
    if ((permission == "read") || (permission == "write")) {
      if (project) {
        app.getRpcClients().check(request, "project:" % permission, path);
      } else if (tab && (permission == "write")) {
        app.getRpcClients().check(request, "library:write", path);
      } else if (!tab) {
        throw RpcInvalidHandle();
      }
    } else if ((permission != "none") && (permission != "custom")) {
      app.getRpcClients().check(request, permission, path);
    }
  }
}

}  // namespace rpc

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

RpcClients::RpcClients(Workspace& ws, NotificationsModel& notifications,
                       QObject* parent) noexcept
  : QObject(parent), mWorkspace(ws), mNotifications(notifications) {
  connect(
      &mWorkspace.getSettings().rpcClients, &WorkspaceSettingsItem::edited,
      this, [this]() { notify_reset(); }, Qt::QueuedConnection);
}

RpcClients::~RpcClients() noexcept {
}

/*******************************************************************************
 *  Connections
 ******************************************************************************/

bool RpcClients::authenticate(RpcRequest& request, const QString& key,
                              const QString& name,
                              std::function<void()> accepted) {
  if (findClient(key)) {
    mConnections.insert(request.getConnId(), key);
    notify_reset();
    return true;
  }

  // Unknown client: The user has to accept it (in the UI of this model).
  mPendingClients.append(
      PendingClient{&request, key, name, getDefaultScopes(), accepted});
  request.makeAsync(*this);
  connect(&request, &RpcRequest::cancelled, this,
          [&request]() { request.send(RpcCancelled()); });
  connect(&request, &RpcRequest::destroyed, this, [this]() {
    mPendingClients.removeIf(
        [](const PendingClient& c) { return c.request.isNull(); });
    notify_reset();
  });
  notify_reset();
  return false;
}

void RpcClients::removeConnection(uint32_t connId) noexcept {
  if (mConnections.remove(connId)) {
    notify_reset();
  }
}

void RpcClients::clearConnections() noexcept {
  mConnections.clear();
  notify_reset();
}

/*******************************************************************************
 *  Permissions
 ******************************************************************************/

void RpcClients::check(RpcRequest& request, const QString& scope,
                       const FilePath& path) {
  const QString key = mConnections.value(request.getConnId());
  const WorkspaceSettings::RpcClient* client = findClient(key);
  const QString pathKey = getPathKey(path);
  const QVariantMap props = errorProperties(scope, pathKey);
  if (!client) {
    throw RpcAccessDenied("The client is no longer accepted.", props);
  }
  if (scope.startsWith("library:") && path.isValid() &&
      (!canonicalize(path).isLocatedInDir(
          canonicalize(mWorkspace.getLocalLibrariesPath())))) {
    throw RpcAccessDenied(
        "Only local libraries of the workspace can be modified.", props);
  }
  const QString value = getPermission(*client, scope, pathKey);
  if (value == "allow") {
    return;
  } else if (value != "ask") {
    throw RpcAccessDenied(
        QString("The permission '%1' for '%2' is denied.").arg(scope, pathKey),
        props);
  }

  // Ask the user, but only one question per client at a time.
  auto it = std::find_if(mPrompts.begin(), mPrompts.end(),
                         [&](const Prompt& p) { return p.key == key; });
  if ((it != mPrompts.end()) &&
      ((it->scope != scope) || (it->path != pathKey))) {
    throw RpcUnexpectedState(
        "Another operation of this client is waiting for the user's "
        "confirmation.");
  }
  if (it == mPrompts.end()) {
    QString what = (pathKey == "*")
        ? tr("the permission '%1'").arg(scope)
        : tr("the permission '%1' for '%2'").arg(scope, pathKey);
    auto notification = std::make_shared<Notification>(
        ui::NotificationType::Warning, tr("RPC Permission Request"),
        tr("The RPC client '%1' requests %2. Only allow this if you "
           "trust that client and the request was triggered by yourself.")
            .arg(client->name, what),
        tr("Allow"), QString(), true);
    Notification* n = notification.get();
    connect(n, &Notification::buttonClicked, this,
            [this, n]() { decide(n, true); });
    connect(n, &Notification::changed, this, [this, n](bool dismissed) {
      if (dismissed) decide(n, false);
    });
    mPrompts.append(Prompt{key, scope, pathKey, notification, {}});
    it = mPrompts.end() - 1;
    mNotifications.push(notification);
  }
  it->requests.append(&request);
  request.makeAsync(*this);
  connect(&request, &RpcRequest::cancelled, this,
          [&request]() { request.send(RpcCancelled()); });
  request.send(RpcNotification().interactive(true).message(
      "Waiting for user confirmation..."));
  throw Deferred();
}

void RpcClients::grant(const RpcRequest& request, const QString& scope,
                       const FilePath& path) noexcept {
  const QString key = mConnections.value(request.getConnId());
  const QString pathKey = getPathKey(path);
  const WorkspaceSettings::RpcClient* client = findClient(key);
  if (client && (getPermission(*client, scope, pathKey) != "allow")) {
    modifyClient(key, [&](QList<WorkspaceSettings::RpcClient>& clients, int i) {
      clients[i].permissions[pathKey][scope] = "allow";
    });
  }
}

QString RpcClients::getPermission(const WorkspaceSettings::RpcClient& client,
                                  const QString& scope,
                                  const QString& path) noexcept {
  // Write permission implies read permission.
  if (scope.endsWith(":read") &&
      (getPermission(client, scope.chopped(5) % ":write", path) == "allow")) {
    return "allow";
  }

  // The most specific path wins, then the fallback, then the default.
  QString value;
  qsizetype length = -1;
  for (auto it = client.permissions.begin(); it != client.permissions.end();
       ++it) {
    const QString& p = it.key();
    if ((p != "*") && it->contains(scope) && (p.length() > length) &&
        ((path.compare(p, Qt::CaseInsensitive) == 0) ||
         path.startsWith(p % "/", Qt::CaseInsensitive))) {
      value = it->value(scope);
      length = p.length();
    }
  }
  if (value.isEmpty()) {
    value = client.permissions.value("*").value(scope);
  }
  if (value.isEmpty()) {
    value = getDefaultScopes().value(scope);
  }
  return ((value == "allow") || (value == "ask")) ? value : "deny";
}

/*******************************************************************************
 *  Implementations
 ******************************************************************************/

std::size_t RpcClients::row_count() const {
  return getKeys().count();
}

std::optional<ui::RpcClientData> RpcClients::row_data(std::size_t i) const {
  const QString key = getKeys().value(i);
  if (key.isEmpty()) {
    return std::nullopt;
  }
  auto pending =
      std::find_if(mPendingClients.begin(), mPendingClients.end(),
                   [&](const PendingClient& c) { return c.key == key; });
  const bool isPending = (pending != mPendingClients.end());
  const WorkspaceSettings::RpcClient* client = findClient(key);
  ui::RpcClientData data{};
  data.name = q2s(isPending ? pending->name : (client ? client->name : ""));
  data.fingerprint = q2s(key.left(8) % "…" % key.right(8));
  data.pending = isPending;
  data.has_paths = client &&
      (client->permissions.count() > client->permissions.contains("*"));
  QMap<QString, QString> scopes = getDefaultScopes();
  if (isPending) {
    scopes = pending->scopes;
  } else if (client) {
    scopes.insert(client->permissions.value("*"));
  }
  for (const ScopeInfo& s : sScopes) {
    data.*s.field = toUi(scopes.value(s.scope));
  }
  data.action = ui::RpcClientAction::None;
  return data;
}

void RpcClients::set_row_data(std::size_t i,
                              const ui::RpcClientData& data) noexcept {
  const QString key = getKeys().value(i);
  QMap<QString, QString> scopes;
  for (const ScopeInfo& s : sScopes) {
    scopes.insert(s.scope, fromUi(data.*s.field));
  }
  if (data.pending) {
    for (PendingClient& c : mPendingClients) {
      if (c.key == key) c.scopes = scopes;
    }
    if (data.action == ui::RpcClientAction::Accept) {
      accept(key, true);
    } else if (data.action == ui::RpcClientAction::Deny) {
      accept(key, false);
    }
  } else if (data.action == ui::RpcClientAction::Remove) {
    modifyClient(key, [](QList<WorkspaceSettings::RpcClient>& clients, int i) {
      clients.removeAt(i);
    });
    for (auto it = mConnections.begin(); it != mConnections.end(); ++it) {
      if (it.value() == key) emit closeRequested(it.key());
    }
  } else {
    const bool forget = (data.action == ui::RpcClientAction::ForgetPaths);
    modifyClient(key, [&](QList<WorkspaceSettings::RpcClient>& clients, int i) {
      auto& permissions = clients[i].permissions;
      if (forget) {
        permissions = {{"*", permissions.value("*")}};
      }
      permissions["*"].insert(scopes);
    });
  }
  // Note: Accepting or denying clients already resets the whole model.
  if (i < row_count()) {
    notify_row_changed(i);
  }
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

void RpcClients::decide(const Notification* notification, bool allow) noexcept {
  auto it = std::find_if(
      mPrompts.begin(), mPrompts.end(),
      [&](const Prompt& p) { return p.notification.get() == notification; });
  if (it == mPrompts.end()) {
    return;  // Already decided.
  }
  const Prompt prompt = *it;
  mPrompts.erase(it);
  if (allow) {
    modifyClient(prompt.key,
                 [&](QList<WorkspaceSettings::RpcClient>& clients, int i) {
                   clients[i].permissions[prompt.path][prompt.scope] = "allow";
                 });
  }
  prompt.notification->dismiss();
  for (const QPointer<RpcRequest>& request : prompt.requests) {
    if (request && (!request->isFinished())) {
      if (allow) {
        request->send(RpcNotification().interactive(false));
        emit executeRequested(request->getConnId(), request->getMsgId());
      } else {
        request->send(RpcAccessDenied(
            QString("The permission '%1' was denied by the user.")
                .arg(prompt.scope),
            errorProperties(prompt.scope, prompt.path)));
      }
    }
  }
}

void RpcClients::accept(const QString& key, bool accept) noexcept {
  QList<PendingClient> pending;
  for (int i = mPendingClients.count() - 1; i >= 0; --i) {
    if (mPendingClients.at(i).key == key) {
      pending.prepend(mPendingClients.takeAt(i));
    }
  }
  if (pending.isEmpty()) {
    return;
  }
  if (accept) {
    auto clients = mWorkspace.getSettings().rpcClients.get();
    clients.removeIf(
        [&](const WorkspaceSettings::RpcClient& c) { return c.key == key; });
    clients.append(WorkspaceSettings::RpcClient{
        key, pending.first().name, {{"*", pending.first().scopes}}});
    mWorkspace.getSettings().rpcClients.set(clients);
    saveSettings();
  }
  for (const PendingClient& c : pending) {
    if (c.request && (!c.request->isFinished())) {
      if (accept) {
        mConnections.insert(c.request->getConnId(), key);
        c.accepted();
      } else {
        c.request->send(
            RpcAccessDenied("The connection was denied by the user."));
      }
    }
  }
  notify_reset();
}

const WorkspaceSettings::RpcClient* RpcClients::findClient(
    const QString& key) const noexcept {
  for (const auto& client : mWorkspace.getSettings().rpcClients.get()) {
    if ((!key.isEmpty()) && (client.key == key)) {
      return &client;
    }
  }
  return nullptr;
}

void RpcClients::modifyClient(
    const QString& key,
    const std::function<void(QList<WorkspaceSettings::RpcClient>&, int)>&
        modifier) noexcept {
  auto clients = mWorkspace.getSettings().rpcClients.get();
  for (int i = 0; i < clients.count(); ++i) {
    if (clients.at(i).key == key) {
      modifier(clients, i);
      break;
    }
  }
  mWorkspace.getSettings().rpcClients.set(clients);
  saveSettings();
}

void RpcClients::saveSettings() noexcept {
  try {
    mWorkspace.saveSettings();  // can throw
  } catch (const Exception& e) {
    qCritical().noquote() << "Failed to save RPC client settings:"
                          << e.getMsg();
  }
}

QString RpcClients::getPathKey(const FilePath& fp) const noexcept {
  if (!fp.isValid()) {
    return "*";
  }
  const FilePath path = canonicalize(fp);
  const FilePath ws = canonicalize(mWorkspace.getPath());
  return path.isLocatedInDir(ws) ? path.toRelative(ws) : path.toStr();
}

QStringList RpcClients::getKeys() const noexcept {
  QStringList keys;
  for (const PendingClient& c : mPendingClients) {
    keys.append(c.key);
  }
  keys.append(mConnections.values());
  keys.removeDuplicates();
  return keys;
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
