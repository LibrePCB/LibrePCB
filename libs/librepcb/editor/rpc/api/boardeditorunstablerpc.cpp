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
#include "boardeditorunstablerpc.h"

#include "../../guiapplication.h"
#include "../../mainwindow.h"
#include "../../project/board/boardeditor.h"
#include "../../project/cmd/cmdboardadd.h"
#include "../../project/cmd/cmdboardedit.h"
#include "../../project/cmd/cmdboardholeadd.h"
#include "../../project/cmd/cmdboardnetsegmentadd.h"
#include "../../project/cmd/cmdboardnetsegmentremove.h"
#include "../../project/cmd/cmdboardplaneadd.h"
#include "../../project/cmd/cmdboardpolygonadd.h"
#include "../../project/cmd/cmdboardremove.h"
#include "../../project/cmd/cmdboardstroketextadd.h"
#include "../../project/cmd/cmdboardzoneadd.h"
#include "../../project/cmd/cmddevicestroketextadd.h"
#include "../../project/cmd/cmddevicestroketextremove.h"
#include "../../project/cmd/cmdremoveboarditems.h"
#include "../../project/cmd/cmdsimplifyboardnetsegments.h"
#include "../../project/projecteditor.h"
#include "../../undostack.h"
#include "../rpccontext.h"
#include "../rpcnotification.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/geometry/padgeometry.h>
#include <librepcb/core/library/cmp/componentsignal.h>
#include <librepcb/core/library/pkg/packagepad.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/boarddesignrules.h>
#include <librepcb/core/project/board/boardholedata.h>
#include <librepcb/core/project/board/boardpolygondata.h>
#include <librepcb/core/project/board/boardstroketextdata.h>
#include <librepcb/core/project/board/boardzonedata.h>
#include <librepcb/core/project/board/drc/boarddesignrulechecksettings.h>
#include <librepcb/core/project/board/items/bi_airwire.h>
#include <librepcb/core/project/board/items/bi_device.h>
#include <librepcb/core/project/board/items/bi_hole.h>
#include <librepcb/core/project/board/items/bi_netline.h>
#include <librepcb/core/project/board/items/bi_netpoint.h>
#include <librepcb/core/project/board/items/bi_netsegment.h>
#include <librepcb/core/project/board/items/bi_pad.h>
#include <librepcb/core/project/board/items/bi_plane.h>
#include <librepcb/core/project/board/items/bi_polygon.h>
#include <librepcb/core/project/board/items/bi_stroketext.h>
#include <librepcb/core/project/board/items/bi_via.h>
#include <librepcb/core/project/board/items/bi_zone.h>
#include <librepcb/core/project/circuit/circuit.h>
#include <librepcb/core/project/circuit/componentsignalinstance.h>
#include <librepcb/core/project/circuit/netsignal.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/types/layer.h>
#include <librepcb/core/utils/scopeguard.h>
#include <librepcb/core/utils/transform.h>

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

static QVariantMap details(const BI_Pad& pad) {
  const Transform transform(pad);
  QVariantList geometries;
  for (auto it = pad.getGeometries().begin(); it != pad.getGeometries().end();
       ++it) {
    QVariantList outlines;
    QVariantList holes;
    for (const PadGeometry& geometry : it.value()) {
      for (const Path& outline : geometry.toOutlines()) {
        outlines.append(toVariant(transform.map(outline)));
      }
      for (const PadHole& hole : geometry.getHoles()) {
        holes.append(QVariantList{
            toVariant(*hole.getDiameter()),
            toVariant(*transform.map(hole.getPath())),
        });
      }
    }
    if (outlines.isEmpty() && holes.isEmpty()) {
      continue;  // Pad does not exist on this layer.
    }
    geometries.append(QVariantMap{
        {"layer", it.key()->getId()},
        {"outlines", outlines},
        {"holes", holes},
    });
  }
  const NetSignal* net = pad.getNetSignal();
  const PackagePad* pkgPad = pad.getLibPackagePad();
  const ComponentSignalInstance* cmpSig = pad.getComponentSignalInstance();
  return {
      {"uuid", pad.getUuid().toStr()},
      {"device",
       pad.getDevice()
           ? QVariant(pad.getDevice()->getComponentInstanceUuid().toStr())
           : QVariant()},
      {"package_pad",
       pkgPad ? QVariant(pkgPad->getUuid().toStr()) : QVariant()},
      {"name", pkgPad ? *pkgPad->getName() : QString()},
      {"signal_name",
       cmpSig ? QVariant(*cmpSig->getCompSignal().getName()) : QVariant()},
      {"net", net ? QVariant(net->getUuid().toStr()) : QVariant()},
      {"position", toVariant(pad.getPosition())},
      {"rotation", toVariant(pad.getRotation())},
      {"mirror", pad.getMirrored()},
      {"geometries", geometries},
  };
}

/// Create a net segment from an S-expression, without adding it to the
/// board (same as ProjectLoader::loadBoardNetSegment()).
static std::unique_ptr<BI_NetSegment> createNetSegment(
    Board& b, const SExpression& node) {
  const std::optional<Uuid> netSignalUuid =
      deserialize<std::optional<Uuid>>(node.getChild("net/@0"));
  NetSignal* netSignal = netSignalUuid
      ? b.getProject().getCircuit().getNetSignals().value(*netSignalUuid)
      : nullptr;
  if (netSignalUuid && (!netSignal)) {
    throw RuntimeError(
        __FILE__, __LINE__,
        QString("Inexistent net signal: '%1'").arg(netSignalUuid->toStr()));
  }
  auto netSegment = std::make_unique<BI_NetSegment>(
      b, deserialize<Uuid>(node.getChild("@0")), netSignal);

  // Delete the created items on errors (as long as not added to the segment).
  QList<BI_Pad*> pads;
  QList<BI_Via*> vias;
  QList<BI_NetPoint*> netPoints;
  QList<BI_NetLine*> netLines;
  auto sg = scopeGuard([&]() {
    qDeleteAll(netLines);
    qDeleteAll(netPoints);
    qDeleteAll(vias);
    qDeleteAll(pads);
  });

  // Load pads.
  foreach (const SExpression* child, node.getChildren("pad")) {
    BI_Pad* pad = new BI_Pad(*netSegment, BoardPadData(*child));
    pads.append(pad);
  }

  // Load vias.
  foreach (const SExpression* child, node.getChildren("via")) {
    BI_Via* via = new BI_Via(*netSegment, Via(*child));
    vias.append(via);
  }

  // Load net points.
  foreach (const SExpression* child, node.getChildren("junction")) {
    BI_NetPoint* netPoint =
        new BI_NetPoint(*netSegment, deserialize<Uuid>(child->getChild("@0")),
                        Point(child->getChild("position")));
    netPoints.append(netPoint);
  }

  // Load net lines.
  foreach (const SExpression* child, node.getChildren("trace")) {
    auto parseAnchor = [&](const SExpression& aNode) {
      const TraceAnchor anchor(aNode);
      if (const std::optional<Uuid>& obj = anchor.tryGetJunction()) {
        foreach (BI_NetPoint* netPoint, netPoints) {
          if (netPoint->getUuid() == *obj) {
            return static_cast<BI_NetLineAnchor*>(netPoint);
          }
        }
        throw RuntimeError(__FILE__, __LINE__,
                           QString("Net point '%1' does not exist in board.")
                               .arg(obj->toStr()));
      } else if (const std::optional<Uuid>& obj = anchor.tryGetVia()) {
        foreach (BI_Via* via, vias) {
          if (via->getUuid() == *obj) {
            return static_cast<BI_NetLineAnchor*>(via);
          }
        }
        throw RuntimeError(
            __FILE__, __LINE__,
            QString("Via '%1' does not exist in board.").arg(obj->toStr()));
      } else if (const std::optional<TraceAnchor::PadAnchor>& obj =
                     anchor.tryGetFootprintPad()) {
        BI_Device* device = b.getDeviceInstanceByComponentUuid(obj->device);
        if (!device) {
          throw RuntimeError(
              __FILE__, __LINE__,
              QString("Device instance '%1' does not exist in board.")
                  .arg(obj->device.toStr()));
        }
        BI_NetLineAnchor* anchor = device->getPad(obj->pad);
        if (!anchor) {
          throw RuntimeError(
              __FILE__, __LINE__,
              QString("Footprint pad '%1:%2' does not exist in board.")
                  .arg(obj->device.toStr(), obj->pad.toStr()));
        }
        return anchor;
      } else if (const std::optional<Uuid>& obj = anchor.tryGetPad()) {
        foreach (BI_Pad* pad, pads) {
          if (pad->getUuid() == *obj) {
            return static_cast<BI_NetLineAnchor*>(pad);
          }
        }
        throw RuntimeError(
            __FILE__, __LINE__,
            QString("Pad '%1' does not exist in board.").arg(obj->toStr()));
      } else {
        throw RuntimeError(
            __FILE__, __LINE__,
            QString("Unknown trace anchor in trace segment '%1'.")
                .arg(netSegment->getUuid().toStr()));
      }
    };
    BI_NetLine* netLine = new BI_NetLine(
        *netSegment, deserialize<Uuid>(child->getChild("@0")),
        *parseAnchor(child->getChild("from")),
        *parseAnchor(child->getChild("to")),
        deserialize<const Layer&>(child->getChild("layer/@0")),
        deserialize<PositiveLength>(child->getChild("width/@0")));
    netLines.append(netLine);
  }

  // Add vias, net points & net lines.
  netSegment->addElements(pads, vias, netPoints, netLines);
  sg.dismiss();
  return netSegment;
}

/// Create a plane from an S-expression, without adding it to the board (same
/// as ProjectLoader::loadBoardPlane()).
static std::unique_ptr<BI_Plane> createPlane(Board& b,
                                             const SExpression& node) {
  const std::optional<Uuid> netSignalUuid =
      deserialize<std::optional<Uuid>>(node.getChild("net/@0"));
  NetSignal* netSignal = netSignalUuid
      ? b.getProject().getCircuit().getNetSignals().value(*netSignalUuid)
      : nullptr;
  if (netSignalUuid && (!netSignal)) {
    throw RuntimeError(
        __FILE__, __LINE__,
        QString("Inexistent net signal: '%1'").arg(netSignalUuid->toStr()));
  }
  const Layer& layer = deserialize<const Layer&>(node.getChild("layer/@0"));
  if (!layer.isCopper()) {
    throw RpcInvalidArgs(
        QString("Planes can only be placed on copper layers, not on '%1'.")
            .arg(layer.getId()));
  }
  const Path outline = Path(node).cleaned();
  if (outline.getVertices().count() < 3) {
    throw RpcInvalidArgs(
        "A plane outline must consist of at least 3 distinct vertices.");
  }
  auto plane = std::make_unique<BI_Plane>(
      b, deserialize<Uuid>(node.getChild("@0")), layer, netSignal, outline);
  plane->setMinWidth(
      deserialize<UnsignedLength>(node.getChild("min_width/@0")));
  plane->setMinClearanceToCopper(
      deserialize<UnsignedLength>(node.getChild("min_copper_clearance/@0")));
  plane->setMinClearanceToBoard(
      deserialize<UnsignedLength>(node.getChild("min_board_clearance/@0")));
  plane->setMinClearanceToNpth(
      deserialize<UnsignedLength>(node.getChild("min_npth_clearance/@0")));
  plane->setKeepIslands(deserialize<bool>(node.getChild("keep_islands/@0")));
  plane->setPriority(deserialize<int>(node.getChild("priority/@0")));
  plane->setConnectStyle(
      deserialize<BI_Plane::ConnectStyle>(node.getChild("connect_style/@0")));
  plane->setThermalGap(
      deserialize<PositiveLength>(node.getChild("thermal_gap/@0")));
  plane->setThermalSpokeWidth(
      deserialize<PositiveLength>(node.getChild("thermal_spoke/@0")));
  return plane;
}

