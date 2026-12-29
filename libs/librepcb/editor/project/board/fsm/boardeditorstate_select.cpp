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
#include "boardeditorstate_select.h"

#include "../../../dialogs/dxfimportdialog.h"
#include "../../../dialogs/holepropertiesdialog.h"
#include "../../../dialogs/polygonpropertiesdialog.h"
#include "../../../dialogs/stroketextpropertiesdialog.h"
#include "../../../dialogs/zonepropertiesdialog.h"
#include "../../../editorcommandset.h"
#include "../../../graphics/polygongraphicsitem.h"
#include "../../../library/pkg/footprintclipboarddata.h"
#include "../../../undostack.h"
#include "../../../utils/editortoolbox.h"
#include "../../../utils/menubuilder.h"
#include "../../../widgets/unsignedlengthedit.h"
#include "../../cmd/cmdadddevicetoboard.h"
#include "../../cmd/cmdboardplaneedit.h"
#include "../../cmd/cmdboardpolygonedit.h"
#include "../../cmd/cmdboardzoneedit.h"
#include "../../cmd/cmddeviceinstanceedit.h"
#include "../../cmd/cmddeviceinstanceeditall.h"
#include "../../cmd/cmddragselectedboarditems.h"
#include "../../cmd/cmdflipselectedboarditems.h"
#include "../../cmd/cmdpasteboarditems.h"
#include "../../cmd/cmdremoveselectedboarditems.h"
#include "../../cmd/cmdreplacedevice.h"
#include "../../cmd/cmdsimplifyboardnetsegments.h"
#include "../boardclipboarddatabuilder.h"
#include "../boardgraphicsscene.h"
#include "../boardpadpropertiesdialog.h"
#include "../boardplanepropertiesdialog.h"
#include "../boardselectionquery.h"
#include "../boardviapropertiesdialog.h"
#include "../deviceinstancepropertiesdialog.h"
#include "../graphicsitems/bgi_device.h"
#include "../graphicsitems/bgi_hole.h"
#include "../graphicsitems/bgi_netline.h"
#include "../graphicsitems/bgi_netpoint.h"
#include "../graphicsitems/bgi_pad.h"
#include "../graphicsitems/bgi_plane.h"
#include "../graphicsitems/bgi_polygon.h"
#include "../graphicsitems/bgi_stroketext.h"
#include "../graphicsitems/bgi_via.h"
#include "../graphicsitems/bgi_zone.h"

#include <librepcb/core/attribute/attributesubstitutor.h>
#include <librepcb/core/import/dxfreader.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/project/board/board.h>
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
#include <librepcb/core/project/circuit/componentinstance.h>
#include <librepcb/core/project/circuit/componentsignalinstance.h>
#include <librepcb/core/project/circuit/netclass.h>
#include <librepcb/core/project/circuit/netsignal.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/projectattributelookup.h>
#include <librepcb/core/utils/scopeguard.h>
#include <librepcb/core/utils/tangentpathjoiner.h>
#include <librepcb/core/utils/toolbox.h>
#include <librepcb/core/workspace/colorrole.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacelibrarydb.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>
#include <QtWidgets>

#include <algorithm>
#include <memory>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

BoardEditorState_Select::BoardEditorState_Select(
    const Context& context) noexcept
  : BoardEditorState(context, "select"),
    mSubState(SubState::Idle),
    mSelectedPolygon(nullptr),
    mSelectedPolygonVertices(),
    mCmdPolygonEdit(),
    mSelectedPlane(nullptr),
    mSelectedPlaneVertices(),
    mCmdPlaneEdit(),
    mSelectedZone(nullptr),
    mSelectedZoneVertices(),
    mCmdZoneEdit() {
}

BoardEditorState_Select::~BoardEditorState_Select() noexcept {
  Q_ASSERT(!mCmdDragSelectedItems);
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

bool BoardEditorState_Select::entry() noexcept {
  Q_ASSERT(mSubState == SubState::Idle);
  mAdapter.fsmToolEnter(*this);

  mUpdateAvailableFeaturesTimer = std::make_unique<QTimer>();
  mUpdateAvailableFeaturesTimer->setSingleShot(true);
  mUpdateAvailableFeaturesTimer->setInterval(50);
  connect(mUpdateAvailableFeaturesTimer.get(), &QTimer::timeout, this,
          [this]() { updateAvailableFeatures(true); });
  scheduleUpdateAvailableFeatures();

  mConnections.append(
      connect(&mContext.undoStack, &UndoStack::stateModified, this,
              &BoardEditorState_Select::scheduleUpdateAvailableFeatures));
  mConnections.append(
      connect(qApp->clipboard(), &QClipboard::dataChanged, this,
              &BoardEditorState_Select::scheduleUpdateAvailableFeatures));
  return true;
}

bool BoardEditorState_Select::exit() noexcept {
  processAbortCommand();

  mUpdateAvailableFeaturesTimer.reset();
  mCmdDragSelectedItems.reset();
  mCmdPolygonEdit.reset();
  mCmdPlaneEdit.reset();
  mCmdZoneEdit.reset();
  mSubState = SubState::Idle;

  // Avoid propagating the selection to other, non-selectable tools, thus
  // clearing the selection.
  if (BoardGraphicsScene* scene = getActiveBoardScene()) {
    scene->clearSelection();
  }

  while (!mConnections.isEmpty()) {
    disconnect(mConnections.takeLast());
  }

  mAdapter.fsmSetViewInfoBoxText(QString());
  mAdapter.fsmSetFeatures(BoardEditorFsmAdapter::Features());
  mAdapter.fsmToolLeave();
  return true;
}

/*******************************************************************************
 *  Event Handlers
 ******************************************************************************/

bool BoardEditorState_Select::processImportDxf() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  BoardGraphicsScene* scene = getActiveBoardScene();
  if ((!scene) || (mSubState != SubState::Idle)) {
    return false;
  }

  try {
    // Ask for file path and import options.
    DxfImportDialog dialog(getAllowedGeometryLayers(), Layer::boardOutlines(),
                           true, getLengthUnit(),
                           "board_editor/dxf_import_dialog", parentWidget());
    FilePath fp = dialog.chooseFile();  // Opens the file chooser dialog.
    if ((!fp.isValid()) || (dialog.exec() != QDialog::Accepted)) {
      return false;  // Aborted.
    }

    // This operation can take some time, use wait cursor to provide
    // immediate UI feedback.
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    auto cursorScopeGuard =
        scopeGuard([]() { QGuiApplication::restoreOverrideCursor(); });

    // Read DXF file.
    DxfReader import;
    import.setScaleFactor(dialog.getScaleFactor());
    import.parse(fp);  // can throw

    // If enabled, join tangent paths.
    QVector<Path> paths = import.getPolygons().toVector();
    if (dialog.getJoinTangentPolylines()) {
      paths = TangentPathJoiner::join(paths, 2000);
    }

    // Build board elements to import. ALthough this has nothing to do with
    // the clipboard, we use BoardClipboardData since it works very well :-)
    std::unique_ptr<BoardClipboardData> data(
        new BoardClipboardData(scene->getBoard().getUuid(), Point(0, 0)));
    foreach (const auto& path, paths) {
      data->getPolygons().append(
          BoardPolygonData(Uuid::createRandom(), dialog.getLayer(),
                           dialog.getLineWidth(), path, false, false, false));
    }
    for (const auto& circle : import.getCircles()) {
      if (dialog.getImportCirclesAsDrills()) {
        data->getHoles().append(BoardHoleData(
            Uuid::createRandom(), circle.diameter,
            makeNonEmptyPath(circle.position), MaskConfig::automatic(), false));
      } else {
        data->getPolygons().append(BoardPolygonData(
            Uuid::createRandom(), dialog.getLayer(), dialog.getLineWidth(),
            Path::circle(circle.diameter).translated(circle.position), false,
            false, false));
      }
    }

    // Abort with error if nothing was imported.
    if (data->isEmpty()) {
      DxfImportDialog::throwNoObjectsImportedError();  // will throw
    }

    // Shaw the layers of the imported objects, otherwise the user might
    // not even see these objects.
    if (!data->getHoles().isEmpty()) {
      makeLayerVisible(ColorRole::boardHoles());
    }
    if (!data->getPolygons().isEmpty()) {
      makeLayerVisible(dialog.getLayer().getColorRole());
    }

    // Start the paste tool.
    return startPaste(*scene, std::move(data),
                      dialog.getPlacementPosition());  // can throw
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::processSelectAll() noexcept {
  if (mSubState == SubState::Idle) {
    if (BoardGraphicsScene* scene = getActiveBoardScene()) {
      scene->selectAll();
      scheduleUpdateAvailableFeatures();
      return true;
    }
  }
  return false;
}

bool BoardEditorState_Select::processCut() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return copySelectedItemsToClipboard() && removeSelectedItems();
  }
  return false;
}

bool BoardEditorState_Select::processCopy() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return copySelectedItemsToClipboard();
  }
  return false;
}

bool BoardEditorState_Select::processPaste() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  BoardGraphicsScene* scene = getActiveBoardScene();
  if ((!scene) || (mSubState != SubState::Idle)) {
    return false;
  }

  try {
    // Get board data from clipboard.
    std::unique_ptr<BoardClipboardData> data = BoardClipboardData::fromMimeData(
        qApp->clipboard()->mimeData());  // can throw

    // If there is no board data, get footprint data from clipboard to allow
    // pasting graphical elements from the footprint editor.
    if (!data) {
      std::unique_ptr<const FootprintClipboardData> footprintData =
          FootprintClipboardData::fromMimeData(
              qApp->clipboard()->mimeData());  // can throw
      if (footprintData) {
        data = std::make_unique<BoardClipboardData>(
            footprintData->getFootprintUuid(), footprintData->getCursorPos());
        for (const auto& polygon : footprintData->getPolygons()) {
          data->getPolygons().append(BoardPolygonData(
              polygon.getUuid(), polygon.getLayer(), polygon.getLineWidth(),
              polygon.getPath(), polygon.isFilled(), polygon.isGrabArea(),
              false));
        }
        for (const auto& text : footprintData->getStrokeTexts()) {
          data->getStrokeTexts().append(BoardStrokeTextData(
              text.getUuid(), text.getLayer(), text.getText(),
              text.getPosition(), text.getRotation(), text.getHeight(),
              text.getStrokeWidth(), text.getLetterSpacing(),
              text.getLineSpacing(), text.getAlign(), text.getMirrored(),
              text.getAutoRotate(), false));
        }
        for (const auto& hole : footprintData->getHoles()) {
          data->getHoles().append(
              BoardHoleData(hole.getUuid(), hole.getDiameter(), hole.getPath(),
                            hole.getStopMaskConfig(), false));
        }
      }
    }

    // If there is something to paste, start the paste tool.
    if (data) {
      return startPaste(*scene, std::move(data), std::nullopt);  // can throw
    }
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
  return false;
}

bool BoardEditorState_Select::processMove(const Point& delta) noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return moveSelectedItems(delta);
  }
  return false;
}

