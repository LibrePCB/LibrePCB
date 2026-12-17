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
#include "graphicsexportunstablerpc.h"

#include "../../library/pkg/packagetab.h"
#include "../../library/sym/symboltab.h"
#include "../../project/board/boardeditor.h"
#include "../../project/schematic/schematiceditor.h"
#include "../rpccontext.h"
#include "../rpcnotification.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"
#include "rpctypes.h"

#include <librepcb/core/application.h>
#include <librepcb/core/export/graphicsexport.h>
#include <librepcb/core/fileio/fileutils.h>
#include <librepcb/core/library/pkg/footprint.h>
#include <librepcb/core/library/pkg/footprintpainter.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/library/sym/symbol.h>
#include <librepcb/core/library/sym/symbolpainter.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/boardpainter.h>
#include <librepcb/core/project/board/realisticboardpainter.h>
#include <librepcb/core/project/schematic/schematic.h>
#include <librepcb/core/project/schematic/schematicpainter.h>
#include <librepcb/core/workspace/basecolorscheme.h>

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
namespace {

struct ExportSource {
  std::shared_ptr<GraphicsPagePainter> painter;
  std::shared_ptr<GraphicsExportSettings> settings;
  QStringList errors;
};

}  // namespace

static void requireReadPermission(RpcContext& ctx, RpcRequest& request) {
  const QVariant handle = request.getArg("obj");
  if (auto editor = ctx.registry.tryGetAs<SchematicEditor>(handle)) {
    requireObject(ctx, request, *editor, RpcLevel::Read);
  } else if (auto editor = ctx.registry.tryGetAs<BoardEditor>(handle)) {
    requireObject(ctx, request, *editor, RpcLevel::Read);
  } else if (auto tab = tryGetLibraryElementTab(ctx.registry, handle)) {
    requireObject(ctx, request, *tab, RpcLevel::Read);
  } else {
    throw RpcInvalidHandle();
  }
}

static ExportSource createExportSource(RpcContext& ctx, RpcRequest& request) {
  ExportSource src;
  src.settings = std::make_shared<GraphicsExportSettings>();
  const bool realistic =
      getOptionalArg<bool>(request, "realistic").value_or(false);
  const QVariant handle = request.getArg("obj");
  if (auto tab = ctx.registry.tryGetAs<SymbolTab>(handle)) {
    src.painter =
        std::make_shared<SymbolPainter>(tab->getSymbol(), &src.errors);
    src.settings->loadColorsFromScheme(
        &BaseColorScheme::schematicLibrePcbLight(), nullptr, 0);
  } else if (auto tab = ctx.registry.tryGetAs<PackageTab>(handle)) {
    std::shared_ptr<Footprint> footprint = tab->getCurrentFootprint();
    if (!footprint) {
      footprint = tab->getPackage().getFootprints().value(0);
    }
    if (auto uuid = getOptionalArg<Uuid>(request, "footprint")) {
      footprint = tab->getPackage().getFootprints().find(*uuid);
      if (!footprint) {
        throw RpcInvalidArgs(
            QString("Footprint '%1' does not exist.").arg(uuid->toStr()));
      }
    }
    if (!footprint) {
      throw RpcUnexpectedState("The package has no footprint.");
    }
    src.painter = std::make_shared<FootprintPainter>(*footprint);
    src.settings->loadColorsFromScheme(
        nullptr, &BaseColorScheme::boardLibrePcbDark(), 0);
  } else if (auto editor = ctx.registry.tryGetAs<SchematicEditor>(handle)) {
    src.painter =
        std::make_shared<SchematicPainter>(editor->getSchematic(), &src.errors);
    src.settings->loadColorsFromScheme(
        &BaseColorScheme::schematicLibrePcbLight(), nullptr, 0);
  } else if (auto editor = ctx.registry.tryGetAs<BoardEditor>(handle)) {
    Board& board = editor->getBoard();
    if (realistic) {
      src.painter = std::make_shared<RealisticBoardPainter>(
          board.buildScene3D(std::nullopt));
      src.settings->loadBoardRenderingColors(board.getInnerLayerCount());
    } else {
      src.painter = std::make_shared<BoardPainter>(board);
      src.settings->loadColorsFromScheme(nullptr,
                                         &BaseColorScheme::boardLibrePcbDark(),
                                         board.getInnerLayerCount());
    }
  } else {
    throw RpcInvalidHandle();
  }
  if (realistic && (!ctx.registry.tryGetAs<BoardEditor>(handle))) {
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

static void applyLayers(GraphicsExportSettings& settings,
                        const RpcRequest& request) {
  const auto layers = getOptionalArg<QVariantList>(request, "layers");
  if (!layers) {
    return;
  }
  QHash<QString, QColor> defaults;
  for (const auto& pair : settings.getColors()) {
    defaults.insert(pair.first, pair.second);
  }
  QList<std::pair<QString, QColor>> colors;
  for (const QVariant& item : *layers) {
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

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void GraphicsExportUnstableRpc::get_layers(RpcContext& ctx,
                                           RpcRequest& request) {
  requireReadPermission(ctx, request);
  const ExportSource src = createExportSource(ctx, request);
  request.send({{"layers", toVariant(src.settings->getColors())}});
}

void GraphicsExportUnstableRpc::run(RpcContext& ctx, RpcRequest& request) {
  requireReadPermission(ctx, request);
  ExportSource src = createExportSource(ctx, request);
  auto settings = src.settings;
  settings->setMirror(getOptionalArg<bool>(request, "flip").value_or(false));
  settings->setBackgroundColor(
      getOptionalArg<QColor>(request, "background").value_or(Qt::transparent));
  settings->setMarginLeft(UnsignedLength(0));
  settings->setMarginTop(UnsignedLength(0));
  settings->setMarginRight(UnsignedLength(0));
  settings->setMarginBottom(UnsignedLength(0));
  applyLayers(*settings, request);
  applyRegion(*settings, request);

  // Set the resolution (reduced by the export if needed for `max_size`).
  const uint32_t dpi = getOptionalArg<uint32_t>(request, "dpi").value_or(300);
  if ((dpi < 1) || (dpi > INT_MAX)) {
    throw RpcInvalidArgs("Invalid value for argument 'dpi'.");
  }
  settings->setPixmapDpi(dpi);

  // Always limit the image size to avoid running out of memory.
  const uint32_t maxSize =
      getOptionalArg<uint32_t>(request, "max_size").value_or(4096);
  if ((maxSize < 1) || (maxSize > 8192)) {
    throw RpcInvalidArgs(
        "Invalid value for argument 'max_size' (allowed: 1..8192).");
  }
  settings->setPixmapMaxSize(maxSize);

  // Render into a temporary file (the format must be a plain file
  // extension, so the file cannot end up outside the temporary directory).
  const QString format =
      getOptionalArg<QString>(request, "format").value_or("png");
  if (!GraphicsExport::getSupportedExtensions().contains(format)) {
    throw RpcInvalidArgs(
        QString("Invalid format '%1'. Supported formats: %2")
            .arg(format, GraphicsExport::getSupportedExtensions().join(", ")));
  }
  const FilePath fp(Application::getRandomTempPath().toStr() % "." % format);
  GraphicsExport* exporter = new GraphicsExport();

  auto sendResponse = [&request, exporter,
                       fp](const QString& error = QString()) {
    request.run([&]() {
      if (request.isCancelled()) {
        request.send(RpcCancelled());
      } else if (!error.isEmpty()) {
        request.send(RpcCommandFailed(error));
      } else {
        const GraphicsExport::Result result = exporter->waitForFinished();
        QVariantList regions;
        for (const GraphicsExport::PageResult& page : result.pages) {
          regions.append(QVariantMap{
              {"top_left", toVariant(page.topLeft)},
              {"bottom_right", toVariant(page.bottomRight)},
          });
        }
        request.send({
            {"files", toVariant(QList<QByteArray>{FileUtils::readFile(fp)})},
            {"regions", regions},
            {"dpi", result.pages.value(0).dpi},
        });
      }
    });
    QFile(fp.toStr()).remove();
    exporter->deleteLater();
  };

  request.makeAsync(*exporter);
  request.send(RpcNotification().result({{"errors", toVariant(src.errors)}}));
  QObject::connect(&request, &RpcRequest::cancelled, exporter,
                   &GraphicsExport::cancel);
  QObject::connect(&request, &QObject::destroyed, exporter,
                   &QObject::deleteLater);  // If not finished before.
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
