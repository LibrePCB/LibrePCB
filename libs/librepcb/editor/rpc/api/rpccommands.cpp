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
#include "workspacedbunstablerpc.h"
#include "remotelibraryunstablerpc.h"
#include "partinformationunstablerpc.h"
#include "libraryunstablerpc.h"
#include "libraryelementeditorunstablerpc.h"
#include "symboleditorunstablerpc.h"
#include "packageeditorunstablerpc.h"
#include "componenteditorunstablerpc.h"
#include "deviceeditorunstablerpc.h"
#include "projecteditorunstablerpc.h"
#include "netunstablerpc.h"
#include "componentinstanceunstablerpc.h"
#include "schematiceditorunstablerpc.h"
#include "symbolinstanceunstablerpc.h"
#include "boardeditorunstablerpc.h"
#include "deviceinstanceunstablerpc.h"
#include "undostackunstablerpc.h"
#include "rulecheckunstablerpc.h"
#include "graphicsexportunstablerpc.h"
#include "outputjobsunstablerpc.h"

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

      // ~WorkspaceDb
      {"~WorkspaceDb/wait", {&WorkspaceDbUnstableRpc::wait, QSet<QString>{
        // Permissions: None
      }}},
      {"~WorkspaceDb/query_sql", {&WorkspaceDbUnstableRpc::query_sql, QSet<QString>{
        "library:read",
      }}},
      {"~WorkspaceDb/get", {&WorkspaceDbUnstableRpc::get, QSet<QString>{
        "library:read",
      }}},

      // ~RemoteLibrary
      {"~RemoteLibrary/list", {&RemoteLibraryUnstableRpc::list, QSet<QString>{
        "remote_library:read",
      }}},
      {"~RemoteLibrary/apply", {&RemoteLibraryUnstableRpc::apply, QSet<QString>{
        "remote_library:read",
      }}},

      // ~PartInformation
      {"~PartInformation/query", {&PartInformationUnstableRpc::query, QSet<QString>{
        "project:read",
      }}},

      // ~Library
      {"~Library/create", {&LibraryUnstableRpc::create, QSet<QString>{
        "library:write",
      }}},

      // ~LibraryElementEditor
      {"~LibraryElementEditor/list", {&LibraryElementEditorUnstableRpc::list, QSet<QString>{
        "library:read",
      }}},
      {"~LibraryElementEditor/open", {&LibraryElementEditorUnstableRpc::open, QSet<QString>{
        "library:read",
      }}},
      {"~LibraryElementEditor/get", {&LibraryElementEditorUnstableRpc::get, QSet<QString>{
        "library:read",
      }}},
      {"~LibraryElementEditor/save", {&LibraryElementEditorUnstableRpc::save, QSet<QString>{
        "library:write",
      }}},
      {"~LibraryElementEditor/close", {&LibraryElementEditorUnstableRpc::close, QSet<QString>{
        "library:read",
      }}},

      // ~SymbolEditor
      {"~SymbolEditor/create", {&SymbolEditorUnstableRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"~SymbolEditor/set", {&SymbolEditorUnstableRpc::set, QSet<QString>{
        "library:write",
      }}},
      {"~SymbolEditor/edit", {&SymbolEditorUnstableRpc::edit, QSet<QString>{
        "library:write",
      }}},

      // ~PackageEditor
      {"~PackageEditor/create", {&PackageEditorUnstableRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"~PackageEditor/set", {&PackageEditorUnstableRpc::set, QSet<QString>{
        "library:write",
      }}},
      {"~PackageEditor/edit", {&PackageEditorUnstableRpc::edit, QSet<QString>{
        "library:write",
      }}},

      // ~ComponentEditor
      {"~ComponentEditor/create", {&ComponentEditorUnstableRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"~ComponentEditor/set", {&ComponentEditorUnstableRpc::set, QSet<QString>{
        "library:write",
      }}},
      {"~ComponentEditor/edit", {&ComponentEditorUnstableRpc::edit, QSet<QString>{
        "library:write",
      }}},

      // ~DeviceEditor
      {"~DeviceEditor/create", {&DeviceEditorUnstableRpc::create, QSet<QString>{
        "library:write",
      }}},
      {"~DeviceEditor/set", {&DeviceEditorUnstableRpc::set, QSet<QString>{
        "library:write",
      }}},

      // ~ProjectEditor
      {"~ProjectEditor/list", {&ProjectEditorUnstableRpc::list, QSet<QString>{
        "project:read",
      }}},
      {"~ProjectEditor/create", {&ProjectEditorUnstableRpc::create, QSet<QString>{
        "project:write",
      }}},
      {"~ProjectEditor/open", {&ProjectEditorUnstableRpc::open, QSet<QString>{
        "project:read",
      }}},
      {"~ProjectEditor/get", {&ProjectEditorUnstableRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"~ProjectEditor/set", {&ProjectEditorUnstableRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"~ProjectEditor/save", {&ProjectEditorUnstableRpc::save, QSet<QString>{
        "project:write",
      }}},
      {"~ProjectEditor/close", {&ProjectEditorUnstableRpc::close, QSet<QString>{
        "project:read",
      }}},
      {"~ProjectEditor/get_circuit", {&ProjectEditorUnstableRpc::get_circuit, QSet<QString>{
        "project:read",
      }}},
      {"~ProjectEditor/get_library_element", {&ProjectEditorUnstableRpc::get_library_element, QSet<QString>{
        "project:read",
      }}},

      // ~Net
      {"~Net/add", {&NetUnstableRpc::add, QSet<QString>{
        "project:write",
      }}},
      {"~Net/set", {&NetUnstableRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"~Net/merge", {&NetUnstableRpc::merge, QSet<QString>{
        "project:write",
      }}},
      {"~Net/remove", {&NetUnstableRpc::remove, QSet<QString>{
        "project:write",
      }}},

      // ~ComponentInstance
      {"~ComponentInstance/set", {&ComponentInstanceUnstableRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"~ComponentInstance/remove", {&ComponentInstanceUnstableRpc::remove, QSet<QString>{
        "project:write",
      }}},

      // ~SchematicEditor
      {"~SchematicEditor/create", {&SchematicEditorUnstableRpc::create, QSet<QString>{
        "project:write",
      }}},
      {"~SchematicEditor/get", {&SchematicEditorUnstableRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"~SchematicEditor/remove", {&SchematicEditorUnstableRpc::remove, QSet<QString>{
        "project:write",
      }}},
      {"~SchematicEditor/edit", {&SchematicEditorUnstableRpc::edit, QSet<QString>{
        "project:write",
      }}},
      {"~SchematicEditor/show", {&SchematicEditorUnstableRpc::show, QSet<QString>{
        "project:read",
      }}},

      // ~SymbolInstance
      {"~SymbolInstance/list", {&SymbolInstanceUnstableRpc::list, QSet<QString>{
        "project:read",
      }}},
      {"~SymbolInstance/set", {&SymbolInstanceUnstableRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"~SymbolInstance/add", {&SymbolInstanceUnstableRpc::add, QSet<QString>{
        "project:write",
        "library:read",
      }}},
      {"~SymbolInstance/add_gate", {&SymbolInstanceUnstableRpc::add_gate, QSet<QString>{
        "project:write",
      }}},

      // ~BoardEditor
      {"~BoardEditor/create", {&BoardEditorUnstableRpc::create, QSet<QString>{
        "project:write",
      }}},
      {"~BoardEditor/get", {&BoardEditorUnstableRpc::get, QSet<QString>{
        "project:read",
      }}},
      {"~BoardEditor/set", {&BoardEditorUnstableRpc::set, QSet<QString>{
        "project:write",
      }}},
      {"~BoardEditor/remove", {&BoardEditorUnstableRpc::remove, QSet<QString>{
        "project:write",
      }}},
      {"~BoardEditor/edit", {&BoardEditorUnstableRpc::edit, QSet<QString>{
        "project:write",
      }}},
      {"~BoardEditor/get_pads", {&BoardEditorUnstableRpc::get_pads, QSet<QString>{
        "project:read",
      }}},
      {"~BoardEditor/get_airwires", {&BoardEditorUnstableRpc::get_airwires, QSet<QString>{
        "project:read",
      }}},
      {"~BoardEditor/rebuild_planes", {&BoardEditorUnstableRpc::rebuild_planes, QSet<QString>{
        "project:read",
      }}},
      {"~BoardEditor/show", {&BoardEditorUnstableRpc::show, QSet<QString>{
        "project:read",
      }}},
      {"~BoardEditor/order", {&BoardEditorUnstableRpc::order, QSet<QString>{
        "project:write",
      }}},

      // ~DeviceInstance
      {"~DeviceInstance/add", {&DeviceInstanceUnstableRpc::add, QSet<QString>{
        "project:write",
        "library:read",
      }}},
      {"~DeviceInstance/set", {&DeviceInstanceUnstableRpc::set, QSet<QString>{
        "project:write",
        "library:read",
      }}},

      // ~UndoStack
      {"~UndoStack/get", {&UndoStackUnstableRpc::get, std::nullopt}},
      {"~UndoStack/undo", {&UndoStackUnstableRpc::undo, std::nullopt}},
      {"~UndoStack/redo", {&UndoStackUnstableRpc::redo, std::nullopt}},

      // ~RuleCheck
      {"~RuleCheck/run", {&RuleCheckUnstableRpc::run, std::nullopt}},
      {"~RuleCheck/set", {&RuleCheckUnstableRpc::set, std::nullopt}},

      // ~GraphicsExport
      {"~GraphicsExport/get_layers", {&GraphicsExportUnstableRpc::get_layers, std::nullopt}},
      {"~GraphicsExport/run", {&GraphicsExportUnstableRpc::run, std::nullopt}},

      // ~OutputJobs
      {"~OutputJobs/list", {&OutputJobsUnstableRpc::list, QSet<QString>{
        "project:read",
      }}},
      {"~OutputJobs/add_defaults", {&OutputJobsUnstableRpc::add_defaults, QSet<QString>{
        "project:write",
      }}},
      {"~OutputJobs/run", {&OutputJobsUnstableRpc::run, QSet<QString>{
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
