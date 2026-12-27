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

#ifndef LIBREPCB_EDITOR_RPCACCESSCONTROL_H
#define LIBREPCB_EDITOR_RPCACCESSCONTROL_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <librepcb/core/fileio/filepath.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

#include <optional>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class Workspace;

namespace editor {

class GuiApplication;
class RpcRequest;

namespace rpc {
enum class RpcScope;
enum class RpcLevel;
}  // namespace rpc

/*******************************************************************************
 *  Class RpcAccessControl
 ******************************************************************************/

/**
 * @brief Authentication & permissions of RPC clients
 *
 * Accepted clients and their permissions are stored in the workspace
 * settings (::librepcb::WorkspaceSettings::rpcClients), which are the
 * single source of truth: Every change of them (e.g. by the UI) is applied
 * immediately to the connected clients and their waiting requests.
 *
 * Each client has a level (none, read, write, admin) per scope (e.g. project,
 * library, remote_library), optionally raised for single directories.
 * Requests which need a higher level wait for the user's decision (if the
 * client is allowed to request permissions on demand), see #require():
 *
 * - An approval for a directory is stored persistently, for that directory only
 * - An approval for a whole scope is kept only until the client disconnects
 * - A denial is kept until the client disconnects
 *
 * Unknown clients wait for the user's acceptance the same way, see
 * #authenticate().
 */
class RpcAccessControl final : public QObject {
  Q_OBJECT

public:
  /// Scope -> path -> level
  typedef QMap<QString, QMap<QString, QString>> Permissions;

  /// A single permission info
  struct Permission {
    rpc::RpcScope scope;
    rpc::RpcLevel level;
    QString path;  ///< Path or "*"
  };

  /// A request waiting for the user's decision
  struct PendingApproval {
    /// Name of the client
    QString clientName;
    /// The requested permission, or `std::nullopt` for a connection request
    std::optional<Permission> permission;
  };

  /// Thrown if a request has to wait for the user: The request is executed
  /// again once the user allowed it (see #executeRequested()).
  struct Deferred {};

  // Constructors / Destructor
  RpcAccessControl() = delete;
  RpcAccessControl(const RpcAccessControl& other) = delete;
  explicit RpcAccessControl(GuiApplication& app,
                            QObject* parent = nullptr) noexcept;
  ~RpcAccessControl() noexcept override;

  // Clients

  /**
   * @brief Check whether a client is connected
   *
   * @param clientKey   The client's public key.
   * @return Whether at least one connection of the client is authenticated.
   */
  bool isConnected(const QString& clientKey) const noexcept;

  /**
   * @brief Get the clients which wait for the user's decision
   *
   * @return The public keys, the client with the oldest request first (FIFO).
   */
  QStringList getWaitingClients() const noexcept;

  /**
   * @brief Get the oldest request of a client waiting for the user
   *
   * @param clientKey   The client's public key.
   * @return The request, or `std::nullopt` if there is none.
   */
  std::optional<PendingApproval> getNextPendingApproval(
      const QString& clientKey) const noexcept;

  // Connections

  /**
   * @brief Set the nonce of a connection, issued by `initialize`
   *
   * The nonce is removed once the connection is authenticated or closed.
   */
  void setNonce(uint32_t connId, const QString& nonce) noexcept;

  /**
   * @brief Get the nonce of a connection, issued by `initialize`
   *
   * @return The nonce, or an empty string if there is none.
   */
  QString getNonce(uint32_t connId) const noexcept;

  /**
   * @brief Authenticate a connection with a client's public key
   *
   * If the key is known, the connection is authenticated. Otherwise the
   * request waits for the user to accept the client. Connections can be
   * authenticated only once.
   *
   * @param request     The `authenticate` request.
   * @param clientKey   The client's public key.
   * @param clientName  The client's name.
   *
   * @throws ::librepcb::editor::RpcAccessControl::Deferred If the user is
   *         asked.
   */
  void authenticate(RpcRequest& request, const QString& clientKey,
                    const QString& clientName);

  /**
   * @brief Remove a closed connection
   *
   * Approvals and denials of the session are dropped once the last
   * connection of a client is closed.
   */
  void removeConnection(uint32_t connId) noexcept;

  // Permissions

  /**
   * @brief Require a permission of the client of a request
   *
   * @param request   The request (its connection determines the client).
   * @param scope     The scope.
   * @param level     The required level.
   * @param dir       The project or library directory, or an invalid path
   *                  for the whole scope.
   *
   * @throws ::librepcb::editor::RpcError If the permission is denied.
   * @throws ::librepcb::editor::RpcAccessControl::Deferred If the user is
   *         asked (only possible while the request is being dispatched).
   */
  void require(RpcRequest& request, rpc::RpcScope scope, rpc::RpcLevel level,
               const FilePath& dir = FilePath());

