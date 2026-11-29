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
#include "graphicsexportrpc.h"

#include "../../guiapplication.h"
#include "../../project/board/boardeditor.h"
#include "../../project/projecteditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../rpcnotification.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpclibraryhelpers.h"
#include "rpctypes.h"

#include <librepcb/core/application.h>
#include <librepcb/core/export/graphicsexport.h>
#include <librepcb/core/fileio/fileutils.h>
#include <librepcb/core/library/pkg/footprint.h>
#include <librepcb/core/library/pkg/footprintpainter.h>
#include <librepcb/core/library/sym/symbolpainter.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/boardpainter.h>
#include <librepcb/core/project/board/realisticboardpainter.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/project/schematic/schematic.h>
#include <librepcb/core/project/schematic/schematicpainter.h>
#include <librepcb/core/workspace/basecolorscheme.h>

#include <QtCore>

#include <algorithm>
#include <cmath>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/
namespace {

/// The painter and default settings for an object handle.
struct ExportSource {
  std::shared_ptr<GraphicsPagePainter> painter;
  std::shared_ptr<GraphicsExportSettings> settings;
  QStringList errors;
};

}  // namespace

static ExportSource createExportSource(RpcObjectRegistry& registry,
                                       const RpcRequest& request) {
  ExportSource src;
  src.settings = std::make_shared<GraphicsExportSettings>();
  const bool realistic =
      getOptionalArg<bool>(request, "realistic").value_or(false);
  const QVariant handle = request.getArg("obj");
  if (auto editor = registry.tryGetAs<SchematicEditor>(handle)) {
    src.painter =
        std::make_shared<SchematicPainter>(editor->getSchematic(), &src.errors);
    src.settings->loadColorsFromScheme(
        &BaseColorScheme::schematicLibrePcbLight(),
        &BaseColorScheme::boardLibrePcbDark(), 0);
  } else if (auto editor = registry.tryGetAs<BoardEditor>(handle)) {
    Board& board = editor->getBoard();
    if (realistic) {
      src.painter = std::make_shared<RealisticBoardPainter>(
          board.buildScene3D(std::nullopt));
      src.settings->loadBoardRenderingColors(board.getInnerLayerCount());
    } else {
      src.painter = std::make_shared<BoardPainter>(board);
      src.settings->loadColorsFromScheme(
          &BaseColorScheme::schematicLibrePcbLight(),
          &BaseColorScheme::boardLibrePcbDark(), board.getInnerLayerCount());
    }
  } else if (auto tab = registry.tryGetAs<SymbolTab>(handle)) {
    src.painter =
        std::make_shared<SymbolPainter>(tab->getSymbol(), &src.errors);
    src.settings->loadColorsFromScheme(
        &BaseColorScheme::schematicLibrePcbLight(), nullptr, 0);
  } else if (auto tab = registry.tryGetAs<PackageTab>(handle)) {
    std::shared_ptr<Footprint> footprint = tab->getCurrentFootprint();
    if (auto uuid = getOptionalArg<Uuid>(request, "footprint")) {
      footprint = tab->getPackage().getFootprints().find(*uuid);
      if (!footprint) {
        throw RpcInvalidArgs(
            QString("Footprint '%1' does not exist.").arg(uuid->toStr()));
      }
    }
    if (!footprint) {
      footprint = tab->getPackage().getFootprints().value(0);
    }
    if (!footprint) {
      throw RpcUnexpectedState("The package has no footprint.");
    }
    src.painter = std::make_shared<FootprintPainter>(*footprint);
    src.settings->loadColorsFromScheme(
        nullptr, &BaseColorScheme::boardLibrePcbDark(), 0);
  } else if (tryGetLibraryElementTab(registry, handle)) {
    throw RpcInvalidArgs(
        "Only symbols and packages can be rendered, no components or "
        "devices.");
  } else {
    throw RpcInvalidHandle();
  }
  if (realistic && (!registry.tryGetAs<BoardEditor>(handle))) {
    throw RpcInvalidArgs("Realistic rendering is only supported for boards.");
  }
  return src;
}

static QVariantList toVariant(const QList<std::pair<QString, QColor>>& colors) {
  QVariantList result;
  for (const auto& pair : colors) {
    result.append(QVariantMap{
        {"name", pair.first},
        {"color", pair.second.name(QColor::HexArgb)},
    });
  }
  return result;
}

/// Apply the `layers` argument.
static void applyLayers(GraphicsExportSettings& settings,
                        const RpcRequest& request) {
  if (!request.getArgs().contains("layers")) {
    return;
  }
  const QVariant layers = request.getArg("layers");
  if (layers.userType() != QMetaType::QVariantList) {
    throw RpcInvalidArgs("Invalid value for argument 'layers'.");
  }
  QHash<QString, QColor> defaults;
  for (const auto& pair : settings.getColors()) {
    defaults.insert(pair.first, pair.second);
  }
  QList<std::pair<QString, QColor>> colors;
  for (const QVariant& item : layers.toList()) {
    const QVariantMap map = item.toMap();
    const QString name = map.value("name").toString();
    if ((item.userType() != QMetaType::QVariantMap) ||
        (!defaults.contains(name))) {
      throw RpcInvalidArgs(
          QString("Unknown layer in argument 'layers': '%1'").arg(name));
    }
    QColor color = defaults.value(name);
    const QVariant colorValue = map.value("color");
    if (colorValue.isValid()) {
      color = QColor(colorValue.toString());
      if (!color.isValid()) {
        throw RpcInvalidArgs(QString("Invalid color in argument 'layers': '%1'")
                                 .arg(colorValue.toString()));
      }
    }
    colors.append(std::make_pair(name, color));
  }
  settings.setColors(colors);
}

/// Apply the `region` argument.
static void applyRegion(GraphicsExportSettings& settings,
                        const RpcRequest& request) {
  if (auto region = getOptionalArg<QList<Point>>(request, "region")) {
    if ((region->count() != 2) ||
        (region->at(0).getX() == region->at(1).getX()) ||
        (region->at(0).getY() == region->at(1).getY())) {
      throw RpcInvalidArgs(
          "The argument 'region' must contain two opposite corners of a "
          "non-empty rectangle.");
    }
    settings.setRegion(std::make_pair(region->at(0), region->at(1)));
  }
}

/// The scene region represented by an exported image.
static QVariantMap getRegion(const GraphicsPagePainter& painter,
                             const GraphicsExportSettings& settings) {
  const QRectF rect = GraphicsExport::calcSourceRect(painter, settings);
  Point topLeft = Point::fromPx(rect.topLeft());
  Point bottomRight = Point::fromPx(rect.bottomRight());
  if (settings.getMirror()) {
    const Length x = topLeft.getX();
    topLeft.setX(bottomRight.getX());
    bottomRight.setX(x);
  }
  return {
      {"top_left", rpc::toVariant(topLeft)},
      {"bottom_right", rpc::toVariant(bottomRight)},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void GraphicsExportRpc::get_layers(GuiApplication& app,
                                   RpcObjectRegistry& registry,
                                   RpcRequest& request) {
  Q_UNUSED(app);
  const ExportSource src = createExportSource(registry, request);
  request.send({{"layers", toVariant(src.settings->getColors())}});
}

void GraphicsExportRpc::run(GuiApplication& app, RpcObjectRegistry& registry,
                            RpcRequest& request) {
  Q_UNUSED(app);
  ExportSource src = createExportSource(registry, request);
  auto settings = src.settings;
  settings->setMirror(getOptionalArg<bool>(request, "flip").value_or(false));
  settings->setBackgroundColor(
      getOptionalArg<QColor>(request, "background").value_or(Qt::transparent));
  // No margins, to get an exact mapping between pixels and scene coordinates.
  settings->setMarginLeft(UnsignedLength(0));
  settings->setMarginTop(UnsignedLength(0));
  settings->setMarginRight(UnsignedLength(0));
  settings->setMarginBottom(UnsignedLength(0));
  applyLayers(*settings, request);
  applyRegion(*settings, request);
  if (settings->getMirror() &&
      (!registry.tryGetAs<BoardEditor>(request.getArg("obj")))) {
    throw RpcInvalidArgs("Flipping is only supported for boards.");
  }
  const QVariantMap region = getRegion(*src.painter, *settings);

  // Determine the resolution, reduced if needed to respect `max_size`.
  qint64 dpi = getOptionalArg<qint64>(request, "dpi").value_or(300);
  if (dpi < 1) {
    throw RpcInvalidArgs("The argument 'dpi' must be positive.");
  }
  if (auto maxSize = getOptionalArg<qint64>(request, "max_size")) {
    if (*maxSize < 1) {
      throw RpcInvalidArgs("The argument 'max_size' must be positive.");
    }
    const QRectF rect = GraphicsExport::calcSourceRect(*src.painter, *settings);
    const qreal inches = std::max(Length::fromPx(rect.width()).toInch(),
                                  Length::fromPx(rect.height()).toInch());
    if (inches > 0) {
      dpi = std::clamp(static_cast<qint64>(std::floor(*maxSize / inches)),
                       qint64(1), dpi);
    }
  }
  settings->setPixmapDpi(dpi);

  // Determine the output file.
  const auto path = getOptionalArg<QString>(request, "path");
  FilePath fp;
  if (path) {
    fp = FilePath(*path);
    if (!fp.isValid()) {
      throw RpcInvalidArgs(
          QString("The path must be absolute: '%1'").arg(*path));
    }
  } else {
    const QString format =
        getOptionalArg<QString>(request, "format").value_or("png");
    fp = FilePath(Application::getRandomTempPath().toStr() % "." % format);
  }
  GraphicsExport* exporter = new GraphicsExport();

  auto sendResponse = [&request, exporter, fp, path, region,
                       dpi](const QString& error = QString()) {
    if (request.isCancelled()) {
      request.send(RpcCancelled());
    } else if (!error.isEmpty()) {
      request.send(RpcCommandFailed(error));
    } else {
      try {
        if (path) {
          request.send({
              {"paths", QVariantList{fp.toStr()}},
              {"files", QVariant()},
              {"regions", QVariantList{region}},
              {"dpi", dpi},
          });
        } else {
          request.send({
              {"paths", QVariant()},
              {"files",
               rpc::toVariant(QList<QByteArray>{FileUtils::readFile(fp)})},
              {"regions", QVariantList{region}},
              {"dpi", dpi},
          });
        }
      } catch (const Exception& e) {
        request.send(RpcCommandFailed(e.getMsg()));
      }
    }
    if (!path) {
      QFile(fp.toStr()).remove();
    }
    exporter->deleteLater();
  };

  request.makeAsync(*exporter);
  request.send(
      RpcNotification().result({{"errors", rpc::toVariant(src.errors)}}));
  QObject::connect(&request, &RpcRequest::cancelled, exporter,
                   &GraphicsExport::cancel);
  QObject::connect(exporter, &GraphicsExport::succeeded, &request,
                   sendResponse);
  QObject::connect(exporter, &GraphicsExport::failed, &request, sendResponse);
  exporter->startExport({{src.painter, settings}}, fp);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