/// Merge the existing net segments which have traces attached to pads also
/// used by traces of a new net segment into the new segment, since all
/// traces of a pad must be in the same segment. The merged segments are
/// removed.
static void mergeConnectedNetSegments(UndoStackTransaction& transaction,
                                      Board& board, SExpression& node) {
  QList<BI_NetSegment*> segments;
  for (const SExpression* trace : node.getChildren("trace")) {
    for (const char* end : {"from", "to"}) {
      const SExpression* dev = trace->tryGetChild(QString(end) % "/device/@0");
      const SExpression* pad = trace->tryGetChild(QString(end) % "/pad/@0");
      if ((!dev) || (!pad)) continue;
      const BI_Device* device = board.getDeviceInstanceByComponentUuid(
          deserialize<Uuid>(*dev));  // can throw
      const BI_Pad* p =
          device ? device->getPad(deserialize<Uuid>(*pad)) : nullptr;
      BI_NetSegment* segment = p ? p->getNetSegmentOfLines() : nullptr;
      if (segment && (!segments.contains(segment))) {
        segments.append(segment);
      }
    }
  }
  for (BI_NetSegment* segment : segments) {
    std::unique_ptr<SExpression> existing =
        SExpression::createList("netsegment");
    segment->serialize(*existing);
    for (const char* type : {"pad", "via", "junction", "trace"}) {
      for (const SExpression* child : existing->getChildren(type)) {
        node.appendChild(std::make_unique<SExpression>(*child));
      }
    }
    transaction.append(new CmdBoardNetSegmentRemove(*segment));  // can throw
  }
}

/// Add a new board item (`device` items are not supported). Returns the
/// added net segment, if the item was a net segment.
static BI_NetSegment* addItem(UndoStackTransaction& transaction, Board& board,
                              const SExpression& node) {
  const QString& type = node.getName();
  const Uuid uuid = deserialize<Uuid>(node.getChild("@0"));
  auto checkUnique = [&](bool exists) {
    if (exists) {
      throw RpcInvalidArgs(
          QString("The item '%1' exists already.").arg(uuid.toStr()));
    }
  };
  if (type == "netsegment") {
    checkUnique(board.getNetSegments().contains(uuid));
    SExpression merged(node);
    mergeConnectedNetSegments(transaction, board, merged);  // can throw
    std::unique_ptr<BI_NetSegment> segment =
        createNetSegment(board, merged);  // can throw
    transaction.append(new CmdBoardNetSegmentAdd(*segment));  // can throw
    return segment.release();  // Now owned by the board.
  } else if (type == "plane") {
    checkUnique(board.getPlanes().contains(uuid));
    std::unique_ptr<BI_Plane> obj = createPlane(board, node);  // can throw
    transaction.append(new CmdBoardPlaneAdd(*obj));  // can throw
    std::ignore = obj.release();  // Now owned by the board.
  } else if (type == "zone") {
    checkUnique(board.getZones().contains(uuid));
    BoardZoneData data(node);  // can throw
    sanitizeItem(data);  // can throw
    auto obj = std::make_unique<BI_Zone>(board, data);
    transaction.append(new CmdBoardZoneAdd(*obj));  // can throw
    std::ignore = obj.release();  // Now owned by the board.
  } else if (type == "polygon") {
    checkUnique(board.getPolygons().contains(uuid));
    BoardPolygonData data(node);  // can throw
    sanitizeItem(data);  // can throw
    auto obj = std::make_unique<BI_Polygon>(board, data);
    transaction.append(new CmdBoardPolygonAdd(*obj));  // can throw
    std::ignore = obj.release();  // Now owned by the board.
  } else if (type == "stroke_text") {
    checkUnique(board.getStrokeTexts().contains(uuid));
    BoardStrokeTextData data(node);  // can throw
    sanitizeItem(data);  // can throw
    auto obj = std::make_unique<BI_StrokeText>(board, data);
    transaction.append(new CmdBoardStrokeTextAdd(*obj));  // can throw
    std::ignore = obj.release();  // Now owned by the board.
  } else if (type == "hole") {
    checkUnique(board.getHoles().contains(uuid));
    BoardHoleData data(node);  // can throw
    sanitizeItem(data);  // can throw
    auto obj = std::make_unique<BI_Hole>(board, data);
    transaction.append(new CmdBoardHoleAdd(*obj));  // can throw
    std::ignore = obj.release();  // Now owned by the board.
  } else {
    throwUnsupportedItem(node);
  }
  return nullptr;
}

