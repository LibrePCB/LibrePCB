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
#include <gtest/gtest.h>
#include <librepcb/editor/graphics/graphicsscene.h>

#include <QtTest>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <vector>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace tests {

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class GraphicsSceneTest : public ::testing::Test {
protected:
  const QSize mSize = QSize(200, 150);
  const QPointF mOffset = QPointF(-30, -20);
  const qreal mScale = 2;
  GraphicsScene mScene;
  std::vector<std::unique_ptr<QGraphicsRectItem>> mItems;

  GraphicsSceneTest() {
    addRect(QRectF(-20, -10, 60, 40), Qt::red);
    addRect(QRectF(10, 20, 50, 30), Qt::blue);
    addRect(QRectF(50, -5, 30, 60), Qt::green);
    mScene.setGridStyle(GridStyle::Lines);
    showForeground(true);
  }

  void addRect(const QRectF& rect, const QColor& color) {
    mItems.push_back(std::make_unique<QGraphicsRectItem>(rect));
    mItems.back()->setBrush(color);
    mItems.back()->setPen(QPen(Qt::black, 0));
    mScene.addItem(*mItems.back());
  }

  void showItems(bool show) {
    for (auto& item : mItems) {
      item->setVisible(show);
    }
  }

  void showForeground(bool show) {
    GraphicsSceneCursor cursor;
    cursor.cross = show;
    mScene.setOriginCrossVisible(show);
    mScene.setSceneCursor(Point::fromPx(QPointF(40, 30)), cursor);
  }

  QTransform sceneToDevice(bool mirror) const {
    QTransform tf;
    if (mirror) {
      tf.translate(mSize.width(), 0);
      tf.scale(-mScale, mScale);
    } else {
      tf.scale(mScale, mScale);
    }
    tf.translate(-mOffset.x(), -mOffset.y());
    return tf;
  }

  QRectF visibleSceneRect() const {
    QRectF rect(QPointF(0, 0), QSizeF(mSize) / mScale);
    rect.translate(mOffset);
    return rect;
  }

  QImage newImage() const {
    QImage img(mSize, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);
    return img;
  }

  /// Render with Qt's own mapping from source to target rect, the way the
  /// content was rendered before it could be rendered separately.
  QImage renderWithQt(bool mirror) {
    QImage img = newImage();
    QPainter painter(&img);
    painter.setRenderHints(QPainter::Antialiasing |
                           QPainter::SmoothPixmapTransform);
    if (mirror) {
      painter.translate(mSize.width(), 0);
      painter.scale(-1, 1);
    }
    mScene.render(&painter, QRectF(QPointF(0, 0), mSize), visibleSceneRect());
    return img;
  }

  template <typename Fn>
  QImage renderLayer(Fn layer, bool mirror) {
    QImage img = newImage();
    QPainter painter(&img);
    painter.setRenderHints(QPainter::Antialiasing |
                           QPainter::SmoothPixmapTransform);
    painter.setWorldTransform(sceneToDevice(mirror));
    (mScene.*layer)(&painter, visibleSceneRect());
    return img;
  }

  QImage renderBackground(bool mirror) {
    return renderLayer(&GraphicsScene::renderBackground, mirror);
  }

  QImage renderContent(bool mirror) {
    return renderLayer(&GraphicsScene::renderContent, mirror);
  }

  QImage renderForeground(bool mirror) {
    return renderLayer(&GraphicsScene::renderForeground, mirror);
  }

  QImage renderAll(bool mirror) {
    return renderLayer(&GraphicsScene::renderAll, mirror);
  }

  /// Largest difference of any channel of any pixel, or -1 if the sizes
  /// differ.
  static int maxDifference(const QImage& a, const QImage& b) {
    if (a.size() != b.size()) {
      return -1;
    }
    int result = 0;
    for (int y = 0; y < a.height(); ++y) {
      const uchar* pa = a.constScanLine(y);
      const uchar* pb = b.constScanLine(y);
      for (int i = 0; i < a.width() * 4; ++i) {
        result = std::max(result, std::abs(int(pa[i]) - int(pb[i])));
      }
    }
    return result;
  }

  static bool isTransparent(const QImage& img) {
    for (int y = 0; y < img.height(); ++y) {
      const uchar* p = img.constScanLine(y);
      if (std::any_of(p, p + img.width() * 4, [](uchar v) { return v != 0; })) {
        return false;
      }
    }
    return true;
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(GraphicsSceneTest, testRenderAllMatchesLayers) {
  for (bool mirror : {false, true}) {
    QImage img = renderBackground(mirror);
    {
      QPainter painter(&img);
      painter.setRenderHints(QPainter::Antialiasing |
                             QPainter::SmoothPixmapTransform);
      painter.setWorldTransform(sceneToDevice(mirror));
      mScene.renderContent(&painter, visibleSceneRect());
      mScene.renderForeground(&painter, visibleSceneRect());
    }
    const int diff = maxDifference(img, renderAll(mirror));
    EXPECT_GE(diff, 0) << "mirror: " << mirror;
    EXPECT_LE(diff, 2) << "mirror: " << mirror;
  }
}

TEST_F(GraphicsSceneTest, testContentMatchesQtRender) {
  for (bool mirror : {false, true}) {
    const int diff = maxDifference(renderContent(mirror), renderWithQt(mirror));
    EXPECT_GE(diff, 0) << "mirror: " << mirror;
    EXPECT_LE(diff, 2) << "mirror: " << mirror;
  }
}

TEST_F(GraphicsSceneTest, testBackgroundExcludesContent) {
  for (bool mirror : {false, true}) {
    const QImage withItems = renderBackground(mirror);
    showItems(false);
    const QImage withoutItems = renderBackground(mirror);
    showItems(true);
    EXPECT_FALSE(isTransparent(withItems)) << "mirror: " << mirror;
    EXPECT_EQ(0, maxDifference(withItems, withoutItems))
        << "mirror: " << mirror;
  }
}

TEST_F(GraphicsSceneTest, testContentExcludesBackground) {
  for (bool mirror : {false, true}) {
    EXPECT_FALSE(isTransparent(renderContent(mirror))) << "mirror: " << mirror;
    showItems(false);
    EXPECT_TRUE(isTransparent(renderContent(mirror))) << "mirror: " << mirror;
    showItems(true);
  }
}

TEST_F(GraphicsSceneTest, testContentExcludesForeground) {
  for (bool mirror : {false, true}) {
    const QImage withForeground = renderContent(mirror);
    showForeground(false);
    const QImage withoutForeground = renderContent(mirror);
    showForeground(true);
    EXPECT_EQ(0, maxDifference(withForeground, withoutForeground))
        << "mirror: " << mirror;
  }
}

TEST_F(GraphicsSceneTest, testForegroundExcludesContent) {
  for (bool mirror : {false, true}) {
    EXPECT_FALSE(isTransparent(renderForeground(mirror)))
        << "mirror: " << mirror;
    showForeground(false);
    EXPECT_TRUE(isTransparent(renderForeground(mirror)))
        << "mirror: " << mirror;
    showForeground(true);
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace editor
}  // namespace librepcb
