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
#include "schematiceditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../mainwindow.h"
#include "../../project/cmd/cmdcompsiginstsetnetsignal.h"
#include "../../project/cmd/cmdremoveschematicitems.h"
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
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/geometry/polygon.h>
#include <librepcb/core/geometry/text.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/circuit/componentsignalinstance.h>
#include <librepcb/core/project/circuit/netsignal.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/schematic/items/si_busjunction.h>
#include <librepcb/core/project/schematic/items/si_buslabel.h>
#include <librepcb/core/project/schematic/items/si_busline.h>
#include <librepcb/core/project/schematic/items/si_bussegment.h>
#include <librepcb/core/project/schematic/items/si_image.h>
#include <librepcb/core/project/schematic/items/si_netlabel.h>
#include <librepcb/core/project/schematic/items/si_netline.h>
#include <librepcb/core/project/schematic/items/si_netpoint.h>
#include <librepcb/core/project/schematic/items/si_netsegment.h>
#include <librepcb/core/project/schematic/items/si_polygon.h>
#include <librepcb/core/project/schematic/items/si_symbol.h>
#include <librepcb/core/project/schematic/items/si_symbolpin.h>
#include <librepcb/core/project/schematic/items/si_text.h>
#include <librepcb/core/project/schematic/schematic.h>
#include <librepcb/core/utils/scopeguard.h>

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

/// Create a net segment from an S-expression, without adding it to the
/// schematic (same as ProjectLoader::loadSchematicNetSegment()).
static std::unique_ptr<SI_NetSegment> createNetSegment(
    Schematic& s, const SExpression& node) {
  const Uuid netSignalUuid = deserialize<Uuid>(node.getChild("net/@0"));
  NetSignal* netSignal =
      s.getProject().getCircuit().getNetSignals().value(netSignalUuid);
  if (!netSignal) {
    throw RuntimeError(
        __FILE__, __LINE__,
        QString("Inexistent net signal: '%1'").arg(netSignalUuid.toStr()));
  }
  auto netSegment = std::make_unique<SI_NetSegment>(
      s, deserialize<Uuid>(node.getChild("@0")), *netSignal);

  // Delete the created items on errors (as long as not added to the segment).
  QList<SI_NetPoint*> netPoints;
  QList<SI_NetLine*> netLines;
  auto sg = scopeGuard([&]() {
    qDeleteAll(netLines);
    qDeleteAll(netPoints);
  });

  // Load net points.
  foreach (const SExpression* child, node.getChildren("junction")) {
    SI_NetPoint* netpoint =
        new SI_NetPoint(*netSegment, deserialize<Uuid>(child->getChild("@0")),
                        Point(child->getChild("position")));
    netPoints.append(netpoint);
  }

  // Load net lines.
  foreach (const SExpression* child, node.getChildren("line")) {
    auto parseAnchor = [&](const SExpression& aNode) {
      const NetLineAnchor anchor(aNode);
      if (const std::optional<Uuid>& obj = anchor.tryGetJunction()) {
        foreach (SI_NetPoint* netPoint, netPoints) {
          if (netPoint->getUuid() == *obj) {
            return static_cast<SI_NetLineAnchor*>(netPoint);
          }
        }
        throw RuntimeError(
            __FILE__, __LINE__,
            QString("Net point '%1' does not exist in schematic.")
                .arg(obj->toStr()));
      } else if (const std::optional<NetLineAnchor::BusAnchor>& obj =
                     anchor.tryGetBusJunction()) {
        SI_BusSegment* segment = s.getBusSegments().value(obj->segment);
        if (!segment) {
          throw RuntimeError(
              __FILE__, __LINE__,
              QString("Bus segment '%1' does not exist in schematic.")
                  .arg(obj->segment.toStr()));
        }
        SI_NetLineAnchor* anchor = segment->getJunctions().value(obj->junction);
        if (!anchor) {
          throw RuntimeError(
              __FILE__, __LINE__,
              QString("Bus junction '%1:%2' does not exist in schematic.")
                  .arg(obj->segment.toStr(), obj->junction.toStr()));
        }
        return anchor;
      } else if (const std::optional<NetLineAnchor::PinAnchor>& obj =
                     anchor.tryGetPin()) {
        SI_Symbol* symbol = s.getSymbols().value(obj->symbol);
        if (!symbol) {
          throw RuntimeError(__FILE__, __LINE__,
                             QString("Symbol '%1' does not exist in schematic.")
                                 .arg(obj->symbol.toStr()));
        }
        SI_NetLineAnchor* anchor = symbol->getPin(obj->pin);
        if (!anchor) {
          throw RuntimeError(
              __FILE__, __LINE__,
              QString("Symbol pin '%1:%2' does not exist in schematic.")
                  .arg(obj->symbol.toStr(), obj->pin.toStr()));
        }
        return anchor;
      } else {
        throw RuntimeError(
            __FILE__, __LINE__,
            QString("Unknown net line anchor in net segment '%1'.")
                .arg(netSegment->getUuid().toStr()));
      }
    };
    SI_NetLine* netLine = new SI_NetLine(
        *netSegment, deserialize<Uuid>(child->getChild("@0")),
        *parseAnchor(child->getChild("from")),
        *parseAnchor(child->getChild("to")),
        deserialize<UnsignedLength>(child->getChild("width/@0")));
    netLines.append(netLine);
  }

  // Add net points & net lines.
  netSegment->addNetPointsAndNetLines(netPoints, netLines);
  sg.dismiss();

  // Load net labels.
  foreach (const SExpression* child, node.getChildren("label")) {
    auto netLabel =
        std::make_unique<SI_NetLabel>(*netSegment, NetLabel(*child));
    netSegment->addNetLabel(*netLabel);  // can throw
    std::ignore = netLabel.release();  // Now owned by the net segment.
  }
  return netSegment;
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
    for (const char* end : {"from", "to"}) {
      const SExpression* sym = line->tryGetChild(QString(end) % "/symbol/@0");
      const SExpression* pin = line->tryGetChild(QString(end) % "/pin/@0");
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
      for (const char* type : {"junction", "line", "label"}) {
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
  const Uuid uuid = deserialize<Uuid>(node.getChild("@0"));
  if (schematic.getNetSegments().contains(uuid)) {
    throw RpcInvalidArgs(
        QString("The net segment '%1' exists already.").arg(uuid.toStr()));
  }
  SExpression merged(node);
  mergeConnectedNetSegments(transaction, schematic, merged, toRemove,
                            replaced);  // can throw
  std::unique_ptr<SI_NetSegment> segment =
      createNetSegment(schematic, merged);  // can throw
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
  return segment.release();  // Now owned by the schematic.
}

static void addPolygon(UndoStackTransaction& transaction, Schematic& schematic,
                       const SExpression& node) {
  Polygon polygon(node);  // can throw
  sanitizeItem(polygon, LayerScope::Schematic);  // can throw
  if (schematic.getPolygons().contains(polygon.getUuid())) {
    throw RpcInvalidArgs(QString("The polygon '%1' exists already.")
                             .arg(polygon.getUuid().toStr()));
  }
  auto obj = std::make_unique<SI_Polygon>(schematic, polygon);
  transaction.append(new CmdSchematicPolygonAdd(*obj));  // can throw
  std::ignore = obj.release();  // Now owned by the schematic.
}

static void addText(UndoStackTransaction& transaction, Schematic& schematic,
                    const SExpression& node) {
  Text text(node);  // can throw
  sanitizeItem(text, LayerScope::Schematic);  // can throw
  if (schematic.getTexts().contains(text.getUuid())) {
    throw RpcInvalidArgs(
        QString("The text '%1' exists already.").arg(text.getUuid().toStr()));
  }
  auto obj = std::make_unique<SI_Text>(schematic, text);
  transaction.append(new CmdSchematicTextAdd(*obj));  // can throw
  std::ignore = obj.release();  // Now owned by the schematic.
}

/// Get the UUIDs of all items of a schematic, see checkUuidsUnique().
static QHash<Uuid, Uuid> getAllUuids(const Schematic& schematic) {
  QHash<Uuid, Uuid> uuids;
  for (const SI_Symbol* symbol : schematic.getSymbols()) {
    uuids.insert(symbol->getUuid(), symbol->getUuid());
    for (const SI_Text* text : symbol->getTexts()) {
      uuids.insert(text->getUuid(), symbol->getUuid());
    }
  }
  for (const SI_Polygon* obj : schematic.getPolygons()) {
    uuids.insert(obj->getUuid(), obj->getUuid());
  }
  for (const SI_Text* obj : schematic.getTexts()) {
    uuids.insert(obj->getUuid(), obj->getUuid());
  }
  for (const SI_Image* obj : schematic.getImages()) {
    uuids.insert(obj->getUuid(), obj->getUuid());
  }
  for (const SI_BusSegment* segment : schematic.getBusSegments()) {
    const Uuid& uuid = segment->getUuid();
    uuids.insert(uuid, uuid);
    for (const auto* obj : segment->getJunctions()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getLines()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getLabels()) {
      uuids.insert(obj->getUuid(), uuid);
    }
  }
  for (const SI_NetSegment* segment : schematic.getNetSegments()) {
    const Uuid& uuid = segment->getUuid();
    uuids.insert(uuid, uuid);
    for (const auto* obj : segment->getNetPoints()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getNetLines()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getNetLabels()) {
      uuids.insert(obj->getUuid(), uuid);
    }
  }
  return uuids;
}

/// Find an item to remove and add it to the items.
static bool addItemToRemove(Schematic& schematic, const Uuid& uuid,
                            SchematicItemsToRemove& items) {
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

void SchematicEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Write);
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
    if (auto window = ctx.app.getCurrentWindow()) {
      window->openSchematicTab(editor.getUiIndex(),
                               schematicEditor->getUiIndex());
    }
  }
  request.send(schematicEditorSummary(*schematicEditor, ctx.registry));
}