/// Get the UUIDs of all items of a board, see checkUuidsUnique().
static QHash<Uuid, Uuid> getAllUuids(const Board& board) {
  QHash<Uuid, Uuid> uuids;
  for (const BI_Device* device : board.getDeviceInstances()) {
    const Uuid& uuid = device->getComponentInstanceUuid();
    uuids.insert(uuid, uuid);
    for (const BI_StrokeText* obj : device->getStrokeTexts()) {
      uuids.insert(obj->getData().getUuid(), uuid);
    }
  }
  for (const BI_NetSegment* segment : board.getNetSegments()) {
    const Uuid& uuid = segment->getUuid();
    uuids.insert(uuid, uuid);
    for (const auto* obj : segment->getPads()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getVias()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getNetPoints()) {
      uuids.insert(obj->getUuid(), uuid);
    }
    for (const auto* obj : segment->getNetLines()) {
      uuids.insert(obj->getUuid(), uuid);
    }
  }
  for (const BI_Plane* obj : board.getPlanes()) {
    uuids.insert(obj->getUuid(), obj->getUuid());
  }
  for (const BI_Zone* obj : board.getZones()) {
    uuids.insert(obj->getData().getUuid(), obj->getData().getUuid());
  }
  for (const BI_Polygon* obj : board.getPolygons()) {
    uuids.insert(obj->getData().getUuid(), obj->getData().getUuid());
  }
  for (const BI_StrokeText* obj : board.getStrokeTexts()) {
    uuids.insert(obj->getData().getUuid(), obj->getData().getUuid());
  }
  for (const BI_Hole* obj : board.getHoles()) {
    uuids.insert(obj->getData().getUuid(), obj->getData().getUuid());
  }
  return uuids;
}

/// Find a (top-level) board item of a specific type and add it to a remove
/// command. Returns false if not found.
static bool addTopLevelItemToRemove(Board& board, const QString& type,
                                    const Uuid& uuid,
                                    CmdRemoveBoardItems& cmd) {
  if (type == "netsegment") {
    if (BI_NetSegment* obj = board.getNetSegments().value(uuid)) {
      cmd.removeNetSegments({obj});
      return true;
    }
  } else if (type == "plane") {
    if (BI_Plane* obj = board.getPlanes().value(uuid)) {
      cmd.removePlanes({obj});
      return true;
    }
  } else if (type == "zone") {
    if (BI_Zone* obj = board.getZones().value(uuid)) {
      cmd.removeZones({obj});
      return true;
    }
  } else if (type == "polygon") {
    if (BI_Polygon* obj = board.getPolygons().value(uuid)) {
      cmd.removePolygons({obj});
      return true;
    }
  } else if (type == "stroke_text") {
    if (BI_StrokeText* obj = board.getStrokeTexts().value(uuid)) {
      cmd.removeStrokeTexts({obj});
      return true;
    }
  } else if (type == "hole") {
    if (BI_Hole* obj = board.getHoles().value(uuid)) {
      cmd.removeHoles({obj});
      return true;
    }
  }
  return false;
}