bool BoardEditorState_Select::processRotate(const Angle& rotation) noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if ((mSubState == SubState::Idle) || (mSubState == SubState::Moving) ||
      (mSubState == SubState::Pasting)) {
    return rotateSelectedItems(rotation);
  }
  return false;
}

bool BoardEditorState_Select::processFlip(
    Qt::Orientation orientation) noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return flipSelectedItems(orientation);
  }
  return false;
}

bool BoardEditorState_Select::processSnapToGrid() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if ((mSubState == SubState::Idle) || (mSubState == SubState::Moving) ||
      (mSubState == SubState::Pasting)) {
    return snapSelectedItemsToGrid();
  }
  return false;
}

bool BoardEditorState_Select::processSetLocked(bool locked) noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return lockSelectedItems(locked);
  }
  return false;
}

bool BoardEditorState_Select::processChangeLineWidth(int step) noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return changeWidthOfSelectedItems(step);
  }
  return false;
}

bool BoardEditorState_Select::processResetAllTexts() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    return resetAllTextsOfSelectedItems();
  }
  return false;
}

bool BoardEditorState_Select::processRemove() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    removeSelectedItems();
    return true;
  }
  return false;
}

bool BoardEditorState_Select::processEditProperties() noexcept {
  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  BoardGraphicsScene* scene = getActiveBoardScene();
  if ((!scene) || (mSubState != SubState::Idle)) {
    return false;
  }

  BoardSelectionQuery query(*scene, true);
  query.addDeviceInstancesOfSelectedFootprints();
  query.addDeviceInstancesAndTextsOfSelectedPads();
  query.addSelectedBoardPads();
  query.addSelectedVias();
  query.addSelectedPlanes();
  query.addSelectedZones();
  query.addSelectedPolygons();
  query.addSelectedBoardStrokeTexts();
  query.addSelectedFootprintStrokeTexts();
  query.addSelectedHoles();
  foreach (auto ptr, query.getDeviceInstances()) {
    openDevicePropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getPads()) {
    openPadPropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getVias()) {
    openViaPropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getPlanes()) {
    openPlanePropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getZones()) {
    openZonePropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getPolygons()) {
    openPolygonPropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getStrokeTexts()) {
    openStrokeTextPropertiesDialog(*ptr);
    return true;
  }
  foreach (auto ptr, query.getHoles()) {
    openHolePropertiesDialog(*ptr);
    return true;
  }
  return false;
}

bool BoardEditorState_Select::processAbortCommand() noexcept {
  scheduleUpdateAvailableFeatures();

  BoardGraphicsScene* scene = getActiveBoardScene();

  try {
    switch (mSubState) {
      case SubState::Idle:
      case SubState::Selecting: {
        if (scene) {
          scene->clearSelectionRect();
          scene->clearSelection();
        }
        mSubState = SubState::Idle;
        return true;
      }
      case SubState::Moving: {
        mCmdDragSelectedItems.reset();
        if (scene) {
          scene->getBoard().triggerAirWiresRebuild();
        }
        mSubState = SubState::Idle;
        return true;
      }
      case SubState::MovingPolygonVertices: {
        mCmdPolygonEdit.reset();
        mSelectedPolygon = nullptr;
        mSelectedPolygonVertices.clear();
        mSubState = SubState::Idle;
        return true;
      }
      case SubState::MovingPlaneVertices: {
        mCmdPlaneEdit.reset();
        mSelectedPlane = nullptr;
        mSelectedPlaneVertices.clear();
        mSubState = SubState::Idle;
        return true;
      }
      case SubState::MovingZoneVertices: {
        mCmdZoneEdit.reset();
        mSelectedZone = nullptr;
        mSelectedZoneVertices.clear();
        mSubState = SubState::Idle;
        return true;
      }
      case SubState::Pasting: {
        mContext.undoStack.abortCmdGroup();  // can throw
        mCmdDragSelectedItems.reset();
        mSubState = SubState::Idle;
        return true;
      }
      default: {
        break;
      }
    }
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
  return false;
}

bool BoardEditorState_Select::processGraphicsSceneMouseMoved(
    const GraphicsSceneMouseEvent& e) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  switch (mSubState) {
    case SubState::Selecting: {
      // Update selection rectangle.
      scene->selectItemsInRect(mStartPos, e.scenePos);
      return true;
    }

    case SubState::Moving:
    case SubState::Pasting: {
      Q_ASSERT(mCmdDragSelectedItems);
      // If any individual footprint pads were selected, expand the selection
      // to their devices now to allow dragging devices by their pads.
      if (mCmdDragSelectedItems->selectDevicesOfPads()) {
        scheduleUpdateAvailableFeatures();
      }
      // Move selected elements to cursor position.
      mCmdDragSelectedItems->setCurrentPosition(e.scenePos);
      scene->getBoard().triggerAirWiresRebuild();
      return true;
    }

    case SubState::MovingPolygonVertices: {
      // Move polygon vertices.
      QVector<Vertex> vertices =
          mSelectedPolygon->getData().getPath().getVertices();
      foreach (int i, mSelectedPolygonVertices) {
        if ((i >= 0) && (i < vertices.count())) {
          vertices[i].setPos(e.scenePos.mappedToGrid(getGridInterval()));
        }
      }
      mCmdPolygonEdit->setPath(Path(vertices), true);
      return true;
    }

    case SubState::MovingPlaneVertices: {
      // Move plane vertices.
      QVector<Vertex> vertices = mSelectedPlane->getOutline().getVertices();
      foreach (int i, mSelectedPlaneVertices) {
        if ((i >= 0) && (i < vertices.count())) {
          vertices[i].setPos(e.scenePos.mappedToGrid(getGridInterval()));
        }
      }
      mCmdPlaneEdit->setOutline(Path(vertices), true);
      return true;
    }

    case SubState::MovingZoneVertices: {
      // Move zone vertices.
      QVector<Vertex> vertices =
          mSelectedZone->getData().getOutline().getVertices();
      foreach (int i, mSelectedZoneVertices) {
        if ((i >= 0) && (i < vertices.count())) {
          vertices[i].setPos(e.scenePos.mappedToGrid(getGridInterval()));
        }
      }
      mCmdZoneEdit->setOutline(Path(vertices), true);
      return true;
    }

    default:
      break;
  }

  return false;
}

bool BoardEditorState_Select::processGraphicsSceneLeftMouseButtonPressed(
    const GraphicsSceneMouseEvent& e) noexcept {
  scheduleUpdateAvailableFeatures();

  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  if (mSubState == SubState::Idle) {
    if (findPolygonVerticesAtPosition(e.scenePos)) {
      // Start moving polygon vertices.
      mCmdPolygonEdit =
          std::make_unique<CmdBoardPolygonEdit>(*mSelectedPolygon);
      mSubState = SubState::MovingPolygonVertices;
      return true;
    } else if (findPlaneVerticesAtPosition(e.scenePos)) {
      // Start moving plane vertices.
      mCmdPlaneEdit = std::make_unique<CmdBoardPlaneEdit>(*mSelectedPlane);
      mSubState = SubState::MovingPlaneVertices;
      return true;
    } else if (findZoneVerticesAtPosition(e.scenePos)) {
      // Start moving zone vertices.
      mCmdZoneEdit = std::make_unique<CmdBoardZoneEdit>(*mSelectedZone);
      mSubState = SubState::MovingZoneVertices;
      return true;
    } else {
      // Handle items selection.
      FindFlags findFlags = FindFlag::All | FindFlag::AcceptNearMatch;
      if (e.modifiers.testAnyFlags(Qt::ControlModifier)) {
        // For multi-selection, individual pads make no sense, so we select
        // their device.
        findFlags |= FindFlag::DevicesOfPads;
      }
      const QList<std::shared_ptr<QGraphicsItem>> items =
          findItemsAtPos(e.scenePos, findFlags);
      if (items.isEmpty()) {
        // No items under mouse --> start drawing a selection rectangle.
        scene->clearSelection();
        mStartPos = e.scenePos;
        mSubState = SubState::Selecting;
        return true;
      }

      // Check if there's already an item selected.
      std::shared_ptr<QGraphicsItem> selectedItem;
      foreach (auto item, items) {
        if (item->isSelected()) {
          selectedItem = item;
          break;
        }
      }
      if (e.modifiers & Qt::ControlModifier) {
        // Toggle selection when CTRL is pressed.
        auto item = selectedItem ? selectedItem : items.first();
        item->setSelected(!item->isSelected());
      } else if (e.modifiers & Qt::ShiftModifier) {
        // Cycle selection, when holding shift.
        const int nextSelectionIndex =
            (items.indexOf(selectedItem) + 1) % items.count();
        Q_ASSERT((nextSelectionIndex >= 0) &&
                 (nextSelectionIndex < items.count()));
        scene->clearSelection();
        items[nextSelectionIndex]->setSelected(true);
      } else if (!selectedItem) {
        // Only select the topmost item when clicking an unselected item
        // without CTRL.
        scene->clearSelection();
        items.first()->setSelected(true);
      }

      if (startMovingSelectedItems(*scene, e.scenePos)) {
        return true;
      }
    }
  } else if (mSubState == SubState::Pasting) {
    // Stop moving items (set position of all selected elements permanent).
    Q_ASSERT(mCmdDragSelectedItems);
    mCmdDragSelectedItems->setCurrentPosition(e.scenePos);
    try {
      mContext.undoStack.appendToCmdGroup(
          mCmdDragSelectedItems.release());  // can throw
      mContext.undoStack.commitCmdGroup();
    } catch (Exception& e) {
      QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    }
    mCmdDragSelectedItems.reset();
    mSubState = SubState::Idle;
  }

  return false;
}

bool BoardEditorState_Select::processGraphicsSceneLeftMouseButtonReleased(
    const GraphicsSceneMouseEvent& e) noexcept {
  scheduleUpdateAvailableFeatures();

  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  if (mSubState == SubState::Selecting) {
    // Remove selection rectangle and keep the selection state of all items.
    scene->clearSelectionRect();
    mSubState = SubState::Idle;
    return true;
  } else if (mSubState == SubState::Moving) {
    // Stop moving items (set position of all selected elements permanent).
    Q_ASSERT(mCmdDragSelectedItems);
    mCmdDragSelectedItems->setCurrentPosition(e.scenePos);
    try {
      execCmd(mCmdDragSelectedItems.release());  // can throw
    } catch (const Exception& e) {
      QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    }
    mCmdDragSelectedItems.reset();
    mSubState = SubState::Idle;
  } else if (mSubState == SubState::MovingPolygonVertices) {
    // Stop moving polygon vertices.
    try {
      execCmd(mCmdPolygonEdit.release());
    } catch (const Exception& e) {
      QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    }
    mSelectedPolygon = nullptr;
    mSelectedPolygonVertices.clear();
    mSubState = SubState::Idle;
  } else if (mSubState == SubState::MovingPlaneVertices) {
    // Stop moving plane vertices.
    try {
      execCmd(mCmdPlaneEdit.release());
    } catch (const Exception& e) {
      QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    }
    mSelectedPlane = nullptr;
    mSelectedPlaneVertices.clear();
    mSubState = SubState::Idle;
  } else if (mSubState == SubState::MovingZoneVertices) {
    // Stop moving zone vertices.
    try {
      execCmd(mCmdZoneEdit.release());
    } catch (const Exception& e) {
      QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    }
    mSelectedZone = nullptr;
    mSelectedZoneVertices.clear();
    mSubState = SubState::Idle;
  }

  return false;
}

