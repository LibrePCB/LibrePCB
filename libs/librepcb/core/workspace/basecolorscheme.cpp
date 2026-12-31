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
#include "basecolorscheme.h"

#include "colorrole.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {

/*******************************************************************************
 *  Interface ColorScheme
 ******************************************************************************/

ColorScheme::Colors ColorScheme::getColors(
    const ColorRole& role) const noexcept {
  return getColors(role.getId());
}

ColorScheme::Colors ColorScheme::getColors(const QString& role) const noexcept {
  if (auto colors = tryGetColors(role)) {
    return *colors;
  }
  qCritical().nospace().noquote()
      << "Color scheme '" << getName() << "' (" << getUuid().toStr()
      << ") does not provide colors for role '" << role << "'.";
  return ColorScheme::Colors{};
}

std::optional<ColorScheme::Colors> ColorScheme::tryGetColors(
    const ColorRole& role) const noexcept {
  return tryGetColors(role.getId());
}

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

BaseColorScheme::BaseColorScheme(const Uuid& uuid, const QString& name,
                                 const QVector<Colors>& colors) noexcept
  : mUuid(uuid), mName(name), mColors(colors) {
}

BaseColorScheme::~BaseColorScheme() noexcept {
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

std::optional<ColorScheme::Colors> BaseColorScheme::tryGetColors(
    const QString& role) const noexcept {
  for (const Colors& item : mColors) {
    if (item.role->getId() == role) {
      return item;
    }
  }
  return std::nullopt;
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

BaseColorScheme BaseColorScheme::create(
    const char* uuid, const char* name,
    const QVector<Colors>& colors) noexcept {
  return BaseColorScheme(Uuid::fromString(uuid), name, colors);
}

/*******************************************************************************
 *  Schematic Color Schemes
 ******************************************************************************/

const BaseColorScheme& BaseColorScheme::schematicLibrePcbLight() noexcept {
  static const BaseColorScheme sObj = create(  //
      "9121eabe-55b3-4a7c-bffe-20115b8ad314",  // UUID
      "LibrePCB Light",  // Name
      {
          // Primary     Secondary   Role
          {"#ffffffff", "#ffa0a0a4", &ColorRole::schematicBackground()},
          {"#78ffffff", "#ff000000", &ColorRole::schematicOverlays()},
          {"#82ffffff", "#ff000000", &ColorRole::schematicInfoBox()},
          {"#ff78aaff", "#5096c8ff", &ColorRole::schematicSelection()},
          {"#32000000", "#80000000", &ColorRole::schematicReferences()},
          {"#ff000000", "#ff808080", &ColorRole::schematicFrames()},
          {"#ff008000", "#ff00ff00", &ColorRole::schematicWires()},
          {"#ff008000", "#ff00ff00", &ColorRole::schematicNetLabels()},
          {"#ff008eff", "#ff72c0ff", &ColorRole::schematicBuses()},
          {"#ff008eff", "#ff72c0ff", &ColorRole::schematicBusLabels()},
          {"#ff808080", "#ffa0a0a4", &ColorRole::schematicImageBorders()},
          {"#ff808080", "#ffa0a0a4", &ColorRole::schematicDocumentation()},
          {"#ff000080", "#ff0000ff", &ColorRole::schematicComments()},
          {"#ff808000", "#ffffff00", &ColorRole::schematicGuide()},
          {"#ff800000", "#ffff0000", &ColorRole::schematicOutlines()},
          {"#ffffffe1", "#ffffffcd", &ColorRole::schematicGrabAreas()},
          {"#1e0000ff", "#320000ff", &ColorRole::schematicHiddenGrabAreas()},
          {"#ff202020", "#ff808080", &ColorRole::schematicNames()},
          {"#ff505050", "#ffa0a0a4", &ColorRole::schematicValues()},
          {"#ff00ff00", "#7f00ff00", &ColorRole::schematicOptionalPins()},
          {"#ffff0000", "#7fff0000", &ColorRole::schematicRequiredPins()},
          {"#ff800000", "#ffff0000", &ColorRole::schematicPinLines()},
          {"#ff404040", "#ffa0a0a4", &ColorRole::schematicPinNames()},
          {"#ff404040", "#ffa0a0a4", &ColorRole::schematicPinNumbers()},
      });
  return sObj;
}

const BaseColorScheme& BaseColorScheme::schematicLibrePcbDark() noexcept {
  static const BaseColorScheme sObj = create(  //
      "e761ed45-b99d-4309-aa07-04bba9a80443",  // UUID
      "LibrePCB Dark",  // Name
      {
          // Primary     Secondary   Role
          {"#ff161616", "#ff474747", &ColorRole::schematicBackground()},
          {"#78000000", "#ffffff00", &ColorRole::schematicOverlays()},
          {"#82000000", "#ffffff00", &ColorRole::schematicInfoBox()},
          {"#ff78aaff", "#5096c8ff", &ColorRole::schematicSelection()},
          {"#54ffffff", "#9fffffff", &ColorRole::schematicReferences()},
          {"#ff9e0000", "#ffff0000", &ColorRole::schematicFrames()},
          {"#ff009a00", "#ff00ff00", &ColorRole::schematicWires()},
          {"#ff009a00", "#ff00ff00", &ColorRole::schematicNetLabels()},
          {"#ff0068ba", "#ff59b5ff", &ColorRole::schematicBuses()},
          {"#ff0068ba", "#ff59b5ff", &ColorRole::schematicBusLabels()},
          {"#ff5b5b5b", "#ffbababa", &ColorRole::schematicImageBorders()},
          {"#ffc0bfbc", "#ffffffff", &ColorRole::schematicDocumentation()},
          {"#ffb67700", "#ffffdb4b", &ColorRole::schematicComments()},
          {"#ffc0c000", "#ffffff00", &ColorRole::schematicGuide()},
          {"#ff9e0000", "#ffff0000", &ColorRole::schematicOutlines()},
          {"#ff393939", "#ff535353", &ColorRole::schematicGrabAreas()},
          {"#28ffffff", "#39ffffff", &ColorRole::schematicHiddenGrabAreas()},
          {"#ffdeddda", "#ffffffff", &ColorRole::schematicNames()},
          {"#ffc0c0c0", "#ffffffff", &ColorRole::schematicValues()},
          {"#ff009a00", "#ff00ff00", &ColorRole::schematicOptionalPins()},
          {"#ff9e0000", "#ffff0000", &ColorRole::schematicRequiredPins()},
          {"#ff9e0000", "#ffff0000", &ColorRole::schematicPinLines()},
          {"#ffe3e3e3", "#ffffffff", &ColorRole::schematicPinNames()},
          {"#ff9e0000", "#ffff0000", &ColorRole::schematicPinNumbers()},
      });
  return sObj;
}

const BaseColorScheme& BaseColorScheme::schematicSolarizedDark() noexcept {
  static const BaseColorScheme sObj = create(  //
      "63bb162f-032d-4aeb-bef9-9546d8e15eaa",  // UUID
      "Solarized Dark",  // Name
      {
          // Primary     Secondary   Role
          {"#ff002b36", "#ff5b5b5b", &ColorRole::schematicBackground()},
          {"#78000000", "#ffffff00", &ColorRole::schematicOverlays()},
          {"#82000000", "#ffffff00", &ColorRole::schematicInfoBox()},
          {"#846c71c4", "#506c71c4", &ColorRole::schematicSelection()},
          {"#72657b83", "#ffeee8d5", &ColorRole::schematicReferences()},
          {"#ff839496", "#ffeee8d5", &ColorRole::schematicFrames()},
          {"#ff859900", "#ffdeff00", &ColorRole::schematicWires()},
          {"#ff859900", "#ffdeff00", &ColorRole::schematicNetLabels()},
          {"#ff268bd2", "#ff00ffff", &ColorRole::schematicBuses()},
          {"#ff268bd2", "#ff00ffff", &ColorRole::schematicBusLabels()},
          {"#ff657b83", "#ffeee8d5", &ColorRole::schematicImageBorders()},
          {"#ffc0bcaf", "#ffffffff", &ColorRole::schematicDocumentation()},
          {"#ffd33682", "#ffff88c1", &ColorRole::schematicComments()},
          {"#ff2aa198", "#ff00ffec", &ColorRole::schematicGuide()},
          {"#ffcb4b16", "#ffff7e49", &ColorRole::schematicOutlines()},
          {"#ff134653", "#ff3d5b65", &ColorRole::schematicGrabAreas()},
          {"#79586e75", "#bb586e75", &ColorRole::schematicHiddenGrabAreas()},
          {"#ff93a1a1", "#fffdf6e3", &ColorRole::schematicNames()},
          {"#ff839496", "#fffdf6e3", &ColorRole::schematicValues()},
          {"#ff859900", "#ff00ff00", &ColorRole::schematicOptionalPins()},
          {"#ffdc322f", "#ffff0000", &ColorRole::schematicRequiredPins()},
          {"#ffcb4b16", "#ffff7e49", &ColorRole::schematicPinLines()},
          {"#ffb58900", "#fffcff69", &ColorRole::schematicPinNames()},
          {"#ff93a1a1", "#fffdf6e3", &ColorRole::schematicPinNumbers()},
      });
  return sObj;
}

/*******************************************************************************
 *  Board Color Schemes
 ******************************************************************************/

static QVector<BaseColorScheme::Colors> repeatedInnerCopperLayers(
    const QVector<std::pair<QColor, QColor>>& colors) noexcept {
  QVector<BaseColorScheme::Colors> items;
  const auto roles = ColorRole::boardCopperInner();
  for (int i = 0; i < roles.count(); ++i) {
    const auto& pair = colors.at(i % colors.count());
    items.append({pair.first, pair.second, roles.at(i)});
  }
  return items;
}

const BaseColorScheme& BaseColorScheme::boardLibrePcbLight() noexcept {
  static const BaseColorScheme sObj = create(  //
      "bb97f486-11ac-4325-b22b-1c22df4fcbdc",  // UUID
      "LibrePCB Light",  // Name
      QVector<Colors>{
          // Primary     Secondary   Role
          {"#fff6f6f1", "#ffbac1c2", &ColorRole::boardBackground()},
          {"#d0323c48", "#ffffe098", &ColorRole::boardOverlays()},
          {"#e0323c48", "#fffff3ce", &ColorRole::boardInfoBox()},
          {"#00000000", "#ffd94d00", &ColorRole::boardDrcMarker()},
          {"#ff125aa2", "#482279c9", &ColorRole::boardSelection()},
          {"#c85b656a", "#ff27343d", &ColorRole::boardFrames()},
          {"#ff30383c", "#ff070c10", &ColorRole::boardOutlines()},
          {"#dc00797a", "#ff004d55", &ColorRole::boardPlatedCutouts()},
          {"#e03b454b", "#ff121a21", &ColorRole::boardHoles()},
          {"#c0357447", "#ff124f28", &ColorRole::boardPads()},
          {"#cf417d59", "#ff184931", &ColorRole::boardVias()},
          {"#80747877", "#b0475658", &ColorRole::boardZones()},
          {"#ff000099", "#ff000055", &ColorRole::boardAirWires()},
          {"#dc62631a", "#ff383f06", &ColorRole::boardMeasures()},
          {"#c88a5100", "#ff573100", &ColorRole::boardAlignment()},
          {"#a66b583d", "#e03f382d", &ColorRole::boardDocumentation()},
          {"#dc82520c", "#ff513300", &ColorRole::boardComments()},
          {"#dc686515", "#ff413800", &ColorRole::boardGuide()},
          {"#c83e483c", "#ff202e1d", &ColorRole::boardNamesTop()},
          {"#c83e483c", "#ff202e1d", &ColorRole::boardNamesBot()},
          {"#c83a525e", "#ff203644", &ColorRole::boardValuesTop()},
          {"#c83a525e", "#ff203644", &ColorRole::boardValuesBot()},
          {"#e0444a49", "#ff192323", &ColorRole::boardLegendTop()},
          {"#e0444a49", "#ff192323", &ColorRole::boardLegendBot()},
          {"#a66b583d", "#e03f382d", &ColorRole::boardDocumentationTop()},
          {"#a66b583d", "#e03f382d", &ColorRole::boardDocumentationBot()},
          {"#cf007775", "#ff004c4c", &ColorRole::boardPackageOutlinesTop()},
          {"#cf007775", "#ff004c4c", &ColorRole::boardPackageOutlinesBot()},
          {"#b48c3178", "#ff5c1757", &ColorRole::boardCourtyardTop()},
          {"#b48c3178", "#ff5c1757", &ColorRole::boardCourtyardBot()},
          {"#16424e55", "#35424e55", &ColorRole::boardGrabAreasTop()},
          {"#16424e55", "#35424e55", &ColorRole::boardGrabAreasBot()},
          {"#25424e55", "#50424e55", &ColorRole::boardHiddenGrabAreasTop()},
          {"#25424e55", "#50424e55", &ColorRole::boardHiddenGrabAreasBot()},
          {"#b04e585e", "#e32e3538", &ColorRole::boardReferencesTop()},
          {"#b04e585e", "#e32e3538", &ColorRole::boardReferencesBot()},
          {"#3032664a", "#60538c66", &ColorRole::boardStopMaskTop()},
          {"#3032664a", "#60538c66", &ColorRole::boardStopMaskBot()},
          {"#30555d69", "#60808a91", &ColorRole::boardSolderPasteTop()},
          {"#30555d69", "#60808a91", &ColorRole::boardSolderPasteBot()},
          {"#82775d12", "#b45c4608", &ColorRole::boardFinishTop()},
          {"#82775d12", "#b45c4608", &ColorRole::boardFinishBot()},
          {"#64545860", "#90505a62", &ColorRole::boardGlueTop()},
          {"#64545860", "#90505a62", &ColorRole::boardGlueBot()},
          {"#96b13b27", "#c0a91d0c", &ColorRole::boardCopperTop()},
      } +
          repeatedInnerCopperLayers({
              {"#968e4289", "#c0692268"},  //
              {"#96936b19", "#c0705009"},  //
              {"#96256f68", "#c0095a51"},  //
              {"#9670549c", "#c053317e"},  //
              {"#96794c34", "#c063331d"},  //
              {"#96496533", "#c0304e18"},  //
          }) +
          QVector<Colors>{
              {"#96265f9e", "#c0084d9d", &ColorRole::boardCopperBot()},
          });
  return sObj;
}

const BaseColorScheme& BaseColorScheme::boardLibrePcbDark() noexcept {
  static const BaseColorScheme sObj = create(  //
      "c605f278-5210-472e-a59f-1b73a15aee2d",  // UUID
      "LibrePCB Dark",  // Name
      QVector<Colors>{
          // Primary     Secondary   Role
          {"#ff000000", "#ffa0a0a4", &ColorRole::boardBackground()},
          {"#78000000", "#ffffff00", &ColorRole::boardOverlays()},
          {"#82000000", "#ffffff00", &ColorRole::boardInfoBox()},
          {"#00000000", "#ffff7f00", &ColorRole::boardDrcMarker()},
          {"#ff78aaff", "#5096c8ff", &ColorRole::boardSelection()},
          {"#96e0e0e0", "#ffffffff", &ColorRole::boardFrames()},
          {"#c8ffffff", "#ffffffff", &ColorRole::boardOutlines()},
          {"#c800ddff", "#ff00ffff", &ColorRole::boardPlatedCutouts()},
          {"#c8ffffff", "#ffffffff", &ColorRole::boardHoles()},
          {"#966db515", "#b44efc14", &ColorRole::boardPads()},
          {"#966db515", "#b44efc14", &ColorRole::boardVias()},
          {"#80494949", "#a0666666", &ColorRole::boardZones()},
          {"#ffffff00", "#ffffff00", &ColorRole::boardAirWires()},
          {"#ff808000", "#ffa3b200", &ColorRole::boardMeasures()},
          {"#b4e59500", "#dcffbf00", &ColorRole::boardAlignment()},
          {"#76fbc697", "#b6fbc697", &ColorRole::boardDocumentation()},
          {"#b4e59500", "#dcffbf00", &ColorRole::boardComments()},
          {"#ff808000", "#ffa3b200", &ColorRole::boardGuide()},
          {"#96edffd8", "#dce0e0e0", &ColorRole::boardNamesTop()},
          {"#96edffd8", "#dce0e0e0", &ColorRole::boardNamesBot()},
          {"#96d8f2ff", "#dce0e0e0", &ColorRole::boardValuesTop()},
          {"#96d8f2ff", "#dce0e0e0", &ColorRole::boardValuesBot()},
          {"#bbffffff", "#ffffffff", &ColorRole::boardLegendTop()},
          {"#bbffffff", "#ffffffff", &ColorRole::boardLegendBot()},
          {"#76fbc697", "#b6fbc697", &ColorRole::boardDocumentationTop()},
          {"#76fbc697", "#b6fbc697", &ColorRole::boardDocumentationBot()},
          {"#c000ffff", "#ff00ffff", &ColorRole::boardPackageOutlinesTop()},
          {"#c000ffff", "#ff00ffff", &ColorRole::boardPackageOutlinesBot()},
          {"#c0ff00ff", "#ffff00ff", &ColorRole::boardCourtyardTop()},
          {"#c0ff00ff", "#ffff00ff", &ColorRole::boardCourtyardBot()},
          {"#14ffffff", "#32ffffff", &ColorRole::boardGrabAreasTop()},
          {"#14ffffff", "#32ffffff", &ColorRole::boardGrabAreasBot()},
          {"#28ffffff", "#46ffffff", &ColorRole::boardHiddenGrabAreasTop()},
          {"#28ffffff", "#46ffffff", &ColorRole::boardHiddenGrabAreasBot()},
          {"#64ffffff", "#b4ffffff", &ColorRole::boardReferencesTop()},
          {"#64ffffff", "#b4ffffff", &ColorRole::boardReferencesBot()},
          {"#30ffffff", "#60ffffff", &ColorRole::boardStopMaskTop()},
          {"#30ffffff", "#60ffffff", &ColorRole::boardStopMaskBot()},
          {"#20e0e0e0", "#40e0e0e0", &ColorRole::boardSolderPasteTop()},
          {"#20e0e0e0", "#40e0e0e0", &ColorRole::boardSolderPasteBot()},
          {"#82ff0000", "#82ff0000", &ColorRole::boardFinishTop()},
          {"#82ff0000", "#82ff0000", &ColorRole::boardFinishBot()},
          {"#64e0e0e0", "#78e0e0e0", &ColorRole::boardGlueTop()},
          {"#64e0e0e0", "#78e0e0e0", &ColorRole::boardGlueBot()},
          {"#96cc0802", "#c0ff0800", &ColorRole::boardCopperTop()},
      } +
          repeatedInnerCopperLayers({
              {"#96cc57ff", "#c0da84ff"},  //
              {"#96e50063", "#c0e50063"},  //
              {"#96ee5c9b", "#c0ff4c99"},  //
              {"#96e2a1ff", "#c0e9baff"},  //
              {"#96a70049", "#c0cc0058"},  //
              {"#967b20a3", "#c09739bf"},  //
          }) +
          QVector<Colors>{
              {"#964578cc", "#c00a66fc", &ColorRole::boardCopperBot()},
          });
  return sObj;
}

/*******************************************************************************
 *  3D View Color Schemes
 ******************************************************************************/

// Notes:
// - Use a background color which ensures good contrast to both black and
//   white STEP models.
// - The secondary background color is used e.g. for overlay buttons.

const BaseColorScheme& BaseColorScheme::view3dLibrePcbLight() noexcept {
  static const BaseColorScheme sObj = create(  //
      "b3c5c2ed-45bc-47f5-b639-3713c6db826d",  // UUID
      "LibrePCB Light",  // Name
      {
          {"#ffe6f2ff", "#ff000000", &ColorRole::board3dBackground()},
      });
  return sObj;
}

const BaseColorScheme& BaseColorScheme::view3dLibrePcbDark() noexcept {
  static const BaseColorScheme sObj = create(  //
      "a8fa456b-bb69-4b18-b708-4c727a7d6547",  // UUID
      "LibrePCB Dark",  // Name
      {
          {"#ff24242d", "#ffa8a8a8", &ColorRole::board3dBackground()},
      });
  return sObj;
}

const BaseColorScheme& BaseColorScheme::view3dSolarizedDark() noexcept {
  static const BaseColorScheme sObj = create(  //
      "633f0db1-9353-4fa7-9a60-9a18aae3d869",  // UUID
      "Solarized Dark",  // Name
      {
          {"#ff002b36", "#ff839496", &ColorRole::board3dBackground()},
      });
  return sObj;
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb
