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
#include <librepcb/core/utils/clipperhelpers.h>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace tests {

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class ClipperHelpersTest : public ::testing::Test {};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(ClipperHelpersTest, testBoundingRect) {
  const ClipperLib::IntRect rect =
      ClipperHelpers::boundingRect({{5, -3}, {-2, 7}, {1, 20}});
  EXPECT_EQ(-2, rect.left);
  EXPECT_EQ(-3, rect.top);
  EXPECT_EQ(5, rect.right);
  EXPECT_EQ(20, rect.bottom);
}

TEST_F(ClipperHelpersTest, testRectsOverlap) {
  const ClipperLib::IntRect a{0, 0, 10, 10};
  EXPECT_TRUE(ClipperHelpers::rectsOverlap(a, {2, 2, 3, 3}));  // Inside.
  EXPECT_TRUE(ClipperHelpers::rectsOverlap({2, 2, 3, 3}, a));  // Around.
  EXPECT_TRUE(ClipperHelpers::rectsOverlap(a, {10, 10, 20, 20}));  // Touching.
  EXPECT_FALSE(ClipperHelpers::rectsOverlap(a, {15, 0, 20, 10}));  // Right.
  EXPECT_FALSE(ClipperHelpers::rectsOverlap(a, {-9, 0, -5, 10}));  // Left.
  EXPECT_FALSE(ClipperHelpers::rectsOverlap(a, {0, 15, 10, 20}));  // Above.
  EXPECT_FALSE(ClipperHelpers::rectsOverlap(a, {0, -9, 10, -5}));  // Below.
  EXPECT_FALSE(ClipperHelpers::rectsOverlap(a, {15, 0, 20, 10}, Length(4)));
  EXPECT_TRUE(ClipperHelpers::rectsOverlap(a, {15, 0, 20, 10}, Length(5)));
}

TEST_F(ClipperHelpersTest, testSplitTree) {
  // Area with two holes, one of them containing another area.
  const ClipperLib::Paths paths{
      {{0, 0}, {100, 0}, {100, 100}, {0, 100}},
      {{10, 10}, {50, 10}, {50, 50}, {10, 50}},
      {{20, 20}, {40, 20}, {40, 40}, {20, 40}},
      {{60, 60}, {90, 60}, {90, 90}, {60, 90}},
  };
  const std::unique_ptr<ClipperLib::PolyTree> tree =
      ClipperHelpers::uniteToTree(paths, {}, ClipperLib::pftEvenOdd,
                                  ClipperLib::pftEvenOdd);
  const std::vector<ClipperLib::Paths> areas = ClipperHelpers::splitTree(*tree);
  ASSERT_EQ(2U, areas.size());
  ASSERT_EQ(1U, areas.at(0).size());
  EXPECT_EQ(400, ClipperLib::Area(areas.at(0).at(0)));
  ASSERT_EQ(3U, areas.at(1).size());
  EXPECT_EQ(10000, ClipperLib::Area(areas.at(1).at(0)));
  // Note: The order of the holes doesn't matter, it may be changed if needed.
  EXPECT_EQ(-900, ClipperLib::Area(areas.at(1).at(1)));
  EXPECT_EQ(-1600, ClipperLib::Area(areas.at(1).at(2)));
}

// Test to reproduce https://github.com/LibrePCB/LibrePCB/issues/974
TEST_F(ClipperHelpersTest, testConvertPathWithApproximate) {
  Path input({Vertex(Point(30875000, 32385000), -Angle::deg180()),
              Vertex(Point(26275000, 32385000), -Angle::deg180()),
              Vertex(Point(30875000, 32385000), Angle::deg0())});
  PositiveLength maxArcTolerance(1000000);
  ClipperLib::Path output = ClipperHelpers::convert(input, maxArcTolerance);

  QString outputStr;
  for (const auto& p : output) {
    outputStr += QString("(%1, %2) ").arg(p.X).arg(p.Y);
  }
  EXPECT_EQ(
      "(30875000, 32385000) (29725000, 34376858) (27425000, 34376858) "
      "(26275000, 32385000) (27425000, 30393142) (29725000, 30393142) "
      "(30875000, 32385000) ",
      outputStr.toStdString());
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace librepcb
