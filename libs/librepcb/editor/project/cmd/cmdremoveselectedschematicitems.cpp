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
#include "cmdremoveselectedschematicitems.h"

#include "../schematic/schematicgraphicsscene.h"
#include "../schematic/schematicselectionquery.h"
#include "cmdremoveschematicitems.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

CmdRemoveSelectedSchematicItems::CmdRemoveSelectedSchematicItems(
    SchematicGraphicsScene& scene) noexcept
  : UndoCommand(tr("Remove Schematic Elements")), mScene(scene) {
}

CmdRemoveSelectedSchematicItems::~CmdRemoveSelectedSchematicItems() noexcept {
}

/*******************************************************************************
 *  Public Methods
 ******************************************************************************/

QSet<SI_BusSegment*> CmdRemoveSelectedSchematicItems::getModifiedBusSegments()
    const noexcept {
  return mWrappedCommand ? mWrappedCommand->getModifiedBusSegments()
                         : QSet<SI_BusSegment*>{};
}

QSet<SI_NetSegment*> CmdRemoveSelectedSchematicItems::getModifiedNetSegments()
    const noexcept {
  return mWrappedCommand ? mWrappedCommand->getModifiedNetSegments()
                         : QSet<SI_NetSegment*>{};
}

/*******************************************************************************
 *  Inherited from UndoCommand
 ******************************************************************************/

bool CmdRemoveSelectedSchematicItems::performExecute() {
  // get all selected items
  SchematicSelectionQuery query(mScene);
  query.addSelectedSymbols();
  query.addSelectedBusLines();
  query.addSelectedBusLabels();
  query.addSelectedNetLines();
  query.addSelectedNetLabels();
  query.addSelectedPolygons();
  query.addSelectedSchematicTexts();
  query.addSelectedSymbolTexts();
  query.addSelectedImages();
  query.addJunctionsOfBusLines(true);
  query.addNetPointsOfNetLines(true);
  query.addNetLinesOfSymbolPins();

  // clear selection because these items will be removed now
  mScene.clearSelection();

  // remove items
  mWrappedCommand =
      std::make_unique<CmdRemoveSchematicItems>(mScene.getSchematic());
  mWrappedCommand->removeSymbols(query.getSymbols());
  mWrappedCommand->removeBusJunctions(query.getBusJunctions());
  mWrappedCommand->removeBusLines(query.getBusLines());
  mWrappedCommand->removeBusLabels(query.getBusLabels());
  mWrappedCommand->removeNetPoints(query.getNetPoints());
  mWrappedCommand->removeNetLines(query.getNetLines());
  mWrappedCommand->removeNetLabels(query.getNetLabels());
  mWrappedCommand->removePolygons(query.getPolygons());
  mWrappedCommand->removeTexts(query.getTexts());
  mWrappedCommand->removeImages(query.getImages());
  return mWrappedCommand->execute();
}

void CmdRemoveSelectedSchematicItems::performUndo() {
  mWrappedCommand->undo();
}

void CmdRemoveSelectedSchematicItems::performRedo() {
  mWrappedCommand->redo();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
