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
#include "schematiceditorrpc.h"

#include "../../guiapplication.h"
#include "../../mainwindow.h"
#include "../../project/cmd/cmdcompsiginstsetnetsignal.h"
#include "../../project/cmd/cmdremoveselectedschematicitems.h"
#include "../../project/cmd/cmdschematicadd.h"
#include "../../project/cmd/cmdschematicnetsegmentadd.h"
#include "../../project/cmd/cmdschematicnetsegmentremove.h"
#include "../../project/cmd/cmdschematicpolygonadd.h"
#include "../../project/cmd/cmdschematicpolygonremove.h"
#include "../../project/cmd/cmdschematicremove.h"
#include "../../project/cmd/cmdschematictextadd.h"
#include "../../project/cmd/cmdschematictextremove.h"
#include "../../project/cmd/cmdsimplifyschematicsegments.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcedithelpers.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/geometry/polygon.h>
#include <librepcb/core/geometry/text.h>
#include <librepcb/core/project/circuit/componentsignalinstance.h>
#include <librepcb/core/project/circuit/netsignal.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/projectloader.h>
#include <librepcb/core/project/schematic/items/si_netlabel.h>
#include <librepcb/core/project/schematic/items/si_netline.h>
#include <librepcb/core/project/schematic/items/si_netpoint.h>
#include <librepcb/core/project/schematic/items/si_netsegment.h>
#include <librepcb/core/project/schematic/items/si_polygon.h>
#include <librepcb/core/project/schematic/items/si_symbol.h>
#include <librepcb/core/project/schematic/items/si_symbolpin.h>
#include <librepcb/core/project/schematic/items/si_text.h>
#include <librepcb/core/project/schematic/schematic.h>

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

static QVariantMap summary(SchematicEditor& obj, RpcObjectRegistry& registry) {
  Schematic& schematic = obj.getSchematic();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(schematic.getUuid())},
      {"name", *schematic.getName()},
  };
}

/// Merge the existing net segments which have lines attached to pins also
/// used by lines of a new net segment into the new segment, since all lines
/// of a pin must be in the same segment. The merged segments are removed.
/// Segments to be removed in the same edit (`toRemove`) are not merged but
/// replaced (all their pins must be connected by the new segment); they are
/// added to `replaced`.
static void mergeConnectedNetSegments(UndoStackTransaction& transaction,
                                      Schematic& schematic, SExpression& node,
                                      const QList<Uuid>& toRemove,
                                      QSet<Uuid>& replaced) {
  const Uuid net = deserialize<Uuid>(node.getChild("net/@0"));  // can throw
  QSet<const SI_SymbolPin*> pins;
  for (const SExpression* line : node.getChildren("line")) {
    for (const QString end : {"from", "to"}) {
      const SExpression* sym = line->tryGetChild(end % "/symbol/@0");
      const SExpression* pin = line->tryGetChild(end % "/pin/@0");
      if ((!sym) || (!pin)) continue;
      const SI_Symbol* symbol =
          schematic.getSymbols().value(deserialize<Uuid>(*sym));  // can throw
      if (const SI_SymbolPin* p =
              symbol ? symbol->getPin(deserialize<Uuid>(*pin)) : nullptr) {
        pins.insert(p);
      }
    }
  }
  QList<SI_NetSegment*> segments;
  for (const SI_SymbolPin* pin : pins) {
    SI_NetSegment* segment = pin->getNetSegmentOfLines();
    if (segment && (!segments.contains(segment))) {
      segments.append(segment);
    }
  }
  for (SI_NetSegment* segment : segments) {
    if (toRemove.contains(segment->getUuid())) {
      for (const SI_NetLine* line : segment->getNetLines()) {
        for (SI_NetLineAnchor* anchor : {&line->getP1(), &line->getP2()}) {
          SI_SymbolPin* pin = dynamic_cast<SI_SymbolPin*>(anchor);
          if (pin && (!pins.contains(pin))) {
            throw RpcInvalidArgs(
                "A removed net segment can only be replaced by a new segment "
                "connecting all of its pins.");
          }
        }
      }
      replaced.insert(segment->getUuid());
    } else {
      if (segment->getNetSignal().getUuid() != net) {
        throw RpcInvalidArgs(
            QString("A pin is already connected to the net '%1'.")
                .arg(*segment->getNetSignal().getName()));
      }
      std::unique_ptr<SExpression> existing =
          SExpression::createList("netsegment");
      segment->serialize(*existing);
      for (const QString type : {"junction", "line", "label"}) {
        for (const SExpression* child : existing->getChildren(type)) {
          node.appendChild(std::make_unique<SExpression>(*child));
        }
      }
    }
    transaction.append(
        new CmdSchematicNetSegmentRemove(*segment));  // can throw
  }
}