/// Find any board item to remove and add it to a remove command. Returns
/// false if not found.
static bool addItemToRemove(Board& board, const Uuid& uuid,
                            CmdRemoveBoardItems& cmd) {
  if (BI_Device* obj = board.getDeviceInstances().value(uuid)) {
    cmd.removeDeviceInstances({obj});
    return true;
  }
  for (const char* type :
       {"netsegment", "plane", "zone", "polygon", "stroke_text", "hole"}) {
    if (addTopLevelItemToRemove(board, QString(type), uuid, cmd)) {
      return true;
    }
  }
  for (BI_NetSegment* segment : board.getNetSegments()) {
    if (BI_Via* obj = segment->getVias().value(uuid)) {
      cmd.removeVias({obj});
      return true;
    }
    if (BI_NetLine* obj = segment->getNetLines().value(uuid)) {
      cmd.removeNetLines({obj});
      return true;
    }
    if (BI_NetPoint* obj = segment->getNetPoints().value(uuid)) {
      cmd.removeNetPoints({obj});
      return true;
    }
    if (BI_Pad* obj = segment->getPads().value(uuid)) {
      cmd.removeBoardPads({obj});
      return true;
    }
  }
  return false;
}

/// Edit the stroke texts of a device.
static void editDeviceTexts(UndoStackTransaction& transaction, Board& board,
                            BI_Device& device, const EditArgs& args) {
  auto add = [&](const SExpression& node) {
    if (node.getName() != "stroke_text") {
      throwUnsupportedItem(node);
    }
    BoardStrokeTextData data(node);  // can throw
    sanitizeItem(data);  // can throw
    if (device.getStrokeTexts().contains(data.getUuid())) {
      throw RpcInvalidArgs(
          QString("The item '%1' exists already.").arg(data.getUuid().toStr()));
    }
    auto obj = std::make_unique<BI_StrokeText>(board, data);
    transaction.append(new CmdDeviceStrokeTextAdd(device, *obj));  // can throw
    std::ignore = obj.release();  // Now owned by the board.
  };
  auto remove = [&](const Uuid& uuid) {
    if (BI_StrokeText* obj = device.getStrokeTexts().value(uuid)) {
      transaction.append(new CmdDeviceStrokeTextRemove(device, *obj));
      return true;
    }
    return false;
  };
  applyEditArgs(
      args, add,
      [&](const SExpression& node) {
        if (node.getName() != "stroke_text") {
          throwUnsupportedItem(node);
        }
        if (!remove(deserialize<Uuid>(node.getChild("@0")))) {
          return false;
        }
        add(node);
        return true;
      },
      remove);
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void BoardEditorUnstableRpc::create(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<ProjectEditor>(ctx, request, RpcLevel::Write);
  Project& project = editor.getProject();
  const ElementName name = getArg<ElementName>(request, "name");
  const bool show = getOptionalArg<bool>(request, "show").value_or(true);

  // Same as ProjectEditor::execNewBoardDialog().
  const QString dirName = FilePath::cleanFileName(
      *name, FilePath::ReplaceSpaces | FilePath::ToLowerCase);
  if (dirName.isEmpty()) {
    throw RpcInvalidArgs(QString("Invalid name: '%1'").arg(*name));
  }
  const int index = project.getBoards().count();
  editor.getUndoStack().execCmd(
      new CmdBoardAdd(project, dirName, name, nullptr));  // can throw
  auto boardEditor = editor.getBoards().value(index);
  if (!boardEditor) throw RpcInternalError();
  if (show) {
    if (auto window = ctx.app.getCurrentWindow()) {
      window->openBoard2dTab(editor.getUiIndex(), boardEditor->getUiIndex());
    }
  }
  request.send(boardEditorSummary(*boardEditor, ctx.registry));
}

void BoardEditorUnstableRpc::get(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Read);
  Board& board = editor.getBoard();
  board.save();  // can throw
  QVariantMap result = boardEditorSummary(editor, ctx.registry);
  result.insert("content",
                toVariant(*SExpression::parse(
                    board.getDirectory().read("board.lp"),
                    board.getDirectory().getAbsPath("board.lp"))));
  request.send(result);
}

void BoardEditorUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  Board& board = editor.getBoard();
  auto cmd = std::make_unique<CmdBoardEdit>(board);
  if (auto v = getOptionalArg<ElementName>(request, "name")) {
    cmd->setName(*v);
  }
  if (auto v = getOptionalArg<uint32_t>(request, "inner_layers")) {
    if (*v > static_cast<uint32_t>(Layer::innerCopperCount())) {
      throw RpcInvalidArgs(
          QString("The number of inner layers must be in the range 0..%1.")
              .arg(Layer::innerCopperCount()));
    }
    cmd->setInnerLayerCount(static_cast<int>(*v));
  }
  if (auto v = getOptionalArg<Length>(request, "thickness")) {
    if (*v <= 0) {
      throw RpcInvalidArgs("The PCB thickness must be greater than zero.");
    }
    cmd->setPcbThickness(PositiveLength(*v));
  }
  if (auto node = getOptionalArg<SExpression>(request, "design_rules")) {
    cmd->setDesignRules(BoardDesignRules(*node));  // can throw
  }
  if (auto node = getOptionalArg<SExpression>(request, "drc_settings")) {
    cmd->setDrcSettings(BoardDesignRuleCheckSettings(*node));  // can throw
  }
  editor.getProjectEditor().getUndoStack().execCmd(cmd.release());
  request.send();
}

void BoardEditorUnstableRpc::remove(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  editor.getProjectEditor().getUndoStack().execCmd(
      new CmdBoardRemove(editor.getBoard()));  // can throw
  request.send();
}

void BoardEditorUnstableRpc::edit(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  Board& board = editor.getBoard();
  const auto deviceUuid = getOptionalArg<Uuid>(request, "device");
  EditArgs args = getEditArgs(request);
  if (args.isEmpty()) {
    request.send();
    return;
  }
  checkUuidsUnique(args, getAllUuids(board),
                   {"pad", "via", "junction", "trace"});  // can throw

  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Edit Board"));
  if (deviceUuid) {
    if (BI_Device* device = board.getDeviceInstances().value(*deviceUuid)) {
      editDeviceTexts(transaction, board, *device, args);
    } else {
      throw RpcInvalidArgs(QString("Device '%1' does not exist on the board.")
                               .arg(deviceUuid->toStr()));
    }
  } else {
    // Removing is done first in a single command, so removed net segments
    // do not block adding new traces to their pads.
    QList<BI_NetSegment*> touchedSegments;
    if (!args.remove.isEmpty()) {
      auto cmdRemove = std::make_unique<CmdRemoveBoardItems>(board);
      for (const Uuid& uuid : std::as_const(args.remove)) {
        if (!addItemToRemove(board, uuid, *cmdRemove)) {
          throwUnknownItem(uuid);
        }
      }
      auto cmdRemovePtr = cmdRemove.get();
      if (transaction.append(cmdRemove.release())) {  // can throw
        // Only valid if the command did something (deleted otherwise).
        touchedSegments += cmdRemovePtr->getModifiedNetSegments();
      }
      args.remove.clear();
    }
    applyEditArgs(
        args,
        [&](const SExpression& node) {
          if (BI_NetSegment* segment = addItem(transaction, board, node)) {
            touchedSegments.append(segment);
          }
        },
        [&](const SExpression& node) {
          auto cmd = std::make_unique<CmdRemoveBoardItems>(board);
          if (!addTopLevelItemToRemove(board, node.getName(),
                                       deserialize<Uuid>(node.getChild("@0")),
                                       *cmd)) {
            return false;
          }
          transaction.append(cmd.release());  // can throw
          if (BI_NetSegment* segment = addItem(transaction, board, node)) {
            touchedSegments.append(segment);
          }
          return true;
        },
        [&](const Uuid&) { return false; });
    // Clean up the modified net segments like the trace tool does (merge
    // junctions, remove zero-length traces, ...).
    QList<BI_NetSegment*> segments;
    for (BI_NetSegment* segment : std::as_const(touchedSegments)) {
      if (segment->isAddedToBoard() && (!segments.contains(segment))) {
        segments.append(segment);
      }
    }
    if (!segments.isEmpty()) {
      transaction.append(
          new CmdSimplifyBoardNetSegments(segments));  // can throw
    }
  }
  transaction.commit();  // can throw
  request.send();
}