bool BoardEditorState_Select::processGraphicsSceneLeftMouseButtonDoubleClicked(
    const GraphicsSceneMouseEvent& e) noexcept {
  // If SHIFT or CTRL is pressed, the user is modifying items selection, not
  // double-clicking.
  if (e.modifiers & (Qt::ShiftModifier | Qt::ControlModifier)) {
    return processGraphicsSceneLeftMouseButtonPressed(e);
  }

  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mSubState == SubState::Idle) {
    // Open the properties editor dialog of the selected item, if any.
    // Process selected items first, to keep the current selection.
    const QList<std::shared_ptr<QGraphicsItem>> items = findItemsAtPos(
        e.scenePos,
        FindFlag::All | FindFlag::DevicesOfPads | FindFlag::AcceptNearMatch |
            FindFlag::SelectedItemsFirst);
    foreach (auto item, items) {
      if (item->isSelected() && openPropertiesDialog(item)) {
        return true;
      } else if (auto devItem = std::dynamic_pointer_cast<BGI_Device>(item)) {
        // Select the device by double-clicking on one of its pads.
        devItem->setSelected(true);
        return true;
      } else if (auto nlItem = std::dynamic_pointer_cast<BGI_NetLine>(item)) {
        // Traces don't have a properties dialog (yet), so let's make double-
        // click selecting the whole trace segment. That's an alternative
        // solution for https://github.com/LibrePCB/LibrePCB/issues/1847.
        scene->selectNetSegment(nlItem->getNetLine().getNetSegment());
        return true;
      }
    }
  }

  return false;
}

