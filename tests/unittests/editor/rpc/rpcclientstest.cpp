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
#include <librepcb/editor/rpc/rpcclients.h>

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

class RpcClientsTest : public ::testing::Test {
protected:
  static std::string get(const WorkspaceSettings::RpcClient& client,
                         const QString& scope, const QString& path) {
    return RpcClients::getPermission(client, scope, path).toStdString();
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(RpcClientsTest, testDefaults) {
  const WorkspaceSettings::RpcClient client{"key", "name", {}};
  EXPECT_EQ("allow", get(client, "project:read", "projects/foo"));
  EXPECT_EQ("ask", get(client, "project:write", "projects/foo"));
  EXPECT_EQ("allow", get(client, "project:create", "/tmp/foo"));
  EXPECT_EQ("allow", get(client, "project:order", "projects/foo"));
  EXPECT_EQ("ask", get(client, "library:write", "libraries/local/a.lplib"));
  EXPECT_EQ("allow", get(client, "library:create", "libraries/local/a"));
  EXPECT_EQ("allow", get(client, "library:manage", "*"));
  EXPECT_EQ("deny", get(client, "unknown:scope", "*"));  // Deny by default
}

TEST_F(RpcClientsTest, testMostSpecificPathWins) {
  const WorkspaceSettings::RpcClient client{
      "key",
      "name",
      {
          {"*", {{"project:write", "deny"}, {"project:read", "deny"}}},
          {"projects", {{"project:write", "allow"}}},
          {"projects/secret", {{"project:write", "deny"}}},
          {"/home/user/pcb", {{"project:read", "allow"}}},
      }};
  EXPECT_EQ("deny", get(client, "project:write", "/tmp/foo"));
  EXPECT_EQ("allow", get(client, "project:write", "projects/foo"));
  EXPECT_EQ("allow", get(client, "project:write", "projects/foo/bar"));
  EXPECT_EQ("deny", get(client, "project:write", "projects/secret"));
  EXPECT_EQ("deny", get(client, "project:write", "projects/secret/x"));
  EXPECT_EQ("deny", get(client, "project:write", "projects-other/x"));
  EXPECT_EQ("allow", get(client, "project:read", "/home/user/pcb/x"));
  EXPECT_EQ("deny", get(client, "project:read", "/home/user/pcb2"));
}

TEST_F(RpcClientsTest, testWriteImpliesRead) {
  const WorkspaceSettings::RpcClient client{
      "key",
      "name",
      {
          {"*", {{"project:read", "deny"}}},
          {"projects/foo", {{"project:write", "allow"}}},
      }};
  EXPECT_EQ("allow", get(client, "project:read", "projects/foo"));
  EXPECT_EQ("deny", get(client, "project:read", "projects/bar"));
}

TEST_F(RpcClientsTest, testUnknownValuesAreDenied) {
  const WorkspaceSettings::RpcClient client{
      "key", "name", {{"*", {{"project:read", "maybe"}}}}};
  EXPECT_EQ("deny", get(client, "project:read", "projects/foo"));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace editor
}  // namespace librepcb