void SchematicEditorUnstableRpc::get(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<SchematicEditor>(ctx, request, RpcLevel::Read);
  Schematic& schematic = editor.getSchematic();
  schematic.save();  // can throw
  QVariantMap result = schematicEditorSummary(editor, ctx.registry);
  result.insert("content",
                toVariant(*SExpression::parse(
                    schematic.getDirectory().read("schematic.lp"),
                    schematic.getDirectory().getAbsPath("schematic.lp"))));
  request.send(result);
}

void SchematicEditorUnstableRpc::remove(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<SchematicEditor>(ctx, request, RpcLevel::Write);
  ProjectEditor& prjEditor = editor.getProjectEditor();
  prjEditor.getUndoStack().execCmd(new CmdSchematicRemove(
      prjEditor.getProject(), editor.getSchematic()));  // can throw
  request.send();
}

void SchematicEditorUnstableRpc::edit(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<SchematicEditor>(ctx, request, RpcLevel::Write);
  Schematic& schematic = editor.getSchematic();
  const EditArgs args = getEditArgs(request);
  if (args.isEmpty()) {
    request.send();
    return;
  }
  checkUuidsUnique(args, getAllUuids(schematic),
                   {"junction", "line", "label"});  // can throw

  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Edit Schematic"));
  SchematicItemsToRemove itemsToRemove;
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
        const Uuid uuid = deserialize<Uuid>(node.getChild("@0"));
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
    auto cmd = createRemoveSchematicItemsCmd(schematic, itemsToRemove);
    auto cmdPtr = cmd.get();
    if (transaction.append(cmd.release())) {  // can throw
      // Only valid if the command did something (deleted otherwise).
      touchedSegments += cmdPtr->getModifiedNetSegments();
    }
  }
  // Clean up the modified net segments like the wire tool does (merge
  // junctions, remove zero-length lines, ...).
  QSet<SI_NetSegment*> segments;
  for (SI_NetSegment* segment : std::as_const(touchedSegments)) {
    if (segment->isAddedToSchematic()) {
      segments.insert(segment);
    }
  }
  if (!segments.isEmpty()) {
    transaction.append(
        new CmdSimplifySchematicSegments(segments, {}));  // can throw
  }
  transaction.commit();  // can throw
  request.send();
}

void SchematicEditorUnstableRpc::show(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<SchematicEditor>(ctx, request, RpcLevel::Read);
  auto window = ctx.app.getCurrentWindow();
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