/// Add a net segment, connecting all unconnected pins to its net. Existing
/// segments at the same pins are merged into it (see
/// mergeConnectedNetSegments()).
static SI_NetSegment* addNetSegment(UndoStackTransaction& transaction,
                                    Schematic& schematic,
                                    const SExpression& node,
                                    const QList<Uuid>& toRemove,
                                    QSet<Uuid>& replaced) {
  if (schematic.getNetSegments().contains(getSExprUuid(node))) {
    throw RpcInvalidArgs(QString("The net segment '%1' exists already.")
                             .arg(getSExprUuid(node).toStr()));
  }
  SExpression merged(node);
  mergeConnectedNetSegments(transaction, schematic, merged, toRemove,
                            replaced);  // can throw
  SI_NetSegment* segment =
      ProjectLoader::createSchematicNetSegment(schematic, merged);  // can throw
  QSet<ComponentSignalInstance*> signalsToConnect;
  for (SI_NetLine* netline : segment->getNetLines()) {
    for (SI_NetLineAnchor* anchor : {&netline->getP1(), &netline->getP2()}) {
      if (SI_SymbolPin* pin = dynamic_cast<SI_SymbolPin*>(anchor)) {
        if (!pin->getCompSigInstNetSignal()) {
          signalsToConnect.insert(&pin->getComponentSignalInstance());
        }
      }
    }
  }
  for (ComponentSignalInstance* sig : signalsToConnect) {
    transaction.append(new CmdCompSigInstSetNetSignal(
        *sig, &segment->getNetSignal()));  // can throw
  }
  // Note: Pins connected to another net are rejected by the core.
  transaction.append(new CmdSchematicNetSegmentAdd(*segment));  // can throw
  return segment;
}

static void addPolygon(UndoStackTransaction& transaction, Schematic& schematic,
                       const SExpression& node) {
  const Polygon polygon(node);  // can throw
  if (schematic.getPolygons().contains(polygon.getUuid())) {
    throw RpcInvalidArgs(QString("The polygon '%1' exists already.")
                             .arg(polygon.getUuid().toStr()));
  }
  transaction.append(new CmdSchematicPolygonAdd(
      *new SI_Polygon(schematic, polygon)));  // can throw
}

static void addText(UndoStackTransaction& transaction, Schematic& schematic,
                    const SExpression& node) {
  const Text text(node);  // can throw
  if (schematic.getTexts().contains(text.getUuid())) {
    throw RpcInvalidArgs(
        QString("The text '%1' exists already.").arg(text.getUuid().toStr()));
  }
  transaction.append(
      new CmdSchematicTextAdd(*new SI_Text(schematic, text)));  // can throw
}

