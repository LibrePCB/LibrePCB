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
#include "workspacedbunstablerpc.h"

#include "../../guiapplication.h"
#include "../../library/libraryelementcache.h"
#include "../rpccontext.h"
#include "../rpcnotification.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/library/cat/componentcategory.h>
#include <librepcb/core/library/cat/packagecategory.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/org/organization.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/sqlitedatabase.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacelibrarydb.h>

#include <QtCore>

#include <memory>
#include <optional>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

template <typename T, typename U>
std::shared_ptr<const T> getElement(GuiApplication& app, const U& id) {
  return app.getLibraryElementCache().get<T>(id, true);  // can throw
}

template <typename T>
static QVariantMap details(GuiApplication& app, const std::optional<Uuid>& uuid,
                           const std::optional<QString>& path) {
  std::shared_ptr<const LibraryBaseElement> element;
  if (path && (!uuid)) {
    const FilePath fp =
        parseFilePath(*path, app.getWorkspace().getLibrariesPath(), false);
    element = getElement<T>(app, fp);
  } else if (uuid && (!path)) {
    element = getElement<T>(app, *uuid);
  } else {
    throw RpcInvalidArgs("Either 'path' or 'uuid' must be provided.");
  }
  return {
      {"uuid", element->getUuid().toStr()},
      {"version", element->getVersion().toStr()},
      {"name", *element->getNames().getDefaultValue()},
      {"path",
       element->getDirectory().getAbsPath().toRelative(
           app.getWorkspace().getLibrariesPath())},
      {"content", toVariant(*element->serialize())},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void WorkspaceDbUnstableRpc::wait(RpcContext& ctx, RpcRequest& request) {
  WorkspaceLibraryDb& db = ctx.app.getWorkspace().getLibraryDb();
  if (!db.isScanInProgress()) {
    request.send();
    return;
  }

  request.makeAsync(db);
  request.send(RpcNotification().progress(db.getScanProgressPercent()));
  QObject::connect(&db, &WorkspaceLibraryDb::scanProgressUpdate, &request,
                   [&request](int percent) {
                     request.send(RpcNotification().progress(percent));
                   });
  QObject::connect(&db, &WorkspaceLibraryDb::scanFinished, &request,
                   [&request]() { request.send(); });
  QObject::connect(&request, &RpcRequest::cancelled, &request,
                   [&request]() { request.send(RpcCancelled()); });
}

void WorkspaceDbUnstableRpc::query_sql(RpcContext& ctx, RpcRequest& request) {
  const QString queryStr = getArg<QString>(request, "query");
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Read);

  // IMPORTANT: Open the database in read-only mode for safety reasons!
  SQLiteDatabase db(ctx.app.getWorkspace().getLibraryDb().getFilePath(), true);
  QSqlQuery query = db.prepareQuery(queryStr);
  query.setForwardOnly(true);
  db.exec(query);

  QSqlRecord rec = query.record();
  const int columns = rec.count();

  QVariantList rows;
  while (query.next()) {
    if (rows.count() >= 10000) {
      throw RpcInvalidArgs("The query returns too many rows, use LIMIT.");
    }
    QVariantMap values;
    for (int i = 0; i < columns; ++i) {
      values.insert(rec.fieldName(i), query.value(i));
    }
    rows.append(values);
  }

  request.send({{"rows", rows}});
}

void WorkspaceDbUnstableRpc::get(RpcContext& ctx, RpcRequest& request) {
  const auto path = getOptionalArg<QString>(request, "path");
  const auto uuid = getOptionalArg<Uuid>(request, "uuid");
  ctx.perms.require(request, RpcScope::Library, RpcLevel::Read);
  switch (getArg<LibraryElementType>(request, "type")) {
    case LibraryElementType::ComponentCategory:
      request.send(details<ComponentCategory>(ctx.app, uuid, path));
      break;
    case LibraryElementType::PackageCategory:
      request.send(details<PackageCategory>(ctx.app, uuid, path));
      break;
    case LibraryElementType::Symbol:
      request.send(details<Symbol>(ctx.app, uuid, path));
      break;
    case LibraryElementType::Package:
      request.send(details<Package>(ctx.app, uuid, path));
      break;
    case LibraryElementType::Component:
      request.send(details<Component>(ctx.app, uuid, path));
      break;
    case LibraryElementType::Device:
      request.send(details<Device>(ctx.app, uuid, path));
      break;
    case LibraryElementType::Organization:
      request.send(details<Organization>(ctx.app, uuid, path));
      break;
    default:
      throw RpcInvalidArgs("This library element type is not supported yet.");
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
