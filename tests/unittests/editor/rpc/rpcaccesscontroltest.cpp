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
#include <librepcb/editor/rpc/api/rpctypes.h>
#include <librepcb/editor/rpc/rpcaccesscontrol.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace tests {

using rpc::RpcLevel;
using rpc::RpcScope;

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class RpcAccessControlTest : public ::testing::Test {
protected:
  static std::string getLevel(const RpcAccessControl::Permissions& perms,
                              RpcScope scope, const QString& path) {
    return toString(RpcAccessControl::getLevel(perms, scope, path))
        .toStdString();
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(RpcAccessControlTest, testGetDefaultPermissions) {
  const auto perms = RpcAccessControl::getDefaultPermissions();
  EXPECT_EQ("read", getLevel(perms, RpcScope::Project, "*"));
  EXPECT_EQ("read", getLevel(perms, RpcScope::Project, "projects/a"));
  EXPECT_EQ("read", getLevel(perms, RpcScope::Library, "*"));
  EXPECT_EQ("read", getLevel(perms, RpcScope::RemoteLibrary, "*"));
}

TEST_F(RpcAccessControlTest, testGetLevelNoneIfNotSpecified) {
  const RpcAccessControl::Permissions perms = {
      {"library", {{"*", "write"}}},
  };
  EXPECT_EQ("none", getLevel(perms, RpcScope::Project, "*"));
  EXPECT_EQ("none", getLevel(perms, RpcScope::Project, "projects/a"));
}

TEST_F(RpcAccessControlTest, testGetLevelHighestMatchingLevelWins) {
  const RpcAccessControl::Permissions perms = {
      {"project",
       {
           {"*", "read"},
           {"projects", "write"},
           {"projects/foo", "admin"},
           {"projects/bar", "none"},
           {"/home/user/pcb", "admin"},
       }},
  };
  EXPECT_EQ("read", getLevel(perms, RpcScope::Project, "*"));
  EXPECT_EQ("read", getLevel(perms, RpcScope::Project, "/tmp/foo"));
  EXPECT_EQ("write", getLevel(perms, RpcScope::Project, "projects"));
  EXPECT_EQ("write", getLevel(perms, RpcScope::Project, "projects/baz"));
  EXPECT_EQ("admin", getLevel(perms, RpcScope::Project, "projects/foo"));
  EXPECT_EQ("admin", getLevel(perms, RpcScope::Project, "projects/foo/sub"));
  EXPECT_EQ("write", getLevel(perms, RpcScope::Project, "projects/bar"));
  EXPECT_EQ("read", getLevel(perms, RpcScope::Project, "projects-other/foo"));
  EXPECT_EQ("admin", getLevel(perms, RpcScope::Project, "/home/user/pcb/x"));
  EXPECT_EQ("read", getLevel(perms, RpcScope::Project, "/home/user/pcb2"));
}

TEST_F(RpcAccessControlTest, testGetLevelCaseInsensitive) {
  const RpcAccessControl::Permissions perms = {
      {"library", {{"libraries/local/Foo.lplib", "write"}}},
  };
  EXPECT_EQ("write",
            getLevel(perms, RpcScope::Library, "Libraries/Local/foo.lplib"));
}

TEST_F(RpcAccessControlTest, testGetLevelUnknownAreNone) {
  const RpcAccessControl::Permissions perms = {
      {"project", {{"*", "maybe"}}},
  };
  EXPECT_EQ("none", getLevel(perms, RpcScope::Project, "*"));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace editor
}  // namespace librepcb
