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

#ifndef LIBREPCB_EDITOR_RPCCLIENTS_H
#define LIBREPCB_EDITOR_RPCCLIENTS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "ui.h"

#include <librepcb/core/fileio/filepath.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

#include <functional>
#include <memory>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class Workspace;

namespace editor {

class GuiApplication;
class Notification;
class NotificationsModel;
class RpcObjectRegistry;
class RpcRequest;

namespace rpc {

/**
 * @brief Check the permissions of a request before executing it
 *
 * Called by the generated command dispatcher with the permission
 * annotation of the method (see `rpc/api/api.yml`). The resource is
 * determined by the `obj` handle of the request.
 *
 * @throws ::librepcb::editor::RpcError If a permission is denied.
 * @throws ::librepcb::editor::RpcClients::Deferred If the user is asked.
 */
void checkRpcPermissions(GuiApplication& app, RpcObjectRegistry& registry,
                         RpcRequest& request, const QStringList& permissions);

}  // namespace rpc

/*******************************************************************************
 *  Class RpcClients
 ******************************************************************************/

/**
 * @brief The RPC clients: Connections, permissions & their UI model
 *
 * Accepted clients and their permissions are stored in the workspace
 * settings (::librepcb::WorkspaceSettings::rpcClients). Each permission is
 * a scope (e.g. "project:write") with the value "allow", "ask" or "deny",
 * specified for a path (a project or library directory, or a parent
 * directory of it), or for "*" as fallback. The model lists the clients
 * which are connected or waiting for acceptance.
 */
class RpcClients final : public QObject,
                         public slint::Model<ui::RpcClientData> {
  Q_OBJECT

public:
  /// Thrown by #check() if the user is asked for confirmation: The request
  /// is executed again once the user allowed it (see #executeRequested()).
  struct Deferred {};

  // Constructors / Destructor
  RpcClients() = delete;
  RpcClients(const RpcClients& other) = delete;
  RpcClients(Workspace& ws, NotificationsModel& notifications,
             QObject* parent = nullptr) noexcept;
  ~RpcClients() noexcept override;

  // Connections

  /**
   * @brief Authenticate a connection with a client's public key
   *
   * If the key is known, the connection is authenticated immediately.
   * Otherwise the user is asked to accept the client (and to choose its
   * permissions), and the request is replied by the caller in the
   * `accepted` callback, or with an error by this class.
   *
   * @return Whether the key is known (i.e. no user interaction needed).
   */
  bool authenticate(RpcRequest& request, const QString& key,
                    const QString& name, std::function<void()> accepted);
  void removeConnection(uint32_t connId) noexcept;
  void clearConnections() noexcept;

  // Permissions

  /**
   * @brief Check a permission of a request (deny by default)
   *
   * @param request   The request (its connection determines the client).
   * @param scope     The scope, e.g. "project:write".
   * @param path      The project or library directory, or an invalid path
   *                  for scopes not related to a path.
   *
   * @throws ::librepcb::editor::RpcError If the permission is denied.
   * @throws Deferred If the user is asked for confirmation.
   */
  void check(RpcRequest& request, const QString& scope, const FilePath& path);

  /**
   * @brief Allow a scope for a path to the client of a request
   *
   * Used to grant write access to projects/libraries created by a client.
   */
  void grant(const RpcRequest& request, const QString& scope,
             const FilePath& path) noexcept;

  /**
   * @brief Get the value of a permission of a client
   *
   * @param client  The client.
   * @param scope   The scope, e.g. "project:read" (write permission
   *                implies read permission).
   * @param path    The path as stored in the settings, or "*".
   * @return "allow", "ask" or "deny".
   */
  static QString getPermission(const WorkspaceSettings::RpcClient& client,
                               const QString& scope,
                               const QString& path) noexcept;

  // Implementations
  std::size_t row_count() const override;
  std::optional<ui::RpcClientData> row_data(std::size_t i) const override;
  void set_row_data(std::size_t i,
                    const ui::RpcClientData& data) noexcept override;

  // Operator Overloadings
  RpcClients& operator=(const RpcClients& rhs) = delete;

signals:
  void executeRequested(uint32_t connId, uint32_t msgId);
  void closeRequested(uint32_t connId);

private:  // Types
  struct PendingClient {
    QPointer<RpcRequest> request;
    QString key;
    QString name;
    QMap<QString, QString> scopes;
    std::function<void()> accepted;
  };
  struct Prompt {
    QString key;
    QString scope;
    QString path;
    std::shared_ptr<Notification> notification;
    QList<QPointer<RpcRequest>> requests;
  };

private:  // Methods
  void decide(const Notification* notification, bool allow) noexcept;
  void accept(const QString& key, bool accept) noexcept;
  const WorkspaceSettings::RpcClient* findClient(
      const QString& key) const noexcept;
  void modifyClient(
      const QString& key,
      const std::function<void(QList<WorkspaceSettings::RpcClient>&, int)>&
          modifier) noexcept;
  void saveSettings() noexcept;
  QString getPathKey(const FilePath& fp) const noexcept;
  QStringList getKeys() const noexcept;

private:  // Data
  Workspace& mWorkspace;
  NotificationsModel& mNotifications;
  QHash<uint32_t, QString> mConnections;  ///< Connection ID -> client key
  QList<PendingClient> mPendingClients;
  QList<Prompt> mPrompts;  ///< Max. one per client
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
