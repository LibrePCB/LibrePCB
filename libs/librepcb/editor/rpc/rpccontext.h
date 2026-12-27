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

#ifndef LIBREPCB_EDITOR_RPCCONTEXT_H
#define LIBREPCB_EDITOR_RPCCONTEXT_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../guiapplication.h"
#include "rpcaccesscontrol.h"
#include "rpcobjectregistry.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {

/*******************************************************************************
 *  Struct RpcContext
 ******************************************************************************/

/**
 * @brief The context of the RPC server, as handed to the command handlers
 *
 * Provides everything a command handler needs besides the request itself.
 * Owned by the ::librepcb::editor::RpcServer, thus valid as long as the
 * server is running.
 */
struct RpcContext {
  GuiApplication& app;
  RpcObjectRegistry& registry;
  RpcAccessControl& perms;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