bool BoardEditorState_Select::processGraphicsSceneRightMouseButtonReleased(
    const GraphicsSceneMouseEvent& e) noexcept {
  scheduleUpdateAvailableFeatures();

  // Discard any temporary changes and release undo stack.
  abortBlockingToolsInOtherEditors();

  if (mCmdDragSelectedItems) {
    return rotateSelectedItems(Angle::deg90());
  }

  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;
  if (mSubState != SubState::Idle) return false;

  // Handle item selection.
  // Pads have no context menu, thus open the context menu of their footprint
  // (FindFlag::DevicesOfPads).
  // Fixes https://github.com/LibrePCB/LibrePCB/issues/1060.
  QList<std::shared_ptr<QGraphicsItem>> items = findItemsAtPos(
      e.scenePos,
      FindFlag::All | FindFlag::DevicesOfPads | FindFlag::AcceptNearMatch);
  if (items.isEmpty()) return false;

  // If the right-clicked element is part of an active selection, keep it
  // as-is. However, if it's not part of an active selection, clear the
  // selection and select the right-clicked element instead.
  std::shared_ptr<QGraphicsItem> selectedItem;
  foreach (auto item, items) {
    if (item->isSelected()) {
      selectedItem = item;
      break;  // Take the top most selected item!
    }
  }
  if (!selectedItem) {
    selectedItem = items.first();
    scene->clearSelection();
    selectedItem->setSelected(true);
  }
  Q_ASSERT(selectedItem);
  Q_ASSERT(selectedItem->isSelected());

  // Build the context menu.
  QMenu menu;
  MenuBuilder mb(&menu);
  const EditorCommandSet& cmd = EditorCommandSet::instance();
  if (auto device = std::dynamic_pointer_cast<BGI_Device>(selectedItem)) {
    ComponentInstance& cmpInst = device->getDevice().getComponentInstance();
    const Point pos = device->getDevice().getPosition();
    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    mb.addAction(cmd.rotateCcw.createAction(
        &menu, this, [this]() { rotateSelectedItems(Angle::deg90()); }));
    mb.addAction(cmd.rotateCw.createAction(
        &menu, this, [this]() { rotateSelectedItems(-Angle::deg90()); }));
    mb.addAction(cmd.flipHorizontal.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Horizontal); }));
    mb.addAction(cmd.flipVertical.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Vertical); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addSeparator();
    QAction* aSnap = cmd.snapToGrid.createAction(
        &menu, this, [this]() { snapSelectedItemsToGrid(); });
    aSnap->setEnabled(!pos.isOnGrid(getGridInterval()));
    mb.addAction(aSnap);
    QAction* aIsLocked = cmd.locked.createAction(
        &menu, this, [this](bool checked) { lockSelectedItems(checked); });
    aIsLocked->setCheckable(true);
    aIsLocked->setChecked(device->getDevice().isLocked());
    mb.addAction(aIsLocked);
    mb.addSeparator();
    mb.addAction(cmd.deviceResetTextAll.createAction(
        &menu, this, &BoardEditorState_Select::resetAllTextsOfSelectedItems));
    mb.addSeparator();

    QMenu* devMenu = mb.addSubMenu(&MenuBuilder::createChangeDeviceMenu);
    foreach (const DeviceMenuItem& item, getDeviceMenuItems(cmpInst)) {
      QAction* a = devMenu->addAction(devMenu->icon(), item.name);
      a->setData(item.uuid.toStr());
      if (item.uuid == device->getDevice().getLibDevice().getUuid()) {
        a->setCheckable(true);
        a->setChecked(true);
        a->setEnabled(false);
      } else {
        connect(a, &QAction::triggered, &menu, [this, scene, device, item]() {
          try {
            CmdReplaceDevice* cmd = new CmdReplaceDevice(
                mContext.workspace, scene->getBoard(), device->getDevice(),
                item.uuid, std::optional<Uuid>());
            execCmd(cmd);
          } catch (const Exception& e) {
            QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
          }
        });
      }
    }
    devMenu->setEnabled(!devMenu->isEmpty());

    QMenu* fptMenu = mb.addSubMenu(&MenuBuilder::createChangeFootprintMenu);
    for (const Footprint& footprint :
         device->getDevice().getLibPackage().getFootprints()) {
      QAction* a = fptMenu->addAction(
          fptMenu->icon(),
          *footprint.getNames().value(mContext.project.getLocaleOrder()));
      if (footprint.getUuid() ==
          device->getDevice().getLibFootprint().getUuid()) {
        a->setCheckable(true);
        a->setChecked(true);
        a->setEnabled(false);
      } else {
        // NOLINTNEXTLINE
        connect(a, &QAction::triggered, [this, scene, device, &footprint]() {
          try {
            Uuid deviceUuid = device->getDevice().getLibDevice().getUuid();
            CmdReplaceDevice* cmd = new CmdReplaceDevice(
                mContext.workspace, scene->getBoard(), device->getDevice(),
                deviceUuid, footprint.getUuid());
            execCmd(cmd);
          } catch (const Exception& e) {
            QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
          }
        });
      }
    }
    fptMenu->setEnabled(!fptMenu->isEmpty());

    QMenu* modMenu = mb.addSubMenu(&MenuBuilder::createChangeModelMenu);
    QVector<std::shared_ptr<const PackageModel>> models =
        device->getDevice().getLibPackage().getModelsForFootprint(
            device->getDevice().getLibFootprint().getUuid());
    models.prepend(nullptr);
    foreach (const std::shared_ptr<const PackageModel>& model, models) {
      const std::optional<Uuid> uuid =
          model ? std::make_optional(model->getUuid()) : std::nullopt;
      QAction* a = modMenu->addAction(model ? modMenu->icon() : QIcon(),
                                      model ? (*model->getName()) : tr("None"));
      if (uuid == device->getDevice().getLibModelUuid()) {
        a->setCheckable(true);
        a->setChecked(true);
        a->setEnabled(false);
      } else {
        connect(a, &QAction::triggered, &menu, [this, device, uuid]() {
          try {
            std::unique_ptr<CmdDeviceInstanceEdit> cmd(
                new CmdDeviceInstanceEdit(device->getDevice()));
            cmd->setModel(uuid);
            execCmd(cmd.release());
          } catch (const Exception& e) {
            QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
          }
        });
      }
    }
    modMenu->setEnabled(!modMenu->isEmpty());

    EditorToolbox::addResourcesToMenu(
        mContext.workspace, mb, device->getDevice().getComponentInstance(),
        device->getDevice().getLibDevice().getUuid(), parentWidget(), menu);
  } else if (auto netline =
                 std::dynamic_pointer_cast<BGI_NetLine>(selectedItem)) {
    mb.addAction(cmd.setLineWidth.createAction(
        &menu, this, [this]() { changeWidthOfSelectedItems(0); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addAction(cmd.traceRemoveWhole.createAction(
        &menu, this, [this, scene, netline]() {
          scene->selectNetSegment(netline->getNetLine().getNetSegment());
          removeSelectedItems();
        }));
    mb.addSeparator();
    mb.addAction(cmd.traceSelectWhole.createAction(
        &menu, this,
        [scene, netline]() {
          scene->selectNetSegment(netline->getNetLine().getNetSegment());
        },
        EditorCommand::ActionFlag::DoubleClickShortcut));
    mb.addSeparator();
    mb.addAction(
        cmd.traceMeasureLength.createAction(&menu, this, [this, netline]() {
          netline->setSelected(true);
          measureSelectedItems(netline->getNetLine());
        }));
  } else if (auto netpoint =
                 std::dynamic_pointer_cast<BGI_NetPoint>(selectedItem)) {
    const Point pos = netpoint->getNetPoint().getPosition();
    mb.addAction(cmd.traceRemoveWhole.createAction(
        &menu, this, [this, scene, netpoint]() {
          scene->selectNetSegment(netpoint->getNetPoint().getNetSegment());
          removeSelectedItems();
        }));
    mb.addSeparator();
    mb.addAction(
        cmd.traceSelectWhole.createAction(&menu, this, [scene, netpoint]() {
          scene->selectNetSegment(netpoint->getNetPoint().getNetSegment());
        }));
    mb.addSeparator();
    QAction* aSnap = cmd.snapToGrid.createAction(
        &menu, this, [this]() { snapSelectedItemsToGrid(); });
    aSnap->setEnabled(!pos.isOnGrid(getGridInterval()));
    mb.addAction(aSnap);
    if (!netpoint->getNetPoint().getNetLines().isEmpty()) {
      mb.addSeparator();
      BI_NetLine* netline = *netpoint->getNetPoint().getNetLines().begin();
      mb.addAction(cmd.traceMeasureLength.createAction(
          &menu, this, [this, scene, netline]() {
            if (auto item = scene->getNetLines().value(netline)) {
              item->setSelected(true);
            }
            measureSelectedItems(*netline);
          }));
    }
  } else if (auto via = std::dynamic_pointer_cast<BGI_Via>(selectedItem)) {
    const Point pos = via->getVia().getPosition();
    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    mb.addAction(cmd.clipboardCut.createAction(&menu, this, [this]() {
      copySelectedItemsToClipboard();
      removeSelectedItems();
    }));
    mb.addAction(cmd.clipboardCopy.createAction(
        &menu, this, [this]() { copySelectedItemsToClipboard(); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addAction(
        cmd.traceRemoveWhole.createAction(&menu, this, [this, scene, via]() {
          scene->selectNetSegment(via->getVia().getNetSegment());
          removeSelectedItems();
        }));
    mb.addSeparator();
    mb.addAction(cmd.traceSelectWhole.createAction(&menu, this, [scene, via]() {
      scene->selectNetSegment(via->getVia().getNetSegment());
    }));
    mb.addSeparator();
    QAction* aSnap = cmd.snapToGrid.createAction(
        &menu, this, [this]() { snapSelectedItemsToGrid(); });
    aSnap->setEnabled(!pos.isOnGrid(getGridInterval()));
    mb.addAction(aSnap);
  } else if (auto plane = std::dynamic_pointer_cast<BGI_Plane>(selectedItem)) {
    int lineIndex = plane->getLineIndexAtPosition(e.scenePos);
    QVector<int> vertices = plane->getVertexIndicesAtPosition(e.scenePos);

    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    if (!vertices.isEmpty()) {
      QAction* action =
          cmd.vertexRemove.createAction(&menu, this, [this, plane, vertices]() {
            removePlaneVertices(plane->getPlane(), vertices);
          });
      int remainingVertices =
          plane->getPlane().getOutline().getVertices().count() -
          vertices.count();
      action->setEnabled(remainingVertices >= 2);
      mb.addAction(action);
    }
    if (lineIndex >= 0) {
      mb.addAction(cmd.vertexAdd.createAction(
          &menu, this, [this, plane, lineIndex, pos = e.scenePos]() {
            startAddingPlaneVertex(plane->getPlane(), lineIndex, pos);
          }));
    }
    if ((lineIndex >= 0) || (!vertices.isEmpty())) {
      mb.addSeparator();
    }
    mb.addAction(cmd.clipboardCut.createAction(&menu, this, [this]() {
      copySelectedItemsToClipboard();
      removeSelectedItems();
    }));
    mb.addAction(cmd.clipboardCopy.createAction(
        &menu, this, [this]() { copySelectedItemsToClipboard(); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addSeparator();
    mb.addAction(cmd.rotateCcw.createAction(
        &menu, this, [this]() { rotateSelectedItems(Angle::deg90()); }));
    mb.addAction(cmd.rotateCw.createAction(
        &menu, this, [this]() { rotateSelectedItems(-Angle::deg90()); }));
    mb.addAction(cmd.flipHorizontal.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Horizontal); }));
    mb.addAction(cmd.flipVertical.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Vertical); }));
    mb.addSeparator();
    QAction* aIsLocked = cmd.locked.createAction(
        &menu, this, [this](bool checked) { lockSelectedItems(checked); });
    aIsLocked->setCheckable(true);
    aIsLocked->setChecked(plane->getPlane().isLocked());
    mb.addAction(aIsLocked);
    QAction* aIsVisible =
        cmd.visible.createAction(&menu, this, [plane](bool checked) {
          // Visibility is not saved, thus no undo command is needed here.
          plane->getPlane().setVisible(checked);
        });
    aIsVisible->setCheckable(true);
    aIsVisible->setChecked(plane->getPlane().isVisible());
    mb.addAction(aIsVisible);
  } else if (auto zone = std::dynamic_pointer_cast<BGI_Zone>(selectedItem)) {
    int lineIndex = zone->getLineIndexAtPosition(e.scenePos);
    QVector<int> vertices = zone->getVertexIndicesAtPosition(e.scenePos);

    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    if (!vertices.isEmpty()) {
      QAction* action =
          cmd.vertexRemove.createAction(&menu, this, [this, zone, vertices]() {
            removeZoneVertices(zone->getZone(), vertices);
          });
      int remainingVertices =
          zone->getZone().getData().getOutline().getVertices().count() -
          vertices.count();
      action->setEnabled(remainingVertices >= 2);
      mb.addAction(action);
    }
    if (lineIndex >= 0) {
      mb.addAction(cmd.vertexAdd.createAction(
          &menu, this, [this, zone, lineIndex, pos = e.scenePos]() {
            startAddingZoneVertex(zone->getZone(), lineIndex, pos);
          }));
    }
    if ((lineIndex >= 0) || (!vertices.isEmpty())) {
      mb.addSeparator();
    }
    mb.addAction(cmd.clipboardCut.createAction(&menu, this, [this]() {
      copySelectedItemsToClipboard();
      removeSelectedItems();
    }));
    mb.addAction(cmd.clipboardCopy.createAction(
        &menu, this, [this]() { copySelectedItemsToClipboard(); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addSeparator();
    mb.addAction(cmd.rotateCcw.createAction(
        &menu, this, [this]() { rotateSelectedItems(Angle::deg90()); }));
    mb.addAction(cmd.rotateCw.createAction(
        &menu, this, [this]() { rotateSelectedItems(-Angle::deg90()); }));
    mb.addAction(cmd.flipHorizontal.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Horizontal); }));
    mb.addAction(cmd.flipVertical.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Vertical); }));
    mb.addSeparator();
    QAction* aIsLocked = cmd.locked.createAction(
        &menu, this, [this](bool checked) { lockSelectedItems(checked); });
    aIsLocked->setCheckable(true);
    aIsLocked->setChecked(zone->getZone().getData().isLocked());
    mb.addAction(aIsLocked);
  } else if (auto item = std::dynamic_pointer_cast<BGI_Polygon>(selectedItem)) {
    BI_Polygon* polygon = scene->getBoard().getPolygons().value(
        item->getPolygon().getData().getUuid());
    if (!polygon) return false;

    int lineIndex = item->getGraphicsItem().getLineIndexAtPosition(e.scenePos);
    QVector<int> vertices =
        item->getGraphicsItem().getVertexIndicesAtPosition(e.scenePos);

    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    if (!vertices.isEmpty()) {
      QAction* action = cmd.vertexRemove.createAction(
          &menu, this, [this, polygon, vertices]() {
            removePolygonVertices(*polygon, vertices);
          });
      int remainingVertices =
          polygon->getData().getPath().getVertices().count() - vertices.count();
      action->setEnabled(remainingVertices >= 2);
      mb.addAction(action);
    }
    if (lineIndex >= 0) {
      mb.addAction(cmd.vertexAdd.createAction(
          &menu, this, [this, polygon, lineIndex, pos = e.scenePos]() {
            startAddingPolygonVertex(*polygon, lineIndex, pos);
          }));
    }
    if ((lineIndex >= 0) || (!vertices.isEmpty())) {
      mb.addSeparator();
    }
    mb.addAction(cmd.clipboardCut.createAction(&menu, this, [this]() {
      copySelectedItemsToClipboard();
      removeSelectedItems();
    }));
    mb.addAction(cmd.clipboardCopy.createAction(
        &menu, this, [this]() { copySelectedItemsToClipboard(); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addSeparator();
    mb.addAction(cmd.rotateCcw.createAction(
        &menu, this, [this]() { rotateSelectedItems(Angle::deg90()); }));
    mb.addAction(cmd.rotateCw.createAction(
        &menu, this, [this]() { rotateSelectedItems(-Angle::deg90()); }));
    mb.addAction(cmd.flipHorizontal.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Horizontal); }));
    mb.addAction(cmd.flipVertical.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Vertical); }));
    mb.addSeparator();
    QAction* aIsLocked = cmd.locked.createAction(
        &menu, this, [this](bool checked) { lockSelectedItems(checked); });
    aIsLocked->setCheckable(true);
    aIsLocked->setChecked(polygon->getData().isLocked());
    mb.addAction(aIsLocked);
  } else if (auto text =
                 std::dynamic_pointer_cast<BGI_StrokeText>(selectedItem)) {
    const Point pos = text->getStrokeText().getData().getPosition();
    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    mb.addAction(cmd.clipboardCut.createAction(&menu, this, [this]() {
      copySelectedItemsToClipboard();
      removeSelectedItems();
    }));
    mb.addAction(cmd.clipboardCopy.createAction(
        &menu, this, [this]() { copySelectedItemsToClipboard(); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addSeparator();
    mb.addAction(cmd.rotateCcw.createAction(
        &menu, this, [this]() { rotateSelectedItems(Angle::deg90()); }));
    mb.addAction(cmd.rotateCw.createAction(
        &menu, this, [this]() { rotateSelectedItems(-Angle::deg90()); }));
    mb.addAction(cmd.flipHorizontal.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Horizontal); }));
    mb.addAction(cmd.flipVertical.createAction(
        &menu, this, [this]() { flipSelectedItems(Qt::Vertical); }));
    mb.addSeparator();
    QAction* aSnap = cmd.snapToGrid.createAction(
        &menu, this, [this]() { snapSelectedItemsToGrid(); });
    aSnap->setEnabled(!pos.isOnGrid(getGridInterval()));
    mb.addAction(aSnap);
    QAction* aIsLocked = cmd.locked.createAction(
        &menu, this, [this](bool checked) { lockSelectedItems(checked); });
    aIsLocked->setCheckable(true);
    aIsLocked->setChecked(text->getStrokeText().getData().isLocked());
    mb.addAction(aIsLocked);
  } else if (auto hole = std::dynamic_pointer_cast<BGI_Hole>(selectedItem)) {
    const Point pos =
        hole->getHole().getData().getPath()->getVertices().first().getPos();
    mb.addAction(
        cmd.properties.createAction(
            &menu, this,
            [this, selectedItem]() { openPropertiesDialog(selectedItem); }),
        MenuBuilder::Flag::DefaultAction);
    mb.addSeparator();
    mb.addAction(cmd.clipboardCut.createAction(&menu, this, [this]() {
      copySelectedItemsToClipboard();
      removeSelectedItems();
    }));
    mb.addAction(cmd.clipboardCopy.createAction(
        &menu, this, [this]() { copySelectedItemsToClipboard(); }));
    mb.addAction(cmd.remove.createAction(&menu, this,
                                         [this]() { removeSelectedItems(); }));
    mb.addSeparator();
    QAction* aSnap = cmd.snapToGrid.createAction(
        &menu, this, [this]() { snapSelectedItemsToGrid(); });
    aSnap->setEnabled(!pos.isOnGrid(getGridInterval()));
    mb.addAction(aSnap);
    QAction* aIsLocked = cmd.locked.createAction(
        &menu, this, [this](bool checked) { lockSelectedItems(checked); });
    aIsLocked->setCheckable(true);
    aIsLocked->setChecked(hole->getHole().getData().isLocked());
    mb.addAction(aIsLocked);
  } else {
    // Do not handle the right click anymore if clicked on a selected item
    // although it doesn't provide a context menu.
    // Fixes https://github.com/LibrePCB/LibrePCB/issues/1060.
    return true;
  }

  // Execute the context menu.
  menu.exec(QCursor::pos());
  return true;
}

