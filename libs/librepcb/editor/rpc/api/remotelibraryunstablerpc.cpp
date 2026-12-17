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
#include "remotelibraryunstablerpc.h"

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

static QSet<Uuid> getLibraryUuids(const LibrariesModel& model) {
  QSet<Uuid> set;
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto item = model.row_data(i)) {
      if (auto uuid = Uuid::tryFromString(s2q(item->uuid))) {
        set.insert(*uuid);
      }
    }
  }
  return set;
}

static QVariantMap summary(GuiApplication& app, const Uuid& uuid,
                           const ui::LibraryInfoData& obj) {
  auto optionalString = [](const slint::SharedString& s) {
    return s.empty() ? QVariant() : QVariant::fromValue(s2q(s));
  };
  return {
      {"uuid", uuid.toStr()},
      {"name", s2q(obj.name)},
      {"description", s2q(obj.description)},
      {"path",
       FilePath(s2q(obj.path))
           .toRelative(app.getWorkspace().getLibrariesPath())},
      {"installed_version", optionalString(obj.installed_version)},
      {"online_version", optionalString(obj.online_version)},
  };
}

static QVariantList summaries(GuiApplication& app, LibrariesModel& model) {
  QVariantList result;
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto obj = model.row_data(i)) {
      if (auto uuid = Uuid::tryFromString(s2q(obj->uuid))) {
        result.append(summary(app, *uuid, *obj));
      }
    }
  }
  return result;
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

// Note: LibrariesModel has no non-interactive API yet, so these
// implementations emulate the GUI interactions.

void RemoteLibraryUnstableRpc::list(RpcContext& ctx, RpcRequest& request) {
  ctx.perms.require(request, RpcScope::RemoteLibrary, RpcLevel::Read);
  auto& model = ctx.app.getRemoteLibraries();
  model.ensurePopulated(false);

  auto sendResponse = [&app = ctx.app, &request, &model]() {
    request.send({
        {"libraries", summaries(app, model)},
    });
  };

  if (!model.getUiData().refreshing) {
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
    QObject::connect(&model, &LibrariesModel::uiDataChanged, &request,
                     [&request, sendResponse](const ui::LibraryListData& data) {
                       if (!data.refreshing) request.run(sendResponse);
                     });
  }
}

void RemoteLibraryUnstableRpc::apply(RpcContext& ctx, RpcRequest& request) {
  auto& model = ctx.app.getRemoteLibraries();
  const auto install = getArg<QSet<Uuid>>(request, "install");
  const auto uninstall = getArg<QSet<Uuid>>(request, "uninstall");
  // Check the read permission before modifying the model below. The
  // required level is checked later, since it depends on the selection.
  ctx.perms.require(request, RpcScope::RemoteLibrary, RpcLevel::Read);
  if (install.isEmpty() && uninstall.isEmpty()) {
    request.send();
    return;
  }

  // Throw an error if any unknown library is requested to be installed,
  // or if a library is contained in both sets.
  const QSet<Uuid> unknown = install - getLibraryUuids(model);
  if (!unknown.isEmpty()) {
    throw RpcInvalidArgs(
        QString("Unknown library: %1").arg(unknown.begin()->toStr()));
  }
  const QSet<Uuid> conflicts = install & uninstall;
  if (!conflicts.isEmpty()) {
    throw RpcInvalidArgs(
        QString("Conflict: %1").arg(conflicts.begin()->toStr()));
  }

  // Discard any selections made by the user in the GUI. And make sure no
  // operation is ongoing while we access the libraries model. Not nice at
  // all, but should be good enough for now.
  model.cancel();
  qApp->processEvents();

  // Select the libraries to install or uninstall.
  for (std::size_t i = 0; i < model.row_count(); ++i) {
    if (auto item = model.row_data(i)) {
      const auto uuid = Uuid::tryFromString(s2q(item->uuid));
      std::optional<bool> requestedState;
      if (uuid && install.contains(*uuid)) {
        requestedState = true;
      } else if (uuid && uninstall.contains(*uuid)) {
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
  // dependencies), so it is discarded if the permission is not granted (yet).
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
                     }
                   });
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
