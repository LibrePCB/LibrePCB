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

#ifndef LIBREPCB_EDITOR_RPCCLIENTSMODEL_H
#define LIBREPCB_EDITOR_RPCCLIENTSMODEL_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "rpcaccesscontrol.h"
#include "ui.h"

#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

#include <functional>
#include <vector>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class Workspace;

namespace editor {

class GuiApplication;

/*******************************************************************************
 *  Class RpcClientsModel
 ******************************************************************************/

/**
 * @brief The UI model of the RPC clients
 *
 * Lists the clients waiting for the user's decision (new connection or
 * permission request, the oldest request first), the connected clients
 * and the disconnected clients (in this order). Modifications are written
 * to the workspace settings, decisions are forwarded to the
 * ::librepcb::editor::RpcAccessControl (if the RPC server is running).
 */
class RpcClientsModel final : public QObject,
                              public slint::Model<ui::RpcClientData> {
  Q_OBJECT

public:
  // Constructors / Destructor
  RpcClientsModel() = delete;
  RpcClientsModel(const RpcClientsModel& other) = delete;
  explicit RpcClientsModel(GuiApplication& app,
                           QObject* parent = nullptr) noexcept;
  ~RpcClientsModel() noexcept override;

  // General Methods
  void setAccessControl(RpcAccessControl* ac) noexcept;

  // Implementations
  std::size_t row_count() const override;
  std::optional<ui::RpcClientData> row_data(std::size_t i) const override;
  void set_row_data(std::size_t i,
                    const ui::RpcClientData& data) noexcept override;

  // Operator Overloadings
  RpcClientsModel& operator=(const RpcClientsModel& rhs) = delete;

signals:
  /// Emitted when the list of clients (identified by their keys) changed
  void keysChanged(const QStringList& oldKeys, const QStringList& newKeys);

private:  // Methods
  void refresh() noexcept;
  QString getRequestText(
      const RpcAccessControl::PendingApproval& request) const noexcept;
  void modifyClient(
      const QString& key,
      const std::function<void(WorkspaceSettings::RpcClient&)>& modifier,
      bool remove = false) noexcept;

private:  // Data
  GuiApplication& mApp;
  Workspace& mWorkspace;
  QPointer<RpcAccessControl> mAccessControl;
  QStringList mKeys;
  std::vector<ui::RpcClientData> mItems;

  /// Clients requesting a connection, with the permissions chosen in the UI
  QHash<QString, WorkspaceSettings::RpcClient> mNewClients;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