void BoardEditorUnstableRpc::get_pads(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Read);
  Board& board = editor.getBoard();
  QVariantList pads;
  for (const BI_Device* device : board.getDeviceInstances()) {
    for (const BI_Pad* pad : device->getPads()) {
      pads.append(details(*pad));
    }
  }
  for (const BI_NetSegment* segment : board.getNetSegments()) {
    for (const BI_Pad* pad : segment->getPads()) {
      pads.append(details(*pad));
    }
  }
  request.send({{"pads", pads}});
}

void BoardEditorUnstableRpc::get_airwires(RpcContext& ctx,
                                          RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Read);
  Board& board = editor.getBoard();
  board.forceAirWiresRebuild();
  const QList<BI_AirWire*> boardAirWires = board.getAirWires();
  QVariantList airwires;
  for (const BI_AirWire* airwire : boardAirWires) {
    airwires.append(QVariantMap{
        {"net", airwire->getNetSignal().getUuid().toStr()},
        {"from", toVariant(airwire->getP1().getPosition())},
        {"to", toVariant(airwire->getP2().getPosition())},
    });
  }
  request.send({{"airwires", airwires}});
}

void BoardEditorUnstableRpc::rebuild_planes(RpcContext& ctx,
                                            RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Read);
  editor.startPlanesRebuild(true);
  if (!editor.isRebuildingPlanes()) {
    request.send();
    return;
  }
  request.makeAsync(editor);
  QPointer<BoardEditor> editorPtr(&editor);
  QObject::connect(&editor, &BoardEditor::planesRebuildStatusChanged, &request,
                   [editorPtr, &request]() {
                     if (editorPtr && (!editorPtr->isRebuildingPlanes())) {
                       request.send();
                     }
                   });
}

void BoardEditorUnstableRpc::show(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Read);
  const bool view3d = getOptionalArg<bool>(request, "view_3d").value_or(false);
  auto window = ctx.app.getCurrentWindow();
  if (!window) {
    throw RpcUnexpectedState("There is no window open.");
  }
  const int projectIndex = editor.getProjectEditor().getUiIndex();
  if (view3d) {
    window->openBoard3dTab(projectIndex, editor.getUiIndex());
  } else {
    window->openBoard2dTab(projectIndex, editor.getUiIndex());
  }
  request.send();
}

void BoardEditorUnstableRpc::order(RpcContext& ctx, RpcRequest& request) {
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  const bool openBrowser =
      getOptionalArg<bool>(request, "open_browser").value_or(true);
  if (editor.isOrderPcbUploadInProgress()) {
    throw RpcUnexpectedState("An upload is already in progress.");
  }

  // Same as the order panel: Request the server information (if not done
  // yet), then upload the project.
  request.makeAsync(editor);
  request.send(RpcNotification().message("Preparing upload..."));
  QPointer<BoardEditor> editorPtr(&editor);
  auto startUpload = [editorPtr, &request, openBrowser](const QString& error) {
    if (!error.isEmpty()) {
      request.send(RpcCommandFailed(error));
    } else if (editorPtr) {
      request.send(RpcNotification().message("Uploading project..."));
      editorPtr->startOrderPcbUpload(openBrowser);
    }
  };
  QObject::connect(&editor, &BoardEditor::orderPcbPrepared, &request,
                   startUpload);
  QObject::connect(
      &editor, &BoardEditor::orderPcbUploadFinished, &request,
      [&request](const QUrl& redirectUrl, const QString& errorMsg) {
        if (errorMsg.isEmpty()) {
          request.send({{"redirect_url", redirectUrl.toString()}});
        } else {
          request.send(RpcCommandFailed(errorMsg));
        }
      });
  if (const std::optional<QString> result = editor.prepareOrderPcb()) {
    startUpload(*result);
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
