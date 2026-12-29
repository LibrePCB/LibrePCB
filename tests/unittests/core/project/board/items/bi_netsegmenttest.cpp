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
#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/items/bi_netline.h>
#include <librepcb/core/project/board/items/bi_netpoint.h>
#include <librepcb/core/project/board/items/bi_netsegment.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/types/layer.h>

#include <QtCore>

#include <memory>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace tests {

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class BI_NetSegmentTest : public ::testing::Test {
protected:
  std::unique_ptr<Project> mProject;
  BI_NetSegment* mNetSegment;
  QHash<Point, BI_NetPoint*> mNetPoints;  ///< All created net points

  BI_NetSegmentTest()
    : mProject(Project::create(std::make_unique<TransactionalDirectory>(),
                               "test.lpp")) {
    Board* board =
        new Board(*mProject, std::make_unique<TransactionalDirectory>(),
                  "board", Uuid::createRandom(), ElementName("Board"));
    mProject->addBoard(*board);
    mNetSegment = new BI_NetSegment(*board, Uuid::createRandom(), nullptr);
    board->addNetSegment(*mNetSegment);
  }

  /**
   * @brief Add a trace through the given positions
   *
   * Net points at already used positions are reused, which allows to create
   * branches and loops by adding several traces.
   */
  void addTrace(const QVector<Point>& positions) {
    QList<BI_NetPoint*> netPoints;
    QList<BI_NetLine*> netLines;
    BI_NetPoint* previous = nullptr;
    foreach (const Point& position, positions) {
      BI_NetPoint*& netPoint = mNetPoints[position];
      if (!netPoint) {
        netPoint = new BI_NetPoint(*mNetSegment, Uuid::createRandom(),
                                   position);  // can throw
        netPoints.append(netPoint);
      }
      if (previous) {
        netLines.append(new BI_NetLine(*mNetSegment, Uuid::createRandom(),
                                       *previous, *netPoint, Layer::topCopper(),
                                       PositiveLength(250000)));  // can throw
      }
      previous = netPoint;
    }
    mNetSegment->addElements({}, {}, netPoints, netLines);  // can throw
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(BI_NetSegmentTest, testCalcLongestPathLengthOfEmptySegment) {
  EXPECT_EQ(std::nullopt, mNetSegment->calcLongestPathLength());
}

TEST_F(BI_NetSegmentTest, testCalcLongestPathLengthWithoutBranches) {
  //  (0,0) --10mm-- (10,0) --5mm-- (10,5)
  addTrace({Point::fromMm(0, 0), Point::fromMm(10, 0), Point::fromMm(10, 5)});
  EXPECT_EQ(Length::fromMm(15), mNetSegment->calcLongestPathLength());
}

TEST_F(BI_NetSegmentTest, testCalcLongestPathLengthWithShortBranch) {
  //  (0,0) --10mm-- (10,0) --8mm-- (18,0)
  //                   |
  //                  5mm
  //                   |
  //                 (10,5)
  addTrace({Point::fromMm(0, 0), Point::fromMm(10, 0), Point::fromMm(18, 0)});
  addTrace({Point::fromMm(10, 0), Point::fromMm(10, 5)});
  EXPECT_EQ(Length::fromMm(18), mNetSegment->calcLongestPathLength());
}

TEST_F(BI_NetSegmentTest, testCalcLongestPathLengthWithLongBranch) {
  //  (0,0) --10mm-- (10,0) --8mm-- (18,0)
  //                   |
  //                  9mm
  //                   |
  //                 (10,9)
  addTrace({Point::fromMm(0, 0), Point::fromMm(10, 0), Point::fromMm(18, 0)});
  addTrace({Point::fromMm(10, 0), Point::fromMm(10, 9)});
  EXPECT_EQ(Length::fromMm(19), mNetSegment->calcLongestPathLength());
}

TEST_F(BI_NetSegmentTest, testCalcLongestPathLengthWithLoop) {
  addTrace({Point::fromMm(0, 0), Point::fromMm(10, 0), Point::fromMm(10, 10),
            Point::fromMm(0, 0)});
  EXPECT_EQ(std::nullopt, mNetSegment->calcLongestPathLength());
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace librepcb