/// Find an item to remove and add it to the items.
static bool addItemToRemove(Schematic& schematic, const Uuid& uuid,
                            CmdRemoveSelectedSchematicItems::Items& items) {
  if (SI_Symbol* symbol = schematic.getSymbols().value(uuid)) {
    items.symbols.insert(symbol);
    return true;
  }
  if (SI_Polygon* polygon = schematic.getPolygons().value(uuid)) {
    items.polygons.insert(polygon);
    return true;
  }
  if (SI_Text* text = schematic.getTexts().value(uuid)) {
    items.texts.insert(text);
    return true;
  }
  if (SI_NetSegment* segment = schematic.getNetSegments().value(uuid)) {
    for (SI_NetPoint* obj : segment->getNetPoints()) {
      items.netpoints.insert(obj);
    }
    for (SI_NetLine* obj : segment->getNetLines()) {
      items.netlines.insert(obj);
    }
    for (SI_NetLabel* obj : segment->getNetLabels()) {
      items.netlabels.insert(obj);
    }
    return true;
  }
  for (SI_NetSegment* segment : schematic.getNetSegments()) {
    if (SI_NetPoint* obj = segment->getNetPoints().value(uuid)) {
      items.netpoints.insert(obj);
      return true;
    }
    if (SI_NetLine* obj = segment->getNetLines().value(uuid)) {
      items.netlines.insert(obj);
      return true;
    }
    if (SI_NetLabel* obj = segment->getNetLabels().value(uuid)) {
      items.netlabels.insert(obj);
      return true;
    }
  }
  return false;
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void SchematicEditorRpc::create(GuiApplication& app,
                                RpcObjectRegistry& registry,
                                RpcRequest& request) {
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Project& project = editor.getProject();
  const ElementName name = getArg<ElementName>(request, "name");
  const bool show = getOptionalArg<bool>(request, "show").value_or(true);

  // Same as ProjectEditor::execNewSheetDialog().
  const QString dirName = FilePath::cleanFileName(
      *name, FilePath::ReplaceSpaces | FilePath::ToLowerCase);
  if (dirName.isEmpty()) {
    throw RpcInvalidArgs(QString("Invalid name: '%1'").arg(*name));
  }
  const int index = project.getSchematics().count();
  editor.getUndoStack().execCmd(
      new CmdSchematicAdd(project, dirName, name));  // can throw
  auto schematicEditor = editor.getSchematics().value(index);
  if (!schematicEditor) throw RpcInternalError();
  if (show) {
    if (auto window = app.getCurrentWindow()) {
      window->openSchematicTab(editor.getUiIndex(),
                               schematicEditor->getUiIndex());
    }
  }
  request.send(summary(*schematicEditor, registry));
}

void SchematicEditorRpc::get(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  QVariantMap result = summary(editor, registry);
  result.insert("content", toVariant(editor.getSchematic().serialize()));
  request.send(result);
}

void SchematicEditorRpc::remove(GuiApplication& app,
                                RpcObjectRegistry& registry,
                                RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  ProjectEditor& prjEditor = editor.getProjectEditor();
  prjEditor.getUndoStack().execCmd(new CmdSchematicRemove(
      prjEditor.getProject(), editor.getSchematic()));  // can throw
  request.send();
}

void SchematicEditorRpc::edit(GuiApplication& app, RpcObjectRegistry& registry,
                              RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  Schematic& schematic = editor.getSchematic();
  const EditArgs args = getEditArgs(request);
  const bool simplify =
      getOptionalArg<bool>(request, "simplify").value_or(false);
  if (args.isEmpty()) {
    request.send();
    return;
  }

  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Edit Schematic"));
  CmdRemoveSelectedSchematicItems::Items itemsToRemove;
  QSet<SI_NetSegment*> addedSegments;
  QSet<Uuid> replacedSegments;
  applyEditArgs(
      args,
      [&](const SExpression& node) {
        const QString& type = node.getName();
        if (type == "netsegment") {
          addedSegments.insert(addNetSegment(transaction, schematic, node,
                                             args.remove, replacedSegments));
        } else if (type == "polygon") {
          addPolygon(transaction, schematic, node);
        } else if (type == "text") {
          addText(transaction, schematic, node);
        } else {
          throwUnsupportedItem(node);
        }
      },
      [&](const SExpression& node) {
        const QString& type = node.getName();
        const Uuid uuid = getSExprUuid(node);
        if (type == "polygon") {
          if (SI_Polygon* obj = schematic.getPolygons().value(uuid)) {
            transaction.append(new CmdSchematicPolygonRemove(*obj));
            addPolygon(transaction, schematic, node);
            return true;
          }
          return false;
        } else if (type == "text") {
          if (SI_Text* obj = schematic.getTexts().value(uuid)) {
            transaction.append(new CmdSchematicTextRemove(*obj));
            addText(transaction, schematic, node);
            return true;
          }
          return false;
        } else {
          throwUnsupportedItem(node);
        }
      },
      [&](const Uuid& uuid) {
        return replacedSegments.contains(uuid) ||
            addItemToRemove(schematic, uuid, itemsToRemove);
      });
  // Removing is done at the end in a single command, after all additions
  // (so pins connected by new net segments are not disconnected).
  QSet<SI_NetSegment*> touchedSegments = addedSegments;
  if (!args.remove.isEmpty()) {
    auto cmd = std::make_unique<CmdRemoveSelectedSchematicItems>(schematic,
                                                                 itemsToRemove);
    auto cmdPtr = cmd.get();
    transaction.append(cmd.release());  // can throw
    touchedSegments += cmdPtr->getModifiedNetSegments();
  }
  if (simplify) {
    // Clean up the modified net segments like the wire tool does (merge
    // junctions, remove zero-length lines, ...).
    QSet<SI_NetSegment*> segments;
    for (SI_NetSegment* segment : touchedSegments) {
      if (segment->isAddedToSchematic()) {
        segments.insert(segment);
      }
    }
    if (!segments.isEmpty()) {
      transaction.append(
          new CmdSimplifySchematicSegments(segments, {}));  // can throw
    }
  }
  transaction.commit();  // can throw
  request.send();
}

void SchematicEditorRpc::show(GuiApplication& app, RpcObjectRegistry& registry,
                              RpcRequest& request) {
  auto& editor = registry.getAs<SchematicEditor>(request.getArg("obj"));
  auto window = app.getCurrentWindow();
  if (!window) {
    throw RpcUnexpectedState("There is no window open.");
  }
  if (!window->openSchematicTab(editor.getProjectEditor().getUiIndex(),
                                editor.getUiIndex())) {
    throw RpcInternalError();
  }
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
