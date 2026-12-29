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
#include <librepcb/core/geometry/path.h>
#include <librepcb/editor/rpc/api/rpchelpers.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace tests {

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class RpcHelpersTest : public ::testing::Test {};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(RpcHelpersTest, testPathToVariant) {
  const Path path({Vertex(Point(1, 2), Angle(3)), Vertex(Point(4, 5))});
  const QVariantList expected = {
      QVariantList{1, 2, 3},
      QVariantList{4, 5, 0},
  };
  EXPECT_EQ(expected, rpc::toVariant(path).toList());
}

TEST_F(RpcHelpersTest, testListOfListsToVariant) {
  const QList<int> list = {1, 2};
  const QVariant result =
      rpc::toVariant(list, [](int i) { return QVariantList{i, i}; });
  const QVariantList expected = {
      QVariantList{1, 1},
      QVariantList{2, 2},
  };
  EXPECT_EQ(expected, result.toList());
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace editor
}  // namespace librepcb
