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
  static std::string get(const RpcAccessControl::Permissions& permissions,
                         RpcScope scope, const QString& path) {
    const RpcLevel level = RpcAccessControl::getLevel(permissions, scope, path);
    return RpcAccessControl::getPermissionName(scope, level).toStdString();
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(RpcAccessControlTest, testDefaults) {
  const auto permissions = RpcAccessControl::getDefaultPermissions();
  EXPECT_EQ("project:read", get(permissions, RpcScope::Project, "*"));
  EXPECT_EQ("project:read", get(permissions, RpcScope::Project, "projects/a"));
  EXPECT_EQ("library:read", get(permissions, RpcScope::Library, "*"));
  EXPECT_EQ("remote_library:read",
            get(permissions, RpcScope::RemoteLibrary, "*"));
}

TEST_F(RpcAccessControlTest, testNoneIfNotSpecified) {
  const RpcAccessControl::Permissions permissions = {
      {"library", {{"*", "write"}}},
  };
  EXPECT_EQ("project:none", get(permissions, RpcScope::Project, "*"));
  EXPECT_EQ("project:none", get(permissions, RpcScope::Project, "projects/a"));
}

TEST_F(RpcAccessControlTest, testHighestMatchingLevelWins) {
  const RpcAccessControl::Permissions permissions = {
      {"project",
       {
           {"*", "read"},
           {"projects", "write"},
           {"projects/foo", "admin"},
           {"projects/bar", "none"},
           {"/home/user/pcb", "admin"},
       }},
  };
  EXPECT_EQ("project:read", get(permissions, RpcScope::Project, "*"));
  EXPECT_EQ("project:read", get(permissions, RpcScope::Project, "/tmp/foo"));
  EXPECT_EQ("project:write", get(permissions, RpcScope::Project, "projects"));
  EXPECT_EQ("project:write",
            get(permissions, RpcScope::Project, "projects/baz"));
  EXPECT_EQ("project:admin",
            get(permissions, RpcScope::Project, "projects/foo"));
  EXPECT_EQ("project:admin",
            get(permissions, RpcScope::Project, "projects/foo/sub"));
  EXPECT_EQ("project:write",
            get(permissions, RpcScope::Project, "projects/bar"));
  EXPECT_EQ("project:read",
            get(permissions, RpcScope::Project, "projects-other/foo"));
  EXPECT_EQ("project:admin",
            get(permissions, RpcScope::Project, "/home/user/pcb/x"));
  EXPECT_EQ("project:read",
            get(permissions, RpcScope::Project, "/home/user/pcb2"));
}

TEST_F(RpcAccessControlTest, testCaseInsensitive) {
  const RpcAccessControl::Permissions permissions = {
      {"library", {{"libraries/local/Foo.lplib", "write"}}},
  };
  EXPECT_EQ("library:write",
            get(permissions, RpcScope::Library, "Libraries/Local/foo.lplib"));
}

TEST_F(RpcAccessControlTest, testUnknownLevelsAreNone) {
  const RpcAccessControl::Permissions permissions = {
      {"project", {{"*", "maybe"}}},
  };
  EXPECT_EQ("project:none", get(permissions, RpcScope::Project, "*"));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace editor
}  // namespace librepcb
