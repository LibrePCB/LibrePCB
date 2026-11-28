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

#ifndef LIBREPCB_EDITOR_RPCPROJECTHELPERS_H
#define LIBREPCB_EDITOR_RPCPROJECTHELPERS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../../guiapplication.h"
#include "../../library/libraryelementcache.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/dev/part.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/project/circuit/assemblyvariant.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/circuit/componentassemblyoption.h>
#include <librepcb/core/project/circuit/componentinstance.h>
#include <librepcb/core/project/project.h>

#include <QtCore>

#include <optional>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Project Helpers
 ******************************************************************************/

/// Get a component instance by the UUID of an argument.
inline ComponentInstance& getComponentInstanceArg(Project& project,
                                                  const RpcRequest& request,
                                                  const QString& argName) {
  const Uuid uuid = getArg<Uuid>(request, argName);
  if (ComponentInstance* cmp =
          project.getCircuit().getComponentInstanceByUuid(uuid)) {
    return *cmp;
  }
  throw RpcInvalidArgs(
      QString("Component instance '%1' does not exist.").arg(uuid.toStr()));
}

/// Build the assembly options for a library device and an optional `Part`
/// argument (a map with `mpn` and `manufacturer`).
inline ComponentAssemblyOptionList buildAssemblyOptions(
    GuiApplication& app, Project& project, const Uuid& deviceUuid,
    const std::optional<QVariantMap>& part) {
  const auto& cache = app.getLibraryElementCache();
  auto libDev = cache.get<Device>(deviceUuid, true);  // can throw
  PartList parts;
  if (part) {
    parts.append(std::make_shared<Part>(
        SimpleString(part->value("mpn").toString()),
        SimpleString(part->value("manufacturer").toString()), AttributeList()));
  }
  QSet<Uuid> assemblyVariants;
  if (auto libPkg = cache.get<Package>(libDev->getPackageUuid(), false)) {
    if (libPkg->getAssemblyType(true) != Package::AssemblyType::None) {
      assemblyVariants =
          project.getCircuit().getAssemblyVariants().getUuidSet();
    }
  }
  ComponentAssemblyOptionList options;
  options.append(std::make_shared<ComponentAssemblyOption>(
      libDev->getUuid(), libDev->getAttributes(), assemblyVariants, parts));
  return options;
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
