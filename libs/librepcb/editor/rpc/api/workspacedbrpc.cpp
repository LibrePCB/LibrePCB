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
#include "workspacedbrpc.h"

#include "../../guiapplication.h"
#include "../../library/libraryelementcache.h"
#include "../rpcnotification.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/library/cat/componentcategory.h>
#include <librepcb/core/library/cat/packagecategory.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/library.h>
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
std::shared_ptr<const T> get(const LibraryElementCache& cache, const U& id) {
  return cache.get<T>(id, true);
}

// template <>
// std::shared_ptr<const Library> get(const LibraryElementCache&, const Uuid&) {
//   throw RpcInvalidArgs("");
// }
//
// template <>
// std::shared_ptr<const Library> get(const LibraryElementCache&, const
// FilePath& fp) {
//   throw RpcInternalError();
// }

template <typename T>
static QVariantMap details(GuiApplication& app, const std::optional<Uuid>& uuid,
                           const std::optional<QString>& path) {
  std::shared_ptr<const T> element;
  if (path && (!uuid)) {
    const FilePath fp =
        parseLibraryPath(*path, app.getWorkspace().getLibrariesPath());
    element = get<T>(app.getLibraryElementCache(), fp);
  } else if (uuid && (!path)) {
    element = get<T>(app.getLibraryElementCache(), *uuid);
  } else {
    throw RpcInvalidArgs("Either 'path' or 'uuid' must be provided.");
  }
  return {
      {"uuid", toVariant(element->getUuid())},
      {"version", element->getVersion().toStr()},
      {"name", *element->getNames().getDefaultValue()},
      {"path",
       toPrivacyPath(element->getDirectory().getAbsPath(),
                     app.getWorkspace().getLibrariesPath())},
      {"content",
       toVariant(static_cast<const LibraryBaseElement&>(*element).serialize())},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void WorkspaceDbRpc::wait(GuiApplication& app, RpcObjectRegistry& registry,
                          RpcRequest& request) {
  Q_UNUSED(registry);
  WorkspaceLibraryDb& db = app.getWorkspace().getLibraryDb();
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

void WorkspaceDbRpc::query_sql(GuiApplication& app, RpcObjectRegistry& registry,
                               RpcRequest& request) {
  Q_UNUSED(registry);
  const QString queryStr = getArg<QString>(request, "query");

  // Only allow plain queries: Statements like ATTACH or VACUUM INTO could
  // access arbitrary files, even on a read-only database. Note that only the
  // first statement of the string is executed.
  static const QRegularExpression sRegex(
      "^(SELECT|WITH)\\b", QRegularExpression::CaseInsensitiveOption);
  if (!sRegex.match(queryStr.trimmed()).hasMatch()) {
    throw RpcInvalidArgs(
        "Only queries starting with SELECT or WITH are allowed.");
  }

  // IMPORTANT: Open the database in read-only mode!
  SQLiteDatabase db(app.getWorkspace().getLibraryDb().getFilePath(), true);
  QSqlQuery query = db.prepareQuery(queryStr);
  query.setForwardOnly(true);
  db.exec(query);

  QSqlRecord rec = query.record();
  const int columns = rec.count();

  QVariantList rows;
  while (query.next()) {
    QVariantMap values;
    for (int i = 0; i < columns; ++i) {
      values.insert(rec.fieldName(i), query.value(i));
    }
    rows.append(values);
  }

  request.send({{"rows", rows}});
}

void WorkspaceDbRpc::get(GuiApplication& app, RpcObjectRegistry& registry,
                         RpcRequest& request) {
  Q_UNUSED(registry);

  const auto path = getOptionalArg<QString>(request, "path");
  const auto uuid = getOptionalArg<Uuid>(request, "uuid");
  switch (getArg<LibraryElementType>(request, "type")) {
    case LibraryElementType::ComponentCategory:
      request.send(details<ComponentCategory>(app, uuid, path));
      break;
    case LibraryElementType::PackageCategory:
      request.send(details<PackageCategory>(app, uuid, path));
      break;
    case LibraryElementType::Symbol:
      request.send(details<Symbol>(app, uuid, path));
      break;
    case LibraryElementType::Package:
      request.send(details<Package>(app, uuid, path));
      break;
    case LibraryElementType::Component:
      request.send(details<Component>(app, uuid, path));
      break;
    case LibraryElementType::Device:
      request.send(details<Device>(app, uuid, path));
      break;
    case LibraryElementType::Organization:
      request.send(details<Organization>(app, uuid, path));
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
