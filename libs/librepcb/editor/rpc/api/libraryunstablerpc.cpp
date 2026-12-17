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
#include "libraryunstablerpc.h"

#include "../../guiapplication.h"
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/application.h>
#include <librepcb/core/fileio/fileutils.h>
#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/library/library.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacelibrarydb.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void LibraryUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  Workspace& ws = ctx.app.getWorkspace();
  const QString suffix = ".lplib";

  // Parse arguments.
  const ElementName name = getArg<ElementName>(request, "name");
  const QString description =
      getOptionalArg<QString>(request, "description").value_or(QString());
  const QString author = getOptionalArg<QString>(request, "author")
                             .value_or(ws.getSettings().userName.get());
  const Version version = getOptionalArg<Version>(request, "version")
                              .value_or(Version::fromString("0.1"));
  const QSet<Uuid> dependencies =
      getOptionalArg<QSet<Uuid>>(request, "dependencies")
          .value_or(QSet<Uuid>());
  QString dirName =
      getOptionalArg<QString>(request, "directory").value_or(QString());
  if (dirName.isEmpty()) {
    dirName =
        FilePath::cleanFileName(*name,
                                FilePath::CleanFileNameOption::ReplaceSpaces |
                                    FilePath::CleanFileNameOption::KeepCase,
                                50 - suffix.length());
  }
  if (!dirName.endsWith(suffix)) {
    dirName.append(suffix);
  }
  const FilePath fp = ws.getLibrariesPath().getPathTo("local/" % dirName);
  if ((dirName == suffix) ||
      (FilePath::cleanFileName(
           dirName, FilePath::CleanFileNameOption::KeepCase) != dirName) ||
      (!fp.isValid()) ||
      (fp.getParentDir() != ws.getLibrariesPath().getPathTo("local"))) {
    throw RpcInvalidArgs(
        QString("Invalid library directory name: '%1'").arg(dirName));
  }
  if (fp.isExistingDir() || fp.isExistingFile()) {
    throw RpcInvalidArgs(
        QString("The library directory exists already: '%1'").arg(dirName));
  }

  // Check permissions.
  ctx.perms.requireCreate(request, RpcScope::Library, fp);

  // Create the library (same as CreateLibraryTab does).
  std::shared_ptr<TransactionalFileSystem> fs =
      TransactionalFileSystem::openRW(fp);
  TransactionalDirectory dir(fs);
  Library lib(Uuid::createRandom(), version, author.trimmed(),
              QDateTime::currentDateTime(), name, description.trimmed(),
              QString(""));  // can throw
  lib.setDependencies(dependencies);
  try {
    lib.setIcon(FileUtils::readFile(
        Application::getResourcesDir().getPathTo("library/default_image.png")));
  } catch (const Exception& e) {
    qCritical() << "Could not open the library image:" << e.getMsg();
  }
  lib.moveTo(dir);  // can throw
  auto copyFile =
      [fs](const QString& src, const QString& dst,
           const QList<std::pair<QByteArray, QByteArray>>& substitutions = {}) {
        const FilePath srcFp = Application::getResourcesDir().getPathTo(src);
        try {
          QByteArray content = FileUtils::readFile(srcFp);  // can throw
          for (const auto& pair : substitutions) {
            content.replace(pair.first, pair.second);
          }
          fs->write(dst, content);  // can throw
        } catch (const Exception& e) {
          qCritical().nospace().noquote()
              << "Failed to copy file '" << srcFp.toNative()
              << "': " << e.getMsg();
        }
      };
  copyFile("library/readme_template", "README.md",
           {
               {"{LIBRARY_NAME}", name->toUtf8()},
               {"{LICENSE_TEXT}", "No license set."},
           });
  copyFile("library/gitignore_template", ".gitignore");
  copyFile("library/gitattributes_template", ".gitattributes");
  fs->save();  // can throw

  // Grant full access to its creator.
  ctx.perms.grant(request, RpcScope::Library, fp, RpcLevel::Admin);

  // Force rescan to index the new library.
  ws.getLibraryDb().startLibraryRescan();

  request.send({{"path", fp.toRelative(ws.getLibrariesPath())}});
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