bool BoardEditorState_Select::processChangedSelection() noexcept {
  // Actually it would be better to call scheduleUpdateAvailableFeatures(),
  // but this doesn't work nicely with the "find" feature in the board editor,
  // as it will reset the cross-probed objects, effectively clearing the
  // highlighted objects. Thus we do a synchronous call where we can pass
  // doCrossProbe=false.
  updateAvailableFeatures(false);
  return true;
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

bool BoardEditorState_Select::startMovingSelectedItems(
    BoardGraphicsScene& scene, const Point& startPos) noexcept {
  Q_ASSERT(!mCmdDragSelectedItems);
  mCmdDragSelectedItems = std::make_unique<CmdDragSelectedBoardItems>(
      scene, getIgnoreLocks(), false, startPos);
  mSubState = SubState::Moving;
  return true;
}

bool BoardEditorState_Select::moveSelectedItems(const Point& delta) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if ((!scene) || (mCmdDragSelectedItems)) return false;

  try {
    std::unique_ptr<CmdDragSelectedBoardItems> cmd(
        new CmdDragSelectedBoardItems(*scene, getIgnoreLocks(), false,
                                      Point(0, 0)));
    cmd->setCurrentPosition(delta);
    return execCmd(cmd.release());
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::rotateSelectedItems(const Angle& angle) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    if (mCmdDragSelectedItems) {
      mCmdDragSelectedItems->rotate(angle, true);
      scene->getBoard().triggerAirWiresRebuild();
    } else {
      std::unique_ptr<CmdDragSelectedBoardItems> cmd(
          new CmdDragSelectedBoardItems(*scene, getIgnoreLocks()));
      cmd->rotate(angle, false);
      execCmd(cmd.release());
    }
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::flipSelectedItems(
    Qt::Orientation orientation) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    CmdFlipSelectedBoardItems* cmd =
        new CmdFlipSelectedBoardItems(*scene, orientation, getIgnoreLocks());
    execCmd(cmd);
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::snapSelectedItemsToGrid() noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    if (mCmdDragSelectedItems) {
      mCmdDragSelectedItems->snapToGrid();
      scene->getBoard().triggerAirWiresRebuild();
    } else {
      std::unique_ptr<CmdDragSelectedBoardItems> cmd(
          new CmdDragSelectedBoardItems(*scene, getIgnoreLocks()));
      cmd->snapToGrid();
      execCmd(cmd.release());
    }
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::lockSelectedItems(bool locked) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    std::unique_ptr<CmdDragSelectedBoardItems> cmd(
        new CmdDragSelectedBoardItems(*scene, true));
    cmd->setLocked(locked);
    execCmd(cmd.release());
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::changeWidthOfSelectedItems(int step) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    std::unique_ptr<CmdDragSelectedBoardItems> cmd(
        new CmdDragSelectedBoardItems(*scene, true, true));
    if (!cmd->hasAnythingSelected()) {
      return false;
    }
    const UnsignedLength currentWidth = cmd->getMedianLineWidth();
    std::optional<UnsignedLength> width;
    if (step != 0) {
      QSet<UnsignedLength> widths;
      auto addWidth = [&currentWidth, &widths, step](const UnsignedLength& w) {
        if ((w != currentWidth) && ((w > currentWidth) == (step > 0))) {
          widths.insert(w);
        }
      };
      if (cmd->hasTracesSelected()) {
        foreach (const BI_NetSegment* netSegment,
                 scene->getBoard().getNetSegments()) {
          foreach (const BI_NetLine* netLine, netSegment->getNetLines()) {
            addWidth(positiveToUnsigned(netLine->getWidth()));
          }
        }
      }
      if (cmd->hasPolygonsSelected()) {
        foreach (const BI_Polygon* polygon, scene->getBoard().getPolygons()) {
          addWidth(polygon->getData().getLineWidth());
        }
      }
      if (cmd->hasStrokeTextsSelected()) {
        foreach (const BI_StrokeText* text,
                 scene->getBoard().getStrokeTexts()) {
          addWidth(text->getData().getStrokeWidth());
        }
        foreach (const BI_Device* device,
                 scene->getBoard().getDeviceInstances()) {
          foreach (const BI_StrokeText* text, device->getStrokeTexts()) {
            addWidth(text->getData().getStrokeWidth());
          }
        }
      }
      if (!widths.isEmpty()) {
        if (step > 0) {
          width = *std::min_element(widths.begin(), widths.end());
        } else {
          width = *std::max_element(widths.begin(), widths.end());
        }
      }
      // Else: Show the dialog to enter a custom value.
    }
    if (!width) {
      QDialog dlg(parentWidget());
      dlg.setWindowTitle(tr("Set Width"));
      QVBoxLayout* vLayout = new QVBoxLayout(&dlg);
      UnsignedLengthEdit* edtWidth = new UnsignedLengthEdit(&dlg);
      edtWidth->configure(
          mContext.workspace.getSettings().defaultLengthUnit.get(),
          LengthEditBase::Steps::generic(),
          "board_editor/set_line_width_dialog");
      edtWidth->setValue(currentWidth);
      edtWidth->setFocus();
      vLayout->addWidget(edtWidth);
      QDialogButtonBox* btnBox = new QDialogButtonBox(&dlg);
      btnBox->setStandardButtons(QDialogButtonBox::Ok |
                                 QDialogButtonBox::Cancel);
      connect(btnBox, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
      connect(btnBox, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
      vLayout->addWidget(btnBox);
      if (dlg.exec() != QDialog::Accepted) {
        return false;
      }
      width = edtWidth->getValue();
    }
    cmd->setLineWidth(*width);
    execCmd(cmd.release());
    mAdapter.fsmSetStatusBarMessage(
        mContext.workspace.getSettings().defaultLengthUnit.get().format(
            **width, QLocale()),
        5000);
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::resetAllTextsOfSelectedItems() noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    std::unique_ptr<CmdDragSelectedBoardItems> cmdMove(
        new CmdDragSelectedBoardItems(*scene, true));
    cmdMove->resetAllTexts();
    execCmd(cmdMove.release());
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

bool BoardEditorState_Select::removeSelectedItems() noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    CmdRemoveSelectedBoardItems* cmd =
        new CmdRemoveSelectedBoardItems(*scene, getIgnoreLocks());
    if (execCmd(cmd)) {  // can throw
      // Note: If the command did nothing, it has already been deleted.
      execCmd(new CmdSimplifyBoardNetSegments(
          cmd->getModifiedNetSegments()));  // can throw
    }
    return true;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }
}

void BoardEditorState_Select::removePolygonVertices(
    BI_Polygon& polygon, const QVector<int> vertices) noexcept {
  try {
    Path path;
    for (int i = 0; i < polygon.getData().getPath().getVertices().count();
         ++i) {
      if (!vertices.contains(i)) {
        path.getVertices().append(polygon.getData().getPath().getVertices()[i]);
      }
    }
    if (polygon.getData().getPath().isClosed() &&
        path.getVertices().count() > 2) {
      path.close();
    }
    if (path.isClosed() && (path.getVertices().count() == 3)) {
      path.getVertices().removeLast();  // Avoid overlapping lines
    }
    if (path.getVertices().count() < 2) {
      return;  // Do not allow to create invalid polygons!
    }
    std::unique_ptr<CmdBoardPolygonEdit> cmd(new CmdBoardPolygonEdit(polygon));
    cmd->setPath(path, false);
    execCmd(cmd.release());
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
}

void BoardEditorState_Select::removePlaneVertices(
    BI_Plane& plane, const QVector<int> vertices) noexcept {
  try {
    Path path;
    for (int i = 0; i < plane.getOutline().getVertices().count(); ++i) {
      if (!vertices.contains(i)) {
        path.getVertices().append(plane.getOutline().getVertices()[i]);
      }
    }
    if (plane.getOutline().isClosed() && path.getVertices().count() > 2) {
      path.close();
    }
    if (path.isClosed() && (path.getVertices().count() == 3)) {
      path.getVertices().removeLast();  // Avoid overlapping lines
    }
    if (path.getVertices().count() < 2) {
      return;  // Do not allow to create invalid outlines!
    }
    std::unique_ptr<CmdBoardPlaneEdit> cmd(new CmdBoardPlaneEdit(plane));
    cmd->setOutline(path, false);
    execCmd(cmd.release());
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
}

void BoardEditorState_Select::removeZoneVertices(
    BI_Zone& zone, const QVector<int> vertices) noexcept {
  try {
    Path path;
    for (int i = 0; i < zone.getData().getOutline().getVertices().count();
         ++i) {
      if (!vertices.contains(i)) {
        path.getVertices().append(zone.getData().getOutline().getVertices()[i]);
      }
    }
    path.open();
    if (path.getVertices().count() < 2) {
      return;  // Do not allow to create invalid outlines!
    }
    std::unique_ptr<CmdBoardZoneEdit> cmd(new CmdBoardZoneEdit(zone));
    cmd->setOutline(path, false);
    execCmd(cmd.release());
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
}

void BoardEditorState_Select::startAddingPolygonVertex(
    BI_Polygon& polygon, int vertex, const Point& pos) noexcept {
  try {
    Q_ASSERT(vertex > 0);  // it must be the vertex *after* the clicked line
    Path path = polygon.getData().getPath();
    Point newPos = pos.mappedToGrid(getGridInterval());
    Angle newAngle = path.getVertices()[vertex - 1].getAngle();
    path.getVertices().insert(vertex, Vertex(newPos, newAngle));

    mSelectedPolygon = &polygon;
    mSelectedPolygonVertices = {vertex};
    mCmdPolygonEdit = std::make_unique<CmdBoardPolygonEdit>(polygon);
    mCmdPolygonEdit->setPath(path, true);
    mSubState = SubState::MovingPolygonVertices;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
}

void BoardEditorState_Select::startAddingPlaneVertex(
    BI_Plane& plane, int vertex, const Point& pos) noexcept {
  try {
    Q_ASSERT(vertex > 0);  // it must be the vertex *after* the clicked line
    Path path = plane.getOutline();
    Point newPos = pos.mappedToGrid(getGridInterval());
    Angle newAngle = path.getVertices()[vertex - 1].getAngle();
    path.getVertices().insert(vertex, Vertex(newPos, newAngle));

    mSelectedPlane = &plane;
    mSelectedPlaneVertices = {vertex};
    mCmdPlaneEdit = std::make_unique<CmdBoardPlaneEdit>(plane);
    mCmdPlaneEdit->setOutline(path, true);
    mSubState = SubState::MovingPlaneVertices;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
}

void BoardEditorState_Select::startAddingZoneVertex(BI_Zone& zone, int vertex,
                                                    const Point& pos) noexcept {
  try {
    Q_ASSERT(vertex > 0);  // it must be the vertex *after* the clicked line
    Path path = zone.getData().getOutline();
    Point newPos = pos.mappedToGrid(getGridInterval());
    Angle newAngle = path.getVertices()[vertex - 1].getAngle();
    path.getVertices().insert(vertex, Vertex(newPos, newAngle));

    mSelectedZone = &zone;
    mSelectedZoneVertices = {vertex};
    mCmdZoneEdit = std::make_unique<CmdBoardZoneEdit>(zone);
    mCmdZoneEdit->setOutline(path, true);
    mSubState = SubState::MovingZoneVertices;
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
}

bool BoardEditorState_Select::copySelectedItemsToClipboard() noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  try {
    const Point cursorPos = mAdapter.fsmMapGlobalPosToScenePos(QCursor::pos());
    BoardClipboardDataBuilder builder(*scene);
    std::unique_ptr<BoardClipboardData> data = builder.generate(cursorPos);
    qApp->clipboard()->setMimeData(data->toMimeData().release());
    mAdapter.fsmSetStatusBarMessage(tr("Copied to clipboard!"), 2000);
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
  }
  return true;
}

bool BoardEditorState_Select::startPaste(
    BoardGraphicsScene& scene, std::unique_ptr<BoardClipboardData> data,
    const std::optional<Point>& fixedPosition) {
  Q_ASSERT(data);

  // Update cursor position.
  mStartPos = mAdapter.fsmMapGlobalPosToScenePos(QCursor::pos());

  // Start undo command group.
  scene.clearSelection();
  mContext.undoStack.beginCmdGroup(tr("Paste Board Elements"));
  mSubState = SubState::Pasting;

  try {
    // Paste items.
    const Point offset = fixedPosition
        ? (*fixedPosition)
        : (mStartPos - data->getCursorPos()).mappedToGrid(getGridInterval());
    const bool addedSomething = mContext.undoStack.appendToCmdGroup(
        new CmdPasteBoardItems(scene, std::move(data), offset));  // can throw

    // Start moving the selected items (if interactive), abort if nothing
    // was pasted, or finish placement if fixed position was provided.
    if (addedSomething) {
      if (fixedPosition) {
        mContext.undoStack.commitCmdGroup();  // can throw
        mSubState = SubState::Idle;
      } else {
        mCmdDragSelectedItems = std::make_unique<CmdDragSelectedBoardItems>(
            scene, true, false, mStartPos);  // can throw
      }
      return true;
    } else {
      mContext.undoStack.abortCmdGroup();  // can throw
      mSubState = SubState::Idle;
    }
  } catch (const Exception& e) {
    mCmdDragSelectedItems.reset();
    if (mSubState == SubState::Pasting) {
      mSubState = SubState::Idle;
      mContext.undoStack.abortCmdGroup();
    }
    throw;
  }
  return false;
}

bool BoardEditorState_Select::findPolygonVerticesAtPosition(
    const Point& pos) noexcept {
  if (BoardGraphicsScene* scene = getActiveBoardScene()) {
    for (auto it = scene->getPolygons().begin();
         it != scene->getPolygons().end(); it++) {
      if (it.value()->isInEditMode() && it.value()->isSelected() &&
          ((!it.key()->getData().isLocked()) || getIgnoreLocks())) {
        mSelectedPolygonVertices =
            it.value()->getGraphicsItem().getVertexIndicesAtPosition(pos);
        if (!mSelectedPolygonVertices.isEmpty()) {
          mSelectedPolygon = it.key();
          return true;
        }
      }
    }
  }

  mSelectedPolygon = nullptr;
  mSelectedPolygonVertices.clear();
  return false;
}

bool BoardEditorState_Select::findPlaneVerticesAtPosition(
    const Point& pos) noexcept {
  if (BoardGraphicsScene* scene = getActiveBoardScene()) {
    for (auto it = scene->getPlanes().begin(); it != scene->getPlanes().end();
         it++) {
      if (it.value()->isInEditMode() && it.value()->isSelected() &&
          ((!it.key()->isLocked()) || getIgnoreLocks())) {
        mSelectedPlaneVertices = it.value()->getVertexIndicesAtPosition(pos);
        if (!mSelectedPlaneVertices.isEmpty()) {
          mSelectedPlane = it.key();
          return true;
        }
      }
    }
  }

  mSelectedPlane = nullptr;
  mSelectedPlaneVertices.clear();
  return false;
}

bool BoardEditorState_Select::findZoneVerticesAtPosition(
    const Point& pos) noexcept {
  if (BoardGraphicsScene* scene = getActiveBoardScene()) {
    for (auto it = scene->getZones().begin(); it != scene->getZones().end();
         it++) {
      if (it.value()->isInEditMode() && it.value()->isSelected() &&
          ((!it.key()->getData().isLocked()) || getIgnoreLocks())) {
        mSelectedZoneVertices = it.value()->getVertexIndicesAtPosition(pos);
        if (!mSelectedZoneVertices.isEmpty()) {
          mSelectedZone = it.key();
          return true;
        }
      }
    }
  }

  mSelectedZone = nullptr;
  mSelectedZoneVertices.clear();
  return false;
}

bool BoardEditorState_Select::measureSelectedItems(
    const BI_NetLine& netline) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return false;

  // Store UUIDs of visited netlines
  QSet<Uuid> visitedNetLines;
  visitedNetLines.insert(netline.getUuid());

  // Get the netline length. Then traverse the selected netlines first in one
  // direction, then in the other direction.
  UnsignedLength totalLength = netline.getLength();
  try {
    measureLengthInDirection(*scene, false, netline, visitedNetLines,
                             totalLength);  // can throw
    measureLengthInDirection(*scene, true, netline, visitedNetLines,
                             totalLength);  // can throw
  } catch (const Exception& e) {
    QMessageBox::critical(parentWidget(), tr("Error"), e.getMsg());
    return false;
  }

  // Query the total number of selected netlines
  BoardSelectionQuery query(*scene, true);
  query.addSelectedNetLines();
  int totalSelectedNetlines = query.getNetLines().size();

  // Show result
  QLocale locale;
  QString title = tr("Measurement Result");
  QString text =
      tr("Total length of %n trace segment(s): %2 mm / %3 in", "",
         visitedNetLines.count())
          .arg(Toolbox::floatToString(totalLength->toMm(), 6, locale),
               Toolbox::floatToString(totalLength->toInch(), 6, locale));
  if (totalSelectedNetlines == visitedNetLines.count()) {
    QMessageBox::information(parentWidget(), title, text);
  } else {
    text += "\n\n" +
        tr("WARNING: There are %1 trace segments selected, but "
           "not all of them are connected!")
            .arg(totalSelectedNetlines);
    QMessageBox::warning(parentWidget(), title, text);
  }

  return true;
}

void BoardEditorState_Select::measureLengthInDirection(
    BoardGraphicsScene& scene, bool directionBackwards,
    const BI_NetLine& netline, QSet<Uuid>& visitedNetLines,
    UnsignedLength& totalLength) {
  const BI_NetLineAnchor* currentAnchor =
      directionBackwards ? &netline.getP1() : &netline.getP2();

  for (;;) {
    const BI_NetLine* nextNetline = nullptr;
    for (BI_NetLine* nl : currentAnchor->getNetLines()) {
      // Don't visit a netline twice
      if (visitedNetLines.contains(nl->getUuid())) {
        continue;
      }
      // Only visit selected netlines
      BGI_NetLine* item = scene.getNetLines().value(nl).get();
      if (item && item->isSelected()) {
        if (nextNetline != nullptr) {
          // There's already another connected and selected netline
          throw LogicError(__FILE__, __LINE__,
                           tr("Selected trace segments may not branch!"));
        }

        totalLength += nl->getLength();
        nextNetline = nl;
        visitedNetLines.insert(nl->getUuid());
      }
    }
    if (nextNetline != nullptr) {
      currentAnchor = nextNetline->getOtherPoint(*currentAnchor);
    } else {
      break;
    }
  }
}

bool BoardEditorState_Select::openPropertiesDialog(
    std::shared_ptr<QGraphicsItem> item) {
  if (auto device = std::dynamic_pointer_cast<BGI_Device>(item)) {
    openDevicePropertiesDialog(device->getDevice());
    return true;
  } else if (auto pad = std::dynamic_pointer_cast<BGI_Pad>(item)) {
    if (pad->getPad().getNetSegment()) {
      openPadPropertiesDialog(pad->getPad());
      return true;
    }
  } else if (auto via = std::dynamic_pointer_cast<BGI_Via>(item)) {
    openViaPropertiesDialog(via->getVia());
    return true;
  } else if (auto plane = std::dynamic_pointer_cast<BGI_Plane>(item)) {
    openPlanePropertiesDialog(plane->getPlane());
    return true;
  } else if (auto zone = std::dynamic_pointer_cast<BGI_Zone>(item)) {
    openZonePropertiesDialog(zone->getZone());
    return true;
  } else if (auto polygon = std::dynamic_pointer_cast<BGI_Polygon>(item)) {
    openPolygonPropertiesDialog(polygon->getPolygon());
    return true;
  } else if (auto text = std::dynamic_pointer_cast<BGI_StrokeText>(item)) {
    openStrokeTextPropertiesDialog(text->getStrokeText());
    return true;
  } else if (auto hole = std::dynamic_pointer_cast<BGI_Hole>(item)) {
    openHolePropertiesDialog(hole->getHole());
    return true;
  }
  return false;
}

void BoardEditorState_Select::openDevicePropertiesDialog(
    BI_Device& device) noexcept {
  DeviceInstancePropertiesDialog dialog(
      mContext.workspace, mContext.project, device, mContext.undoStack,
      getLengthUnit(), "board_editor/device_properties_dialog", parentWidget());
  dialog.exec();
}

void BoardEditorState_Select::openPadPropertiesDialog(BI_Pad& pad) noexcept {
  BoardPadPropertiesDialog dialog(pad, mContext.undoStack, getLengthUnit(),
                                  "board_editor/pad_properties_dialog",
                                  parentWidget());
  dialog.exec();
}

void BoardEditorState_Select::openViaPropertiesDialog(BI_Via& via) noexcept {
  BoardViaPropertiesDialog dialog(
      mContext.project, via, mContext.undoStack, getLengthUnit(),
      "board_editor/via_properties_dialog", parentWidget());
  dialog.exec();
}

void BoardEditorState_Select::openPlanePropertiesDialog(
    BI_Plane& plane) noexcept {
  BoardPlanePropertiesDialog dialog(
      mContext.project, plane, mContext.undoStack, getLengthUnit(),
      "board_editor/plane_properties_dialog", parentWidget());

  // Make sure the plane is visible visible since it's useful to see the actual
  // plane fragments while the plane properties are modified.
  bool visible = plane.isVisible();
  plane.setVisible(true);

  dialog.exec();

  // Restore visibility
  plane.setVisible(visible);
}

void BoardEditorState_Select::openZonePropertiesDialog(BI_Zone& zone) noexcept {
  ZonePropertiesDialog dialog(
      zone, mContext.undoStack, getLengthUnit(), mContext.layers,
      "board_editor/zone_properties_dialog", parentWidget());
  dialog.exec();
}

void BoardEditorState_Select::openPolygonPropertiesDialog(
    BI_Polygon& polygon) noexcept {
  PolygonPropertiesDialog dialog(
      polygon, mContext.undoStack, getAllowedGeometryLayers(), getLengthUnit(),
      "board_editor/polygon_properties_dialog", parentWidget());
  dialog.exec();
}

void BoardEditorState_Select::openStrokeTextPropertiesDialog(
    BI_StrokeText& text) noexcept {
  StrokeTextPropertiesDialog dialog(
      text, mContext.undoStack, getAllowedGeometryLayers(), getLengthUnit(),
      "board_editor/stroke_text_properties_dialog", parentWidget());
  dialog.exec();
}

void BoardEditorState_Select::openHolePropertiesDialog(BI_Hole& hole) noexcept {
  HolePropertiesDialog dialog(hole, mContext.undoStack, getLengthUnit(),
                              "board_editor/hole_properties_dialog",
                              parentWidget());
  dialog.exec();
}

QList<BoardEditorState_Select::DeviceMenuItem>
    BoardEditorState_Select::getDeviceMenuItems(
        const ComponentInstance& cmpInst) const noexcept {
  QList<BoardEditorState_Select::DeviceMenuItem> items;
  try {
    const QSet<Uuid> cmpDevices = cmpInst.getCompatibleDevices();
    QSet<Uuid> devices = mContext.workspace.getLibraryDb().getComponentDevices(
        cmpInst.getLibComponent().getUuid());  // can throw
    foreach (const Uuid& deviceUuid, devices) {
      QString devName, pkgName;
      FilePath devFp =
          mContext.workspace.getLibraryDb().getLatest<Device>(deviceUuid);
      mContext.workspace.getLibraryDb().getTranslations<Device>(
          devFp, mContext.project.getLocaleOrder(), &devName);
      Uuid pkgUuid = Uuid::createRandom();  // only for initialization...
      mContext.workspace.getLibraryDb().getDeviceMetadata(devFp, nullptr,
                                                          &pkgUuid);
      FilePath pkgFp =
          mContext.workspace.getLibraryDb().getLatest<Package>(pkgUuid);
      mContext.workspace.getLibraryDb().getTranslations<Package>(
          pkgFp, mContext.project.getLocaleOrder(), &pkgName);

      DeviceMenuItem item{QString("%1 [%2]").arg(devName, pkgName), deviceUuid};
      if (cmpDevices.contains(deviceUuid)) {
        item.name += " ✔";
      }
      items.append(item);
    }

    // sort by name.
    Toolbox::sortNumeric(
        items,
        [](const QCollator& cmp, const DeviceMenuItem& lhs,
           const DeviceMenuItem& rhs) { return cmp(lhs.name, rhs.name); },
        Qt::CaseInsensitive, false);
  } catch (const Exception& e) {
    qCritical() << "Failed to list devices in context menu:" << e.getMsg();
  }
  return items;
}

void BoardEditorState_Select::scheduleUpdateAvailableFeatures() noexcept {
  if (mUpdateAvailableFeaturesTimer) mUpdateAvailableFeaturesTimer->start();
}

void BoardEditorState_Select::updateAvailableFeatures(
    bool doCrossProbe) noexcept {
  BoardGraphicsScene* scene = getActiveBoardScene();
  if (!scene) return;

  if (mUpdateAvailableFeaturesTimer) mUpdateAvailableFeaturesTimer->stop();

  std::optional<BoardEditorFsmAdapter::Features> features;
  QString infoText;
  if ((!mCmdPolygonEdit) && (!mCmdPlaneEdit) && (!mCmdZoneEdit)) {
    features = BoardEditorFsmAdapter::Features();

    if (!mCmdDragSelectedItems) {
      *features |= BoardEditorFsmAdapter::Feature::Select;
    }

    if (BoardClipboardData::isValid(qApp->clipboard()->mimeData()) ||
        FootprintClipboardData::isValid(qApp->clipboard()->mimeData())) {
      *features |= BoardEditorFsmAdapter::Feature::Paste;
    }

    BoardSelectionQuery query(*scene, true);
    query.addDeviceInstancesOfSelectedFootprints();
    query.addSelectedBoardPads();
    query.addSelectedVias();
    query.addSelectedNetPoints();
    query.addSelectedNetLines();
    query.addSelectedPlanes();
    query.addSelectedZones();
    query.addSelectedPolygons();
    query.addSelectedBoardStrokeTexts();
    query.addSelectedFootprintStrokeTexts();
    query.addSelectedHoles();
    if (!query.isResultEmpty()) {
      *features |= BoardEditorFsmAdapter::Feature::Cut;
      *features |= BoardEditorFsmAdapter::Feature::Copy;
      *features |= BoardEditorFsmAdapter::Feature::Remove;
      *features |= BoardEditorFsmAdapter::Feature::Rotate;
      *features |= BoardEditorFsmAdapter::Feature::Flip;
    }
    if (!query.getDeviceInstances().isEmpty()) {
      *features |= BoardEditorFsmAdapter::Feature::ResetTexts;
    }
    if (!query.getNetLines().isEmpty()) {
      *features |= BoardEditorFsmAdapter::Feature::ModifyLineWidth;
    }
    const BoardEditorFsmAdapter::Features conditionalFeatures =
        BoardEditorFsmAdapter::Feature::SnapToGrid |
        BoardEditorFsmAdapter::Feature::Lock |
        BoardEditorFsmAdapter::Feature::Unlock;
    foreach (auto ptr, query.getDeviceInstances()) {
      if (features->testFlags(conditionalFeatures)) {
        break;
      }
      if (!ptr->getPosition().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    foreach (auto ptr, query.getPads()) {
      if (features->testFlag(BoardEditorFsmAdapter::Feature::SnapToGrid)) {
        break;
      }
      if (!ptr->getPosition().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->getProperties().isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    foreach (auto ptr, query.getVias()) {
      if (features->testFlag(BoardEditorFsmAdapter::Feature::SnapToGrid)) {
        break;
      }
      if (!ptr->getPosition().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
    }
    foreach (auto ptr, query.getNetPoints()) {
      if (features->testFlag(BoardEditorFsmAdapter::Feature::SnapToGrid)) {
        break;
      }
      if (!ptr->getPosition().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
    }
    foreach (auto ptr, query.getPlanes()) {
      if (features->testFlags(conditionalFeatures)) {
        break;
      }
      if (!ptr->getOutline().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    foreach (auto ptr, query.getZones()) {
      if (features->testFlags(conditionalFeatures)) {
        break;
      }
      if (!ptr->getData().getOutline().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->getData().isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    foreach (auto ptr, query.getPolygons()) {
      if (features->testFlags(conditionalFeatures)) {
        break;
      }
      if (!ptr->getData().getPath().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->getData().isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    foreach (auto ptr, query.getStrokeTexts()) {
      if (features->testFlags(conditionalFeatures)) {
        break;
      }
      if (!ptr->getData().getPosition().isOnGrid(getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->getData().isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    foreach (auto ptr, query.getHoles()) {
      if (features->testFlags(conditionalFeatures)) {
        break;
      }
      if (!ptr->getData().getPath()->getVertices().first().getPos().isOnGrid(
              getGridInterval())) {
        *features |= BoardEditorFsmAdapter::Feature::SnapToGrid;
      }
      if (ptr->getData().isLocked()) {
        *features |= BoardEditorFsmAdapter::Feature::Unlock;
      } else {
        *features |= BoardEditorFsmAdapter::Feature::Lock;
      }
    }
    // Individual footprint pads cannot be modified, but must be selectable
    // for editing properties of their device, and for showing the info box.
    query.addSelectedFootprintPads();
    if ((!query.getDeviceInstances().isEmpty()) ||
        (!query.getPads().isEmpty()) || (!query.getVias().isEmpty()) ||
        (!query.getPlanes().isEmpty()) || (!query.getZones().isEmpty()) ||
        (!query.getPolygons().isEmpty()) ||
        (!query.getStrokeTexts().isEmpty()) || (!query.getHoles().isEmpty())) {
      *features |= BoardEditorFsmAdapter::Feature::Properties;
    }
    infoText = processSelection(*scene, query, doCrossProbe);
  } else {
    // Do not update features in other states.
  }
  if (features) {
    mAdapter.fsmSetFeatures(*features);
  }
  mAdapter.fsmSetViewInfoBoxText(infoText);
}

template <typename T>
struct InfoBoxValue {
  void add(T v) noexcept {
    if (value && (value != v)) {
      value = std::nullopt;
      multiple = true;
    } else {
      value = v;
    }
  }
  void setMultiple() noexcept { multiple = true; }
  bool hasMultiple() const noexcept { return multiple; }
  std::optional<T> get() const noexcept {
    return (!multiple) ? value : std::nullopt;
  }

private:
  std::optional<T> value;
  bool multiple = false;
};

QString BoardEditorState_Select::processSelection(
    BoardGraphicsScene& scene, const BoardSelectionQuery& query,
    bool doCrossProbe) const noexcept {
  const int totalCount = query.getResultCount();

  // Enter vertices edit mode if exactly one element is selected.
  if (totalCount > 0) {
    scene.updateVerticesEditMode(totalCount == 1, getIgnoreLocks());
  }

  // Abort early if no element is selected.
  if (totalCount == 0) {
    if (doCrossProbe) {
      mAdapter.fsmCrossProbe();
    }
    return QString();
  }

  // Collect selected objects. Generally, accept only a single kind of object
  // to be selected, except for cases where this is not good enough.
  const BI_Device* device = nullptr;
  const BI_Pad* pad = nullptr;
  InfoBoxValue<const NetSignal*> net;
  InfoBoxValue<const Layer*> layer;
  InfoBoxValue<std::pair<const Layer*, const Layer*>> layerSpan;  // Via
  InfoBoxValue<Length> height;  // Text height
  InfoBoxValue<Length> width;  // Trace, polygon line, text stroke
  InfoBoxValue<Length> drill;  // Hole, via drill
  InfoBoxValue<Length> size;  // Via size
  std::optional<Length> traceLength;  // Total length of selected traces
  std::optional<Length> pathMin;  // Shortest of the longest net segment paths
  std::optional<Length> pathMax;  // Longest of the longest net segment paths
  std::optional<Point> position;
  QSet<const NetSignal*> crossProbeNets;
  QSet<const ComponentInstance*> crossProbeComponents;
  QSet<const ComponentSignalInstance*> crossProbeComponentSignals;
  for (auto dev : query.getDeviceInstances()) {
    crossProbeComponents.insert(&dev->getComponentInstance());
  }
  if (!query.getDeviceInstances().isEmpty()) {
    // Devices have priority - any other objects are ignored.
    if (query.getDeviceInstances().count() == 1) {
      device = *query.getDeviceInstances().begin();
      position = device->getPosition();
    }
  } else if (query.getPads().count() == totalCount) {
    // Only pads selected.
    if (query.getPads().count() == 1) {
      pad = *query.getPads().begin();
      position = pad->getPosition();
      if (auto sig = pad->getComponentSignalInstance()) {
        crossProbeComponentSignals.insert(sig);
      }
      // Note: Not adding net since we want to have a specific order.
      // Note: Not adding layer since it seems obvious and thus unnecessary.
    }
  } else if (query.getHoles().count() == totalCount) {
    // Only holes selected.
    for (const BI_Hole* hole : query.getHoles()) {
      drill.add(*hole->getData().getDiameter());
      if (drill.hasMultiple()) break;
    }
    if (query.getHoles().count() == 1) {
      const QVector<Vertex>& vertices =
          (*query.getHoles().begin())->getData().getPath()->getVertices();
      if (vertices.count() == 1) {
        position = vertices.first().getPos();
      }
    }
  } else if (query.getStrokeTexts().count() == totalCount) {
    // Only stroke texts selected.
    for (const BI_StrokeText* text : query.getStrokeTexts()) {
      layer.add(&text->getData().getLayer());
      height.add(*text->getData().getHeight());
      width.add(*text->getData().getStrokeWidth());
      if (layer.hasMultiple() && height.hasMultiple() && width.hasMultiple()) {
        break;
      }
    }
  } else if (query.getPolygons().count() == totalCount) {
    // Only polygons selected.
    for (const BI_Polygon* polygon : query.getPolygons()) {
      layer.add(&polygon->getData().getLayer());
      width.add(*polygon->getData().getLineWidth());
      if (layer.hasMultiple() && width.hasMultiple()) break;
    }
  } else if (query.getVias().count() == totalCount) {
    // Only vias selected.
    for (const BI_Via* via : query.getVias()) {
      net.add(via->getNetSegment().getNetSignal());  // Can be nullptr
      drill.add(*via->getActualDrillDiameter());
      size.add(*via->getActualSize());
      layerSpan.add(std::make_pair(&via->getVia().getStartLayer(),
                                   &via->getVia().getEndLayer()));
      if (auto n = via->getNetSegment().getNetSignal()) {
        crossProbeNets.insert(n);
      }
    }
  } else if (query.getNetLines().count() + query.getNetPoints().count() +
                 query.getPads().count() + query.getPlanes().count() +
                 query.getVias().count() ==
             totalCount) {
    // A mix of net elements are selected. Find their common properties.
    if (!query.getVias().isEmpty()) {
      layer.setMultiple();
    }
    for (const BI_Via* via : query.getVias()) {
      net.add(via->getNetSegment().getNetSignal());  // Can be nullptr
      if (auto n = via->getNetSegment().getNetSignal()) {
        crossProbeNets.insert(n);
      }
    }
    for (const BI_Plane* plane : query.getPlanes()) {
      net.add(plane->getNetSignal());  // Can be nullptr
      layer.add(&plane->getLayer());
      if (auto n = plane->getNetSignal()) {
        crossProbeNets.insert(n);
      }
    }
    for (const BI_Pad* pad : query.getPads()) {
      if (auto sig = pad->getComponentSignalInstance()) {
        crossProbeComponentSignals.insert(sig);
      } else if (net.hasMultiple() && layer.hasMultiple()) {
        break;
      }
      net.add(pad->getNetSignal());  // Can be nullptr
      if (!pad->getProperties().isTht()) {
        layer.add(&pad->getSolderLayer());
      } else {
        layer.setMultiple();
      }
    }
    QHash<const BI_NetSegment*, int> netSegments;  // Selected net lines count
    if (!query.getNetLines().isEmpty()) {
      traceLength = Length(0);
    }
    for (const BI_NetLine* nl : query.getNetLines()) {
      net.add(nl->getNetSegment().getNetSignal());  // Can be nullptr
      ++netSegments[&nl->getNetSegment()];
      layer.add(&nl->getLayer());
      width.add(*nl->getWidth());
      *traceLength += *nl->getLength();
      if (auto n = nl->getNetSegment().getNetSignal()) {
        crossProbeNets.insert(n);
      }
    }
    // If only complete, loop-free net segments are selected, also determine
    // the shortest and longest of their longest paths.
    for (auto it = netSegments.begin(); it != netSegments.end(); it++) {
      const std::optional<Length> len =
          (it.value() == it.key()->getNetLines().count())
          ? it.key()->calcLongestPathLength()
          : std::nullopt;
      if (len) {
        pathMin = std::min(pathMin.value_or(*len), *len);
        pathMax = std::max(pathMax.value_or(*len), *len);
      } else {
        pathMin = std::nullopt;
        pathMax = std::nullopt;
        break;
      }
    }
  }

  // Cross-probe selected objects to other editors.
  if (doCrossProbe) {
    mAdapter.fsmCrossProbe(crossProbeNets, crossProbeComponents,
                           crossProbeComponentSignals,
                           GraphicsLayer::State::Enabled);
  }

  // Build key/value pairs for selected objects.
  QVector<std::pair<QString, QString>> keyValues;
  const LengthUnit& unit = getLengthUnit();
  auto formatLength = [&unit](const Length& l, int addDecimals = 1) {
    return Toolbox::floatToString(
        unit.convertToUnit(l),
        std::max(unit.getReasonableNumberOfDecimals() + addDecimals, 0),
        QLocale());
  };
  auto appendNet = [&](std::optional<const NetSignal*> v) {
    keyValues.append(std::make_pair(tr("Net"), (*v) ? *(*v)->getName() : "✖"));
    if ((*v) && (mContext.project.getCircuit().getNetClasses().count() > 1)) {
      keyValues.append(
          std::make_pair(tr("Class"), *(*v)->getNetClass().getName()));
    }
  };
  if (device) {
    const ComponentInstance& cmp = device->getComponentInstance();
    std::shared_ptr<const Part> part = device->getParts(std::nullopt).value(0);
    ProjectAttributeLookup lookup(*device, part);
    const QString value =
        AttributeSubstitutor::substitute(cmp.getValue(), lookup).simplified();
    QString mpn = "✖";
    if (auto ao = cmp.getAssemblyOptions().value(0)) {
      if (auto part = ao->getParts().value(0)) {
        mpn = *part->getMpn();
      }
    }
    keyValues.append(std::make_pair(tr("Name"), *cmp.getName()));
    const QString valueKey = tr("Value");
    const QString mpnKey = tr("MPN");
    if (value == mpn) {
      keyValues.append(std::make_pair(valueKey % "/" % mpnKey, value));
    } else {
      keyValues.append(std::make_pair(valueKey, value));
      keyValues.append(std::make_pair(mpnKey, mpn));
    }
    keyValues.append(std::make_pair(
        tr("Package"), *device->getLibPackage().getNames().getDefaultValue()));
  }
  if (pad) {
    if (const PackagePad* pkgPad = pad->getLibPackagePad()) {
      keyValues.append(std::make_pair(tr("Pad"), *pkgPad->getName()));
    }
    if (const ComponentSignalInstance* s = pad->getComponentSignalInstance()) {
      keyValues.append(
          std::make_pair(tr("Signal"), *s->getCompSignal().getName()));
    }
    appendNet(pad->getNetSignal());
    if (pad->getProperties().getShape() != FootprintPad::Shape::Custom) {
      keyValues.append(std::make_pair(
          tr("Size"),
          QString("%1 x %2 %3")
              .arg(formatLength(*pad->getProperties().getWidth()),
                   formatLength(*pad->getProperties().getHeight()),
                   unit.toShortStringTr())));
    }
    if (pad->getProperties().getHoles().count() == 1) {
      auto hole = pad->getProperties().getHoles().at(0);
      if (hole->isSlot() && (!hole->isMultiSegmentSlot()) &&
          (!hole->isCurvedSlot())) {
        const Length length =
            *hole->getDiameter() + *hole->getPath()->getTotalStraightLength();
        keyValues.append(std::make_pair(
            tr("Slot"),
            QString("%1 x %2 %3")
                .arg(formatLength(*hole->getDiameter()), formatLength(length),
                     unit.toShortStringTr())));
      } else {
        keyValues.append(std::make_pair(
            tr("Drill"),
            QString("%1 %2").arg(formatLength(*hole->getDiameter()),
                                 unit.toShortStringTr())));
      }
    }
  }
  if (auto v = net.get()) {
    appendNet(v);
  }
  if (auto v = layer.get()) {
    if (*v) {
      keyValues.append(std::make_pair(tr("Layer"), (*v)->getNameTr()));
    }
  }
  if (auto v = height.get()) {
    keyValues.append(std::make_pair(
        tr("Height"),
        QString("%1 %2").arg(formatLength(*v), unit.toShortStringTr())));
  }
  if (auto v = width.get()) {
    keyValues.append(std::make_pair(
        tr("Width"),
        QString("%1 %2").arg(formatLength(*v), unit.toShortStringTr())));
  }
  if (traceLength) {
    keyValues.append(
        std::make_pair(tr("Length"),
                       QString("%1 %2").arg(formatLength(*traceLength, -1),
                                            unit.toShortStringTr())));
  }
  if (pathMin && (pathMin != pathMax)) {
    keyValues.append(
        std::make_pair(tr("Path Min"),
                       QString("%1 %2").arg(formatLength(*pathMin, -1),
                                            unit.toShortStringTr())));
    keyValues.append(
        std::make_pair(tr("Path Max"),
                       QString("%1 %2").arg(formatLength(*pathMax, -1),
                                            unit.toShortStringTr())));
  } else if (pathMax && (pathMax != traceLength)) {
    keyValues.append(
        std::make_pair(tr("Path"),
                       QString("%1 %2").arg(formatLength(*pathMax, -1),
                                            unit.toShortStringTr())));
  }
  if (auto v = drill.get()) {
    keyValues.append(std::make_pair(
        tr("Drill"),
        QString("%1 %2").arg(formatLength(*v), unit.toShortStringTr())));
  }
  if (auto v = size.get()) {
    keyValues.append(std::make_pair(
        tr("Size"),
        QString("%1 %2").arg(formatLength(*v), unit.toShortStringTr())));
  }
  if (auto v = layerSpan.get()) {
    if ((v->first != &Layer::topCopper()) ||
        (v->second != &Layer::botCopper())) {
      keyValues.append(
          std::make_pair(tr("Start Layer"), v->first->getNameTr()));
      keyValues.append(std::make_pair(tr("End Layer"), v->second->getNameTr()));
    }
  }
  if (position) {
    keyValues.append(std::make_pair(
        tr("Position"),
        QString("%1, %2 %3")
            .arg(formatLength(position->getX()), formatLength(position->getY()),
                 unit.toShortStringTr())));
  }

  // Remove keys with empty values.
  keyValues.erase(std::remove_if(keyValues.begin(), keyValues.end(),
                                 [](const std::pair<QString, QString>& item) {
                                   return item.second.isEmpty();
                                 }),
                  keyValues.end());

  // Determine maximum key length.
  qsizetype maxKeyLen = 0U;
  for (const auto& item : keyValues) {
    maxKeyLen = std::max(maxKeyLen, item.first.length());
  }

  // Build string.
  QStringList lines;
  for (const auto& item : keyValues) {
    lines.append(item.first % ": " %
                 QString(" ").repeated(maxKeyLen - item.first.length()) %
                 item.second);
  }
  return lines.join("\n");
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
