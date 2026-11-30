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
#include "colorrole.h"

#include "../types/layer.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

ColorRole::ColorRole(const QString& id, const char* nameNoTr,
                     const QString& nameSuffix) noexcept
  : mId(id), mNameNoTr(nameNoTr), mNameSuffix(nameSuffix) {
}

ColorRole::~ColorRole() noexcept {
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

QString ColorRole::getNameTr() const noexcept {
  // Lazy load required to fix https://github.com/LibrePCB/LibrePCB/issues/1357.
  return QCoreApplication::translate("ColorRole", mNameNoTr) % mNameSuffix;
}

/*******************************************************************************
 *  Schematic Color Roles
 ******************************************************************************/

const ColorRole& ColorRole::schematicBackground() noexcept {
  static ColorRole sObj("schematic_background", QT_TR_NOOP("Background/Grid"));
  return sObj;
}

const ColorRole& ColorRole::schematicOverlays() noexcept {
  static ColorRole sObj("schematic_overlays", QT_TR_NOOP("Overlays"));
  return sObj;
}

const ColorRole& ColorRole::schematicInfoBox() noexcept {
  static ColorRole sObj("schematic_info_box", QT_TR_NOOP("Info Box"));
  return sObj;
}

const ColorRole& ColorRole::schematicSelection() noexcept {
  static ColorRole sObj("schematic_selection", QT_TR_NOOP("Selection"));
  return sObj;
}

const ColorRole& ColorRole::schematicReferences() noexcept {
  static ColorRole sObj("schematic_references", QT_TR_NOOP("References"));
  return sObj;
}

const ColorRole& ColorRole::schematicFrames() noexcept {
  static ColorRole sObj("schematic_frames", QT_TR_NOOP("Frames"));
  return sObj;
}

const ColorRole& ColorRole::schematicWires() noexcept {
  static ColorRole sObj("schematic_wires", QT_TR_NOOP("Wires"));
  return sObj;
}

const ColorRole& ColorRole::schematicNetLabels() noexcept {
  static ColorRole sObj("schematic_net_labels", QT_TR_NOOP("Net Labels"));
  return sObj;
}

const ColorRole& ColorRole::schematicBuses() noexcept {
  static ColorRole sObj("schematic_buses", QT_TR_NOOP("Buses"));
  return sObj;
}

const ColorRole& ColorRole::schematicBusLabels() noexcept {
  static ColorRole sObj("schematic_bus_labels", QT_TR_NOOP("Bus Labels"));
  return sObj;
}

const ColorRole& ColorRole::schematicImageBorders() noexcept {
  static ColorRole sObj("schematic_image_borders", QT_TR_NOOP("Image Borders"));
  return sObj;
}

const ColorRole& ColorRole::schematicDocumentation() noexcept {
  static ColorRole sObj("schematic_documentation", QT_TR_NOOP("Documentation"));
  return sObj;
}

const ColorRole& ColorRole::schematicComments() noexcept {
  static ColorRole sObj("schematic_comments", QT_TR_NOOP("Comments"));
  return sObj;
}

const ColorRole& ColorRole::schematicGuide() noexcept {
  static ColorRole sObj("schematic_guide", QT_TR_NOOP("Guide"));
  return sObj;
}

const ColorRole& ColorRole::schematicOutlines() noexcept {
  static ColorRole sObj("schematic_outlines", QT_TR_NOOP("Outlines"));
  return sObj;
}

const ColorRole& ColorRole::schematicGrabAreas() noexcept {
  static ColorRole sObj("schematic_grab_areas", QT_TR_NOOP("Grab Areas"));
  return sObj;
}

const ColorRole& ColorRole::schematicHiddenGrabAreas() noexcept {
  static ColorRole sObj("schematic_hidden_grab_areas",
                        QT_TR_NOOP("Hidden Grab Areas"));
  return sObj;
}

const ColorRole& ColorRole::schematicNames() noexcept {
  static ColorRole sObj("schematic_names", QT_TR_NOOP("Names"));
  return sObj;
}

const ColorRole& ColorRole::schematicValues() noexcept {
  static ColorRole sObj("schematic_values", QT_TR_NOOP("Values"));
  return sObj;
}

const ColorRole& ColorRole::schematicOptionalPins() noexcept {
  static ColorRole sObj("schematic_optional_pins", QT_TR_NOOP("Optional Pins"));
  return sObj;
}

const ColorRole& ColorRole::schematicRequiredPins() noexcept {
  static ColorRole sObj("schematic_required_pins", QT_TR_NOOP("Required Pins"));
  return sObj;
}

const ColorRole& ColorRole::schematicPinLines() noexcept {
  static ColorRole sObj("schematic_pin_lines", QT_TR_NOOP("Pin Lines"));
  return sObj;
}

const ColorRole& ColorRole::schematicPinNames() noexcept {
  static ColorRole sObj("schematic_pin_names", QT_TR_NOOP("Pin Names"));
  return sObj;
}

const ColorRole& ColorRole::schematicPinNumbers() noexcept {
  static ColorRole sObj("schematic_pin_numbers", QT_TR_NOOP("Pin Numbers"));
  return sObj;
}

/*******************************************************************************
 *  Board 2D Color Roles
 ******************************************************************************/

const ColorRole& ColorRole::boardBackground() noexcept {
  static ColorRole sObj("board_background", QT_TR_NOOP("Background/Grid"));
  return sObj;
}

const ColorRole& ColorRole::boardOverlays() noexcept {
  static ColorRole sObj("board_overlays", QT_TR_NOOP("Overlays"));
  return sObj;
}

const ColorRole& ColorRole::boardInfoBox() noexcept {
  static ColorRole sObj("board_info_box", QT_TR_NOOP("Info Box"));
  return sObj;
}

const ColorRole& ColorRole::boardSelection() noexcept {
  static ColorRole sObj("board_selection", QT_TR_NOOP("Selection"));
  return sObj;
}

const ColorRole& ColorRole::boardDrcMarker() noexcept {
  static ColorRole sObj("board_drc_marker", QT_TR_NOOP("DRC Marker"));
  return sObj;
}

const ColorRole& ColorRole::boardFrames() noexcept {
  static ColorRole sObj("board_frames", QT_TR_NOOP("Frames"));
  return sObj;
}

const ColorRole& ColorRole::boardOutlines() noexcept {
  static ColorRole sObj("board_outlines", QT_TR_NOOP("Outlines"));
  return sObj;
}

const ColorRole& ColorRole::boardPlatedCutouts() noexcept {
  static ColorRole sObj("board_plated_cutouts", QT_TR_NOOP("Plated Cutouts"));
  return sObj;
}

const ColorRole& ColorRole::boardHoles() noexcept {
  static ColorRole sObj("board_holes", QT_TR_NOOP("Holes"));
  return sObj;
}

const ColorRole& ColorRole::boardPads() noexcept {
  static ColorRole sObj("board_pads", QT_TR_NOOP("Pads"));
  return sObj;
}

const ColorRole& ColorRole::boardVias() noexcept {
  static ColorRole sObj("board_vias", QT_TR_NOOP("Vias"));
  return sObj;
}

const ColorRole& ColorRole::boardZones() noexcept {
  static ColorRole sObj("board_zones", QT_TR_NOOP("Zones"));
  return sObj;
}

const ColorRole& ColorRole::boardAirWires() noexcept {
  static ColorRole sObj("board_airwires", QT_TR_NOOP("Air Wires"));
  return sObj;
}

const ColorRole& ColorRole::boardMeasures() noexcept {
  static ColorRole sObj("board_measures", QT_TR_NOOP("Measures"));
  return sObj;
}

const ColorRole& ColorRole::boardAlignment() noexcept {
  static ColorRole sObj("board_alignment", QT_TR_NOOP("Alignment"));
  return sObj;
}

const ColorRole& ColorRole::boardDocumentation() noexcept {
  static ColorRole sObj("board_documentation", QT_TR_NOOP("Documentation"));
  return sObj;
}

const ColorRole& ColorRole::boardComments() noexcept {
  static ColorRole sObj("board_comments", QT_TR_NOOP("Comments"));
  return sObj;
}

const ColorRole& ColorRole::boardGuide() noexcept {
  static ColorRole sObj("board_guide", QT_TR_NOOP("Guide"));
  return sObj;
}

const ColorRole& ColorRole::boardNamesTop() noexcept {
  static ColorRole sObj("board_names_top", QT_TR_NOOP("Names Top"));
  return sObj;
}

const ColorRole& ColorRole::boardNamesBot() noexcept {
  static ColorRole sObj("board_names_bottom", QT_TR_NOOP("Names Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardValuesTop() noexcept {
  static ColorRole sObj("board_values_top", QT_TR_NOOP("Values Top"));
  return sObj;
}

const ColorRole& ColorRole::boardValuesBot() noexcept {
  static ColorRole sObj("board_values_bottom", QT_TR_NOOP("Values Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardLegendTop() noexcept {
  static ColorRole sObj("board_legend_top", QT_TR_NOOP("Legend Top"));
  return sObj;
}

const ColorRole& ColorRole::boardLegendBot() noexcept {
  static ColorRole sObj("board_legend_bottom", QT_TR_NOOP("Legend Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardDocumentationTop() noexcept {
  static ColorRole sObj("board_documentation_top",
                        QT_TR_NOOP("Documentation Top"));
  return sObj;
}

const ColorRole& ColorRole::boardDocumentationBot() noexcept {
  static ColorRole sObj("board_documentation_bottom",
                        QT_TR_NOOP("Documentation Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardPackageOutlinesTop() noexcept {
  static ColorRole sObj("board_package_outlines_top",
                        QT_TR_NOOP("Package Outlines Top"));
  return sObj;
}

const ColorRole& ColorRole::boardPackageOutlinesBot() noexcept {
  static ColorRole sObj("board_package_outlines_bottom",
                        QT_TR_NOOP("Package Outlines Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardCourtyardTop() noexcept {
  static ColorRole sObj("board_courtyard_top", QT_TR_NOOP("Courtyard Top"));
  return sObj;
}

const ColorRole& ColorRole::boardCourtyardBot() noexcept {
  static ColorRole sObj("board_courtyard_bottom",
                        QT_TR_NOOP("Courtyard Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardGrabAreasTop() noexcept {
  static ColorRole sObj("board_grab_areas_top", QT_TR_NOOP("Grab Areas Top"));
  return sObj;
}

const ColorRole& ColorRole::boardGrabAreasBot() noexcept {
  static ColorRole sObj("board_grab_areas_bottom",
                        QT_TR_NOOP("Grab Areas Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardHiddenGrabAreasTop() noexcept {
  static ColorRole sObj("board_hidden_grab_areas_top",
                        QT_TR_NOOP("Hidden Grab Areas Top"));
  return sObj;
}

const ColorRole& ColorRole::boardHiddenGrabAreasBot() noexcept {
  static ColorRole sObj("board_hidden_grab_areas_bottom",
                        QT_TR_NOOP("Hidden Grab Areas Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardReferencesTop() noexcept {
  static ColorRole sObj("board_references_top", QT_TR_NOOP("References Top"));
  return sObj;
}

const ColorRole& ColorRole::boardReferencesBot() noexcept {
  static ColorRole sObj("board_references_bottom",
                        QT_TR_NOOP("References Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardStopMaskTop() noexcept {
  static ColorRole sObj("board_stop_mask_top", QT_TR_NOOP("Stop Mask Top"));
  return sObj;
}

const ColorRole& ColorRole::boardStopMaskBot() noexcept {
  static ColorRole sObj("board_stop_mask_bottom",
                        QT_TR_NOOP("Stop Mask Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardSolderPasteTop() noexcept {
  static ColorRole sObj("board_solder_paste_top",
                        QT_TR_NOOP("Solder Paste Top"));
  return sObj;
}

const ColorRole& ColorRole::boardSolderPasteBot() noexcept {
  static ColorRole sObj("board_solder_paste_bottom",
                        QT_TR_NOOP("Solder Paste Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardFinishTop() noexcept {
  static ColorRole sObj("board_finish_top", QT_TR_NOOP("Finish Top"));
  return sObj;
}

const ColorRole& ColorRole::boardFinishBot() noexcept {
  static ColorRole sObj("board_finish_bottom", QT_TR_NOOP("Finish Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardGlueTop() noexcept {
  static ColorRole sObj("board_glue_top", QT_TR_NOOP("Glue Top"));
  return sObj;
}

const ColorRole& ColorRole::boardGlueBot() noexcept {
  static ColorRole sObj("board_glue_bottom", QT_TR_NOOP("Glue Bottom"));
  return sObj;
}

const ColorRole& ColorRole::boardCopperTop() noexcept {
  static ColorRole sObj("board_copper_top", QT_TR_NOOP("Copper Top"));
  return sObj;
}

QString ColorRole::boardCopperInnerId(int number) noexcept {
  return QString("board_copper_inner_%1").arg(number);
}

const QVector<const ColorRole*>& ColorRole::boardCopperInner() noexcept {
  // Thread-safe static initialization.
  static QVector<const ColorRole*> sObj = []() {
    QVector<const ColorRole*> list;
    for (int i = 1; i <= Layer::innerCopperCount(); ++i) {
      list.append(new ColorRole(boardCopperInnerId(i),
                                QT_TR_NOOP("Inner Copper"),
                                QString(" %1").arg(i)));
    }
    return list;
  }();
  return sObj;
}

const ColorRole* ColorRole::boardCopperInner(int number) noexcept {
  return boardCopperInner().value(number - 1);
}

const ColorRole& ColorRole::boardCopperBot() noexcept {
  static ColorRole sObj("board_copper_bottom", QT_TR_NOOP("Copper Bottom"));
  return sObj;
}

/*******************************************************************************
 *  Board 3D Color Roles
 ******************************************************************************/

const ColorRole& ColorRole::board3dBackground() noexcept {
  static ColorRole sObj("3d_background", QT_TR_NOOP("Background/Foreground"));
  return sObj;
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb
