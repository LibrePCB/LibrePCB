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

// GENERATED FILE! DO NOT MODIFY!
// Run `uv run --directory rpc gen.py` to re-generate.

// clang-format off

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "protocolrpc.h"
#include "workspacedbrpc.h"
#include "remotelibraryrpc.h"
#include "partinformationrpc.h"
#include "libraryrpc.h"
#include "libraryelementeditorrpc.h"
#include "symboleditorrpc.h"
#include "packageeditorrpc.h"
#include "componenteditorrpc.h"
#include "deviceeditorrpc.h"
#include "projecteditorrpc.h"
#include "netrpc.h"
#include "componentinstancerpc.h"
#include "schematiceditorrpc.h"
#include "symbolinstancerpc.h"
#include "boardeditorrpc.h"
#include "deviceinstancerpc.h"
#include "undostackrpc.h"
#include "rulecheckrpc.h"
#include "graphicsexportrpc.h"
#include "outputjobsrpc.h"

#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"

#include <QtCore>

#include <optional>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Command Dispatching
 ******************************************************************************/

void rpcDispatchCommand(RpcContext& ctx, RpcRequest& request) {
  struct RpcCommand {
    void (*func)(RpcContext&, RpcRequest&);
    std::optional<QSet<QString>> permissions;  // std::nullopt: Custom
  };
  static const QHash<QString, RpcCommand> sCommands = {
      // Protocol
      {"initialize", {&ProtocolRpc::initialize, QSet<QString>{
        // Permissions: None
      }}},
      {"authenticate", {&ProtocolRpc::authenticate, QSet<QString>{
        // Permissions: None
      }}},
      {"ping", {&ProtocolRpc::ping, QSet<QString>{
        // Permissions: None
      }}},

      // WorkspaceDb
      {"WorkspaceDb/wait", {&WorkspaceDbRpc::wait, QSet<QString>{
        // Permissions: None
      }}},
      {"WorkspaceDb/query_sql", {&WorkspaceDbRpc::query_sql, QSet<QString>{
        "library:read",
      }}},
      {"WorkspaceDb/get", {&WorkspaceDbRpc::get, QSet<QString>{
        "library:read",
      }}},

      // RemoteLibrary
      {"RemoteLibrary/list", {&RemoteLibraryRpc::list, QSet<QString>{
        "remote_library:read",
      }}},
      {"RemoteLibrary/apply", {&RemoteLibraryRpc::apply, QSet<QString>{
        "remote_library:read",
      }}},
      {"RemoteLibrary/get", {&RemoteLibraryRpc::get, QSet<QString>{
        "remote_library:read",
      }}},

      // PartInformation
      {"PartInformation/query", {&PartInformationRpc::query, QSet<QString>{
        "project:read",
      }}},

      // Library
      {"Library/create", {&LibraryRpc::create, QSet<QString>{
        "library:write",
      }}},

      // LibraryElementEditor
      {"LibraryElementEditor/list", {&LibraryElementEditorRpc::list, QSet<QString>{
        "library:read",
      }}},
      {"LibraryElementEditor/open", {&LibraryElementEditorRpc::open, QSet<QString>{
        "library:read",
      }}},
      {"LibraryElementEditor/get", {&LibraryElementEditorRpc::get, QSet<QString>{
        "library:read",
      }}},
      {"LibraryElementEditor/save", {&LibraryElementEditorRpc::save, QSet<QString>{
        "library:write",
      }}},
      {"LibraryElementEditor/close", {&LibraryElementEditorRpc::close, QSet<QString>{
        "library:read",
      }}},

      // SymbolEditor
      {"SymbolEditor/create", {&SymbolEditorRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"SymbolEditor/set", {&SymbolEditorRpc::set, QSet<QString>{
        "library:write",
      }}},
      {"SymbolEditor/edit", {&SymbolEditorRpc::edit, QSet<QString>{
        "library:write",
      }}},

      // PackageEditor
      {"PackageEditor/create", {&PackageEditorRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"PackageEditor/set", {&PackageEditorRpc::set, QSet<QString>{
        "library:write",
      }}},
      {"PackageEditor/edit", {&PackageEditorRpc::edit, QSet<QString>{
        "library:write",
      }}},

      // ComponentEditor
      {"ComponentEditor/create", {&ComponentEditorRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"ComponentEditor/set", {&ComponentEditorRpc::set, QSet<QString>{
        "library:write",
      }}},
      {"ComponentEditor/edit", {&ComponentEditorRpc::edit, QSet<QString>{
        "library:write",
      }}},

      // DeviceEditor
      {"DeviceEditor/create", {&DeviceEditorRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"DeviceEditor/set", {&DeviceEditorRpc::set, QSet<QString>{
        "library:write",
      }}},

      // ProjectEditor
      {"ProjectEditor/list", {&ProjectEditorRpc::list, QSet<QString>{
        "project:read",
      }}},
      {"ProjectEditor/create", {&ProjectEditorRpc::create, QSet<QString>{
        "project:write",
      }}},
      {"ProjectEditor/open", {&ProjectEditorRpc::open, QSet<QString>{
        "project:read",
      }}},
      {"ProjectEditor/get", {&ProjectEditorRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"ProjectEditor/set", {&ProjectEditorRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"ProjectEditor/save", {&ProjectEditorRpc::save, QSet<QString>{
        "project:write",
      }}},
      {"ProjectEditor/close", {&ProjectEditorRpc::close, QSet<QString>{
        "project:read",
      }}},
      {"ProjectEditor/get_circuit", {&ProjectEditorRpc::get_circuit, QSet<QString>{
        "project:read",
      }}},
      {"ProjectEditor/get_library_element", {&ProjectEditorRpc::get_library_element, QSet<QString>{
        "project:read",
      }}},

      // Net
      {"Net/add", {&NetRpc::add, QSet<QString>{
        "project:write",
      }}},
      {"Net/set", {&NetRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"Net/merge", {&NetRpc::merge, QSet<QString>{
        "project:write",
      }}},
      {"Net/remove", {&NetRpc::remove, QSet<QString>{
        "project:write",
      }}},

      // ComponentInstance
      {"ComponentInstance/set", {&ComponentInstanceRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"ComponentInstance/remove", {&ComponentInstanceRpc::remove, QSet<QString>{
        "project:write",
      }}},

      // SchematicEditor
      {"SchematicEditor/create", {&SchematicEditorRpc::create, QSet<QString>{
        "project:write",
      }}},
      {"SchematicEditor/get", {&SchematicEditorRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"SchematicEditor/remove", {&SchematicEditorRpc::remove, QSet<QString>{
        "project:write",
      }}},
      {"SchematicEditor/edit", {&SchematicEditorRpc::edit, QSet<QString>{
        "project:write",
      }}},
      {"SchematicEditor/show", {&SchematicEditorRpc::show, QSet<QString>{
        "project:read",
      }}},

      // SymbolInstance
      {"SymbolInstance/list", {&SymbolInstanceRpc::list, QSet<QString>{
        "project:read",
      }}},
      {"SymbolInstance/get", {&SymbolInstanceRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"SymbolInstance/set", {&SymbolInstanceRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"SymbolInstance/add", {&SymbolInstanceRpc::add, QSet<QString>{
        "project:write",
        "library:read",
      }}},
      {"SymbolInstance/add_gate", {&SymbolInstanceRpc::add_gate, QSet<QString>{
        "project:write",
      }}},

      // BoardEditor
      {"BoardEditor/create", {&BoardEditorRpc::create, QSet<QString>{
        "project:write",
      }}},
      {"BoardEditor/get", {&BoardEditorRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"BoardEditor/set", {&BoardEditorRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"BoardEditor/remove", {&BoardEditorRpc::remove, QSet<QString>{
        "project:write",
      }}},
      {"BoardEditor/edit", {&BoardEditorRpc::edit, QSet<QString>{
        "project:write",
      }}},
      {"BoardEditor/get_pads", {&BoardEditorRpc::get_pads, QSet<QString>{
        "project:read",
      }}},
      {"BoardEditor/get_airwires", {&BoardEditorRpc::get_airwires, QSet<QString>{
        "project:read",
      }}},
      {"BoardEditor/rebuild_planes", {&BoardEditorRpc::rebuild_planes, QSet<QString>{
        "project:read",
      }}},
      {"BoardEditor/show", {&BoardEditorRpc::show, QSet<QString>{
        "project:read",
      }}},
      {"BoardEditor/order", {&BoardEditorRpc::order, QSet<QString>{
        "project:write",
      }}},

      // DeviceInstance
      {"DeviceInstance/add", {&DeviceInstanceRpc::add, QSet<QString>{
        "project:write",
        "library:read",
      }}},
      {"DeviceInstance/set", {&DeviceInstanceRpc::set, QSet<QString>{
        "project:write",
        "library:read",
      }}},

      // UndoStack
      {"UndoStack/get", {&UndoStackRpc::get, std::nullopt}},
      {"UndoStack/undo", {&UndoStackRpc::undo, std::nullopt}},
      {"UndoStack/redo", {&UndoStackRpc::redo, std::nullopt}},

      // RuleCheck
      {"RuleCheck/run", {&RuleCheckRpc::run, std::nullopt}},
      {"RuleCheck/set", {&RuleCheckRpc::set, std::nullopt}},

      // GraphicsExport
      {"GraphicsExport/get_layers", {&GraphicsExportRpc::get_layers, std::nullopt}},
      {"GraphicsExport/run", {&GraphicsExportRpc::run, std::nullopt}},

      // OutputJobs
      {"OutputJobs/list", {&OutputJobsRpc::list, QSet<QString>{
        "project:read",
      }}},
      {"OutputJobs/add_defaults", {&OutputJobsRpc::add_defaults, QSet<QString>{
        "project:write",
      }}},
      {"OutputJobs/run", {&OutputJobsRpc::run, QSet<QString>{
        "project:write",
      }}},
  };
  auto it = sCommands.find(request.getMethod());
  if (it == sCommands.end()) {
    throw RpcMethodNotFound(request.getMethod());
  }
  // The permissions are checked by the handler, the request only verifies that
  // they match the specification.
  request.setSpecifiedPermissions(it->permissions);
  it->func(ctx, request);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

// clang-format on

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