  /**
   * @brief Require the permission to create a new project or library
   *
   * With `write` level, creating is allowed. Otherwise the `admin` level
   * is required for the new directory (i.e. requested from the user). In
   * either case, the handler should #grant() the `admin` level for the
   * created directory.
   *
   * @see #require()
   */
  void requireCreate(RpcRequest& request, rpc::RpcScope scope,
                     const FilePath& dir);

  /**
   * @brief Grant a level for a directory to the client of a request
   *
   * Used to grant the `admin` level for projects and libraries created by
   * the client. Does nothing if the client already has that level.
   */
  void grant(const RpcRequest& request, rpc::RpcScope scope,
             const FilePath& dir, rpc::RpcLevel level) noexcept;

  // User Decisions

  /**
   * @brief Allow the oldest connection- or permission request of a client
   *
   * When accepting a connection request, the client is stored in the
   * workspace settings (replacing any existing entry with the same key).
   *
   * @param clientKey   The client's public key.
   * @param newClient   The client (name and permissions) to store when
   *                    accepting a connection request. If `std::nullopt`,
   *                    the requested name and default permissions are used.
   *                    Ignored when accepting a permission request.
   */
  void acceptRequest(const QString& clientKey,
                     const std::optional<WorkspaceSettings::RpcClient>&
                         newClient = std::nullopt) noexcept;

  /**
   * @brief Deny the oldest (connection or permission) request of a client
   *
   * @param clientKey   The client's public key.
   */
  void denyRequest(const QString& clientKey) noexcept;

  // Static Methods

  /**
   * @brief Get the default permissions of new clients
   */
  static Permissions getDefaultPermissions() noexcept;

  /**
   * @brief Get the level of a scope for a path
   *
   * @param permissions   The permissions (scope -> path -> level).
   * @param scope         The scope.
   * @param path          The directory as stored in the settings, or "*"
   *                      for the whole scope.
   * @return The highest level of all matching entries ("*", the path
   *         itself or any parent directory of it, case-insensitive).
   */
  static rpc::RpcLevel getLevel(const Permissions& permissions,
                                rpc::RpcScope scope,
                                const QString& path) noexcept;

  /**
   * @brief Get the name of a permission, e.g. "project:write"
   */
  static QString getPermissionName(rpc::RpcScope scope,
                                   rpc::RpcLevel level) noexcept;

  // Operator Overloadings
  RpcAccessControl& operator=(const RpcAccessControl& rhs) = delete;

signals:
  void changed();
  void executeRequested(RpcRequest& request);
  void closeRequested(uint32_t connId);

private:  // Types
  enum class Decision { Deny, Ask, Allow };
  struct WaitingRequest {
    QPointer<RpcRequest> request;
    QString clientKey;
    PendingApproval approval;
  };
  struct Session {
    Permissions grants;  ///< Approved permissions (until disconnect)
    Permissions denials;  ///< Denied permissions (until disconnect)
  };

private:  // Methods
  void scheduleProcess() noexcept;
  void process() noexcept;
  [[noreturn]] void wait(RpcRequest& request, const QString& clientKey,
                         const PendingApproval& approval);
  Decision evaluate(const QString& clientKey, rpc::RpcScope scope,
                    rpc::RpcLevel level, const QString& path,
                    QString& reason) const noexcept;
  rpc::RpcLevel getLevel(const QString& clientKey, rpc::RpcScope scope,
                         const QString& path) const noexcept;
  void setLevel(const QString& clientKey, rpc::RpcScope scope,
                const QString& path, rpc::RpcLevel level) noexcept;
  WaitingRequest* getNextWaitingRequest(const QString& clientKey) noexcept;
  const WorkspaceSettings::RpcClient* getClientSettings(
      const QString& clientKey) const noexcept;
  QString getPathKey(rpc::RpcScope scope, FilePath fp) const noexcept;

private:  // Data
  GuiApplication& mApp;
  Workspace& mWorkspace;
  QHash<uint32_t, QString> mNonces;  ///< Connection ID -> nonce
  QHash<uint32_t, QString> mConnections;  ///< Connection ID -> client key
  QHash<QString, Session> mSessions;  ///< Client key -> session
  QList<WaitingRequest> mWaiting;  ///< Requests waiting for the user (FIFO)
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
