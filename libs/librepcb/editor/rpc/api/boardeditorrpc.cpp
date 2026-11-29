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
#include "boardeditorrpc.h"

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
#include "../rpcnotification.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcedithelpers.h"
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
#include <librepcb/core/project/circuit/componentsignalinstance.h>
#include <librepcb/core/project/circuit/netsignal.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/projectloader.h>
#include <librepcb/core/types/layer.h>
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

static QVariantMap summary(BoardEditor& obj, RpcObjectRegistry& registry) {
  Board& board = obj.getBoard();
  return {
      {"obj", registry.getHandle(obj)},
      {"uuid", toVariant(board.getUuid())},
      {"name", *board.getName()},
  };
}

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
      {"uuid", toVariant(pad.getUuid())},
      {"device",
       pad.getDevice() ? toVariant(pad.getDevice()->getComponentInstanceUuid())
                       : QVariant()},
      {"package_pad", pkgPad ? toVariant(pkgPad->getUuid()) : QVariant()},
      {"name", pkgPad ? *pkgPad->getName() : QString()},
      {"signal_name",
       cmpSig ? QVariant(*cmpSig->getCompSignal().getName()) : QVariant()},
      {"net", net ? toVariant(net->getUuid()) : QVariant()},
      {"position", toVariant(pad.getPosition())},
      {"rotation", toVariant(pad.getRotation())},
      {"mirror", pad.getMirrored()},
      {"geometries", geometries},
  };
}

/// Merge the existing net segments which have traces attached to pads also
/// used by traces of a new net segment into the new segment, since all
/// traces of a pad must be in the same segment. The merged segments are
/// removed.
static void mergeConnectedNetSegments(UndoStackTransaction& transaction,
                                      Board& board, SExpression& node) {
  QList<BI_NetSegment*> segments;
  for (const SExpression* trace : node.getChildren("trace")) {
    for (const QString end : {"from", "to"}) {
      const SExpression* dev = trace->tryGetChild(end % "/device/@0");
      const SExpression* pad = trace->tryGetChild(end % "/pad/@0");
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
    for (const QString type : {"pad", "via", "junction", "trace"}) {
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
  const Uuid uuid = getSExprUuid(node);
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
    BI_NetSegment* segment =
        ProjectLoader::createBoardNetSegment(board, merged);  // can throw
    transaction.append(new CmdBoardNetSegmentAdd(*segment));  // can throw
    return segment;
  } else if (type == "plane") {
    checkUnique(board.getPlanes().contains(uuid));
    transaction.append(new CmdBoardPlaneAdd(
        *ProjectLoader::createBoardPlane(board, node)));  // can throw
  } else if (type == "zone") {
    checkUnique(board.getZones().contains(uuid));
    const BoardZoneData data(node);  // can throw
    transaction.append(new CmdBoardZoneAdd(*new BI_Zone(board, data)));
  } else if (type == "polygon") {
    checkUnique(board.getPolygons().contains(uuid));
    const BoardPolygonData data(node);  // can throw
    transaction.append(new CmdBoardPolygonAdd(*new BI_Polygon(board, data)));
  } else if (type == "stroke_text") {
    checkUnique(board.getStrokeTexts().contains(uuid));
    const BoardStrokeTextData data(node);  // can throw
    transaction.append(
        new CmdBoardStrokeTextAdd(*new BI_StrokeText(board, data)));
  } else if (type == "hole") {
    checkUnique(board.getHoles().contains(uuid));
    const BoardHoleData data(node);  // can throw
    transaction.append(new CmdBoardHoleAdd(*new BI_Hole(board, data)));
  } else {
    throwUnsupportedItem(node);
  }
  return nullptr;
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
    const BoardStrokeTextData data(node);  // can throw
    if (device.getStrokeTexts().contains(data.getUuid())) {
      throw RpcInvalidArgs(
          QString("The item '%1' exists already.").arg(data.getUuid().toStr()));
    }
    transaction.append(
        new CmdDeviceStrokeTextAdd(device, *new BI_StrokeText(board, data)));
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
        if (!remove(getSExprUuid(node))) {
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

void BoardEditorRpc::create(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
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
    if (auto window = app.getCurrentWindow()) {
      window->openBoard2dTab(editor.getUiIndex(), boardEditor->getUiIndex());
    }
  }
  request.send(summary(*boardEditor, registry));
}

void BoardEditorRpc::get(GuiApplication& app, RpcObjectRegistry& registry,
                         RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
  QVariantMap result = summary(editor, registry);
  result.insert("content", toVariant(editor.getBoard().serialize()));
  request.send(result);
}

void BoardEditorRpc::set(GuiApplication& app, RpcObjectRegistry& registry,
                         RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
  Board& board = editor.getBoard();
  auto cmd = std::make_unique<CmdBoardEdit>(board);
  if (auto v = getOptionalArg<ElementName>(request, "name")) {
    cmd->setName(*v);
  }
  if (auto v = getOptionalArg<qint64>(request, "inner_layers")) {
    if ((*v < 0) || (*v > Layer::innerCopperCount())) {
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
  if (auto node = getOptionalSExprArg(request, "design_rules")) {
    cmd->setDesignRules(BoardDesignRules(*node));  // can throw
  }
  if (auto node = getOptionalSExprArg(request, "drc_settings")) {
    cmd->setDrcSettings(BoardDesignRuleCheckSettings(*node));  // can throw
  }
  editor.getProjectEditor().getUndoStack().execCmd(cmd.release());
  request.send();
}

void BoardEditorRpc::remove(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
  editor.getProjectEditor().getUndoStack().execCmd(
      new CmdBoardRemove(editor.getBoard()));  // can throw
  request.send();
}

void BoardEditorRpc::edit(GuiApplication& app, RpcObjectRegistry& registry,
                          RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
  Board& board = editor.getBoard();
  const auto deviceUuid = getOptionalArg<Uuid>(request, "device");
  const bool simplify =
      getOptionalArg<bool>(request, "simplify").value_or(false);
  EditArgs args = getEditArgs(request);
  if (args.isEmpty()) {
    request.send();
    return;
  }

  UndoStackTransaction transaction(editor.getProjectEditor().getUndoStack(),
                                   tr("Edit Board"));
  if (deviceUuid) {
    BI_Device* device = board.getDeviceInstances().value(*deviceUuid);
    if (!device) {
      throw RpcInvalidArgs(QString("Device '%1' does not exist on the board.")
                               .arg(deviceUuid->toStr()));
    }
    editDeviceTexts(transaction, board, *device, args);
  } else {
    // Removing is done first in a single command, so removed net segments
    // do not block adding new traces to their pads.
    QList<BI_NetSegment*> touchedSegments;
    if (!args.remove.isEmpty()) {
      auto cmdRemove = std::make_unique<CmdRemoveBoardItems>(board);
      for (const Uuid& uuid : args.remove) {
        if (!addItemToRemove(board, uuid, *cmdRemove)) {
          throwUnknownItem(uuid);
        }
      }
      auto cmdRemovePtr = cmdRemove.get();
      transaction.append(cmdRemove.release());  // can throw
      touchedSegments += cmdRemovePtr->getModifiedNetSegments();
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
                                       getSExprUuid(node), *cmd)) {
            return false;
          }
          transaction.append(cmd.release());  // can throw
          if (BI_NetSegment* segment = addItem(transaction, board, node)) {
            touchedSegments.append(segment);
          }
          return true;
        },
        [&](const Uuid&) { return false; });
    if (simplify) {
      // Clean up the modified net segments like the trace tool does (merge
      // junctions, remove zero-length traces, ...).
      QList<BI_NetSegment*> segments;
      for (BI_NetSegment* segment : touchedSegments) {
        if (segment->isAddedToBoard() && (!segments.contains(segment))) {
          segments.append(segment);
        }
      }
      if (!segments.isEmpty()) {
        transaction.append(
            new CmdSimplifyBoardNetSegments(segments));  // can throw
      }
    }
  }
  transaction.commit();  // can throw
  request.send();
}

void BoardEditorRpc::get_pads(GuiApplication& app, RpcObjectRegistry& registry,
                              RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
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

void BoardEditorRpc::get_airwires(GuiApplication& app,
                                  RpcObjectRegistry& registry,
                                  RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
  Board& board = editor.getBoard();
  board.forceAirWiresRebuild();
  QVariantList airwires;
  for (const BI_AirWire* airwire : board.getAirWires()) {
    airwires.append(QVariantMap{
        {"net", toVariant(airwire->getNetSignal().getUuid())},
        {"from", toVariant(airwire->getP1().getPosition())},
        {"to", toVariant(airwire->getP2().getPosition())},
    });
  }
  request.send({{"airwires", airwires}});
}

void BoardEditorRpc::rebuild_planes(GuiApplication& app,
                                    RpcObjectRegistry& registry,
                                    RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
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

void BoardEditorRpc::show(GuiApplication& app, RpcObjectRegistry& registry,
                          RpcRequest& request) {
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
  const bool view3d = getOptionalArg<bool>(request, "view_3d").value_or(false);
  auto window = app.getCurrentWindow();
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

void BoardEditorRpc::order(GuiApplication& app, RpcObjectRegistry& registry,
                           RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<BoardEditor>(request.getArg("obj"));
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
  auto startUpload = [editorPtr, &request, openBrowser]() {
    if (editorPtr) {
      request.send(RpcNotification().message("Uploading project..."));
      editorPtr->startOrderPcbUpload(openBrowser);
    }
  };
  QObject::connect(&editor, &BoardEditor::orderPcbPrepared, &request,
                   [&request, startUpload](const QString& errorMsg) {
                     if (errorMsg.isEmpty()) {
                       startUpload();
                     } else {
                       request.send(RpcCommandFailed(errorMsg));
                     }
                   });
  QObject::connect(
      &editor, &BoardEditor::orderPcbUploadFinished, &request,
      [&request](const QUrl& redirectUrl, const QString& errorMsg) {
        if (errorMsg.isEmpty()) {
          request.send({{"redirect_url", redirectUrl.toString()}});
        } else {
          request.send(RpcCommandFailed(errorMsg));
        }
      });
  if (editor.isOrderPcbReadyForUpload()) {
    startUpload();
  } else {
    editor.prepareOrderPcb();
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
