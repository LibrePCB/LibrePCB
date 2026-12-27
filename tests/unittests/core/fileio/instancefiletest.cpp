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
#include <librepcb/core/application.h>
#include <librepcb/core/exceptions.h>
#include <librepcb/core/fileio/filepath.h>
#include <librepcb/core/fileio/fileutils.h>
#include <librepcb/core/fileio/instancefile.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace tests {

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class InstanceFileTest : public ::testing::Test {
public:
  FilePath mTmpDir;

  InstanceFileTest() : mTmpDir(Application::getRandomTempPath()) {}
  ~InstanceFileTest() override { QDir(mTmpDir.toStr()).removeRecursively(); }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(InstanceFileTest, testCreateUpdateDelete) {
  const FilePath dir = mTmpDir.getPathTo("instances");
  const FilePath contentFp = dir.getPathTo("foo.json");
  const FilePath lockFp = dir.getPathTo("foo.json.lock");
  {
    InstanceFile file(dir, "foo.json", "{\"a\": 1}");
    EXPECT_EQ("{\"a\": 1}", FileUtils::readFile(contentFp));
    EXPECT_TRUE(lockFp.isExistingFile());

    file.update("{\"a\": 2}");
    EXPECT_EQ("{\"a\": 2}", FileUtils::readFile(contentFp));
  }
  EXPECT_FALSE(contentFp.isExistingFile());
  EXPECT_FALSE(lockFp.isExistingFile());
}

TEST_F(InstanceFileTest, testDuplicateName) {
  InstanceFile file(mTmpDir, "foo.json", "1");
  EXPECT_THROW(InstanceFile(mTmpDir, "foo.json", "2"), Exception);
  EXPECT_EQ("1", FileUtils::readFile(mTmpDir.getPathTo("foo.json")));
}

TEST_F(InstanceFileTest, testInvalidName) {
  EXPECT_THROW(InstanceFile(mTmpDir, "a/b", "{}"), Exception);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace librepcb
