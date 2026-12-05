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
#include "remotelibraryrpc.h"

#include "../../guiapplication.h"
#include "../../library/librariesmodel.h"
#include "../../utils/slinthelpers.h"
#include "../rpccontext.h"
#include "../rpcnotification.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/workspace/workspace.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

template <typename T, typename F>
static QVariantList modelToVariant(const slint::Model<T>& model,
                                   F convertItem) {
  QVariantList result;
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto obj = model.row_data(i)) {
      result.append(convertItem(*obj));
    }
  }
  return result;
}

static ui::LibraryInfoData getLibraryInfo(const RpcRequest& request,
                                          LibrariesModel& model) {
  const auto uuid = getArg<Uuid>(request, "obj");
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto item = model.row_data(i)) {
      if (item->uuid == uuid.toStr()) {
        return *item;
      }
    }
  }
  throw RpcInvalidHandle();
}

static QSet<Uuid> getLibraryUuids(const LibrariesModel& model) {
  QSet<Uuid> set;
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto item = model.row_data(i)) {
      set.insert(Uuid::fromString(s2q(item->uuid)));
    }
  }
  return set;
}

static QVariantMap summary(GuiApplication& app,
                           const ui::LibraryInfoData& obj) {
  auto optionalString = [](const slint::SharedString& s) {
    return s.empty() ? QVariant() : QVariant::fromValue(s2q(s));
  };
  return {
      {"uuid", toVariant(Uuid::fromString(s2q(obj.uuid)))},
      {"name", s2q(obj.name)},
      {"description", s2q(obj.description)},
      {"path",
       toPrivacyPath(FilePath(s2q(obj.path)),
                     app.getWorkspace().getLibrariesPath())},
      {"installed_version", optionalString(obj.installed_version)},
      {"online_version", optionalString(obj.online_version)},
  };
}

static QVariantMap details(GuiApplication& app,
                           const ui::LibraryInfoData& obj) {
  QVariantMap result = summary(app, obj);
  // TODO: Add more properties.
  return result;
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

// Note: These implementations are not very nice yet, they are rather hacky.
// LibrariesModel needs to be extended with proper non-interactive methods
// to implement this RPC interface nicely. However, emulating the GUI
// interactions should work for now.

void RemoteLibraryRpc::list(RpcContext& ctx, RpcRequest& request) {
  ctx.perms.require(request, RpcScope::RemoteLibrary, RpcLevel::Read);
  auto& model = ctx.app.getRemoteLibraries();
  model.ensurePopulated(false);

  auto sendResponse = [&app = ctx.app, &request, &model]() {
    request.send({
        {"libraries",
         modelToVariant(model,
                        [&app](const ui::LibraryInfoData& obj) {
                          return summary(app, obj);
                        })},
    });
  };

  if (!model.isOnlineCheckInProgress()) {
    // Libraries are available -> synchronous response.
    sendResponse();
  } else {
    // Libraries are not available yet -> asynchronous response.
    // NOTE: The partial response streaming (through notifications) is not
    // implemented yet. Also no real progress report yet. Just an immediate
    // notification to show some activity, and the full response when ready.
    // In addition, cancelling the remote library fetching currently cannot
    // be distinguished from a completed fetching.
    request.makeAsync(model);
    request.send(RpcNotification());
    QObject::connect(&model, &LibrariesModel::allOnlineLibrariesFetched,
                     &request, sendResponse);
  }
}

void RemoteLibraryRpc::apply(RpcContext& ctx, RpcRequest& request) {
  auto& model = ctx.app.getRemoteLibraries();
  const auto install = getArg<QSet<Uuid>>(request, "install");
  const auto uninstall = getArg<QSet<Uuid>>(request, "uninstall");
  if (install.isEmpty() && uninstall.isEmpty()) {
    ctx.perms.require(request, RpcScope::RemoteLibrary, RpcLevel::Read);
    request.send();
    return;
  }

  // Throw an error if any unknown library is requested to be installed,
  // or if a library is contained in both sets.
  for (const auto& lib : install - getLibraryUuids(model)) {
    throw RpcInvalidArgs(QString("Unknown library: %1").arg(lib.toStr()));
  }
  for (const auto& lib : install& uninstall) {
    throw RpcInvalidArgs(QString("Conflict: %1").arg(lib.toStr()));
  }

  // Discard any selections made by the user in the GUI. And make sure no
  // operation is ongoing while we access the libraries model. Not nice at
  // all, but should be good enough for now.
  model.cancel();
  qApp->processEvents();

  // Select the libraries to install or uninstall.
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto item = model.row_data(i)) {
      const auto uuid = Uuid::fromString(s2q(item->uuid));
      std::optional<bool> requestedState;
      if (install.contains(uuid)) {
        requestedState = true;
      } else if (uninstall.contains(uuid)) {
        requestedState = false;
      }
      if (requestedState) {
        auto data = *item;
        data.checked = *requestedState;
        model.set_row_data(i, data);
      }
    }
  }

  // Check permissions: Uninstalling libraries (including dependent ones)
  // which are not available online requires the admin level. Note that
  // the selection has to be made before (the model determines the
  // dependencies), so it is discarded if the permission is not granted
  // (yet).
  bool uninstallOffline = false;
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto item = model.row_data(i)) {
      if ((!item->installed_version.empty()) && (!item->checked) &&
          item->online_version.empty()) {
        uninstallOffline = true;
      }
    }
  }
  try {
    ctx.perms.require(request, RpcScope::RemoteLibrary,
                      uninstallOffline ? RpcLevel::Admin : RpcLevel::Write);
  } catch (...) {
    model.cancel();
    throw;
  }

  // Apply the changes and wait for completion.
  model.applyChanges();
  qApp->processEvents();
  if (!model.getUiData().operation_in_progress) {
    request.send();
    return;
  }
  request.makeAsync(model);
  request.send(RpcNotification());
  QObject::connect(&model, &LibrariesModel::uiDataChanged, &request,
                   [&request](const ui::LibraryListData& data) {
                     if (!data.operation_in_progress) {
                       request.send();
                       return;
                     }
                   });
}

void RemoteLibraryRpc::get(RpcContext& ctx, RpcRequest& request) {
  auto& model = ctx.app.getRemoteLibraries();
  const auto obj = getLibraryInfo(request, model);
  ctx.perms.require(request, RpcScope::RemoteLibrary, RpcLevel::Read);
  request.send(details(ctx.app, obj));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
