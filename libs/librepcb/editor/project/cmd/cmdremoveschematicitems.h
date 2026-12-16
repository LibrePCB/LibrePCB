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

#ifndef LIBREPCB_EDITOR_CMDREMOVESCHEMATICITEMS_H
#define LIBREPCB_EDITOR_CMDREMOVESCHEMATICITEMS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../../undocommandgroup.h"

#include <librepcb/core/project/schematic/schematicnetsegmentsplitter.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class ComponentSignalInstance;
class NetSignal;
class SI_BusJunction;
class SI_BusLabel;
class SI_BusLine;
class SI_BusSegment;
class SI_Image;
class SI_NetLabel;
class SI_NetLine;
class SI_NetPoint;
class SI_NetSegment;
class SI_Polygon;
class SI_Symbol;
class SI_Text;
class Schematic;

namespace editor {

/*******************************************************************************
 *  Class CmdRemoveSchematicItems
 ******************************************************************************/

/**
 * @brief The CmdRemoveSchematicItems class
 */
class CmdRemoveSchematicItems final : public UndoCommandGroup {
  struct Segment {
    NetSignal* net;
    SchematicNetSegmentSplitter::Segment elements;
  };
  struct BusSegmentItems {
    QSet<SI_BusJunction*> junctions;
    QSet<SI_BusLine*> lines;
    QSet<SI_BusLabel*> labels;
  };
  struct NetSegmentItems {
    QSet<SI_NetPoint*> netpoints;
    QSet<SI_NetLine*> netlines;
    QSet<SI_NetLabel*> netlabels;
  };

public:
  // Constructors / Destructor
  CmdRemoveSchematicItems() = delete;
  CmdRemoveSchematicItems(const CmdRemoveSchematicItems& other) = delete;
  explicit CmdRemoveSchematicItems(Schematic& schematic) noexcept;
  ~CmdRemoveSchematicItems() noexcept override;

  // Set items to remove
  void removeSymbols(const QSet<SI_Symbol*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mSymbols += set;
  }
  void removeBusJunctions(const QSet<SI_BusJunction*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mBusJunctions += set;
  }
  void removeBusLines(const QSet<SI_BusLine*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mBusLines += set;
  }
  void removeBusLabels(const QSet<SI_BusLabel*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mBusLabels += set;
  }
  void removeNetPoints(const QSet<SI_NetPoint*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mNetPoints += set;
  }
  void removeNetLines(const QSet<SI_NetLine*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mNetLines += set;
  }
  void removeNetLabels(const QSet<SI_NetLabel*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mNetLabels += set;
  }
  void removePolygons(const QSet<SI_Polygon*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mPolygons += set;
  }
  void removeTexts(const QSet<SI_Text*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mTexts += set;
  }
  void removeImages(const QSet<SI_Image*>& set) {
    Q_ASSERT(!wasEverExecuted());
    mImages += set;
  }

  // Output
  const QSet<SI_BusSegment*>& getModifiedBusSegments() const noexcept {
    return mModifiedBusSegments;
  }
  const QSet<SI_NetSegment*>& getModifiedNetSegments() const noexcept {
    return mModifiedNetSegments;
  }

  // Operator Overloadings
  CmdRemoveSchematicItems& operator=(const CmdRemoveSchematicItems& other) =
      delete;

private:  // Methods
  /// @copydoc ::librepcb::editor::UndoCommand::performExecute()
  bool performExecute() override;

  void removeNetSegmentItems(SI_NetSegment& netsegment,
                             const QSet<SI_NetPoint*>& netpointsToRemove,
                             const QSet<SI_NetLine*>& netlinesToRemove,
                             const QSet<SI_NetLabel*>& netlabelsToRemove,
                             const QSet<SI_BusJunction*>& busJunctionsToReplace,
                             QVector<Segment>& remainingNetSegments);
  void removeBusSegmentItems(
      SI_BusSegment& busSegment, const QSet<SI_BusJunction*>& junctionsToRemove,
      const QSet<SI_BusLine*>& linesToRemove,
      const QSet<SI_BusLabel*>& labelsToRemove,
      QHash<NetLineAnchor, NetLineAnchor>& replacedBusJunctions);
  void addRemainingNetSegmentItems(
      const QVector<Segment>& remainingNetSegments,
      const QHash<NetLineAnchor, NetLineAnchor>& replacedBusJunctions);
  void removeSymbol(SI_Symbol& symbol);
  void disconnectComponentSignalInstance(ComponentSignalInstance& signal);

private:  // Data
  Schematic& mSchematic;

  // Items to remove
  QSet<SI_Symbol*> mSymbols;
  QSet<SI_BusJunction*> mBusJunctions;
  QSet<SI_BusLine*> mBusLines;
  QSet<SI_BusLabel*> mBusLabels;
  QSet<SI_NetPoint*> mNetPoints;
  QSet<SI_NetLine*> mNetLines;
  QSet<SI_NetLabel*> mNetLabels;
  QSet<SI_Polygon*> mPolygons;
  QSet<SI_Text*> mTexts;
  QSet<SI_Image*> mImages;

  // Output
  QSet<SI_BusSegment*> mModifiedBusSegments;
  QSet<SI_NetSegment*> mModifiedNetSegments;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
