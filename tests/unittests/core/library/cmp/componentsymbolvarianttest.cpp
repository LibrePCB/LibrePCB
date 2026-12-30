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
#include <librepcb/core/library/cmp/componentsymbolvariant.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace tests {

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class ComponentSymbolVariantTest : public ::testing::Test {
protected:
  std::shared_ptr<ComponentSymbolVariant> mVar1;  // No norm
  std::shared_ptr<ComponentSymbolVariant> mVar2;  // Norm "IEC 60617"
  std::shared_ptr<ComponentSymbolVariant> mVar3;  // Norm "IEEE 315"
  ComponentSymbolVariantList mList;

  ComponentSymbolVariantTest()
    : mVar1(std::make_shared<ComponentSymbolVariant>(
          Uuid::fromString("5b1d0fd0-1a72-4c0e-9b66-8b6b84b3b1fd"), "",
          ElementName("var 1"), "")),
      mVar2(std::make_shared<ComponentSymbolVariant>(
          Uuid::fromString("8bd4a0fd-e1a7-4e6a-9a98-ee82c3b61f8e"), "IEC 60617",
          ElementName("var 2"), "")),
      mVar3(std::make_shared<ComponentSymbolVariant>(
          Uuid::fromString("c1ad4ebf-1e1a-4ec7-a86b-f6c2a0e59e05"), "IEEE 315",
          ElementName("var 3"), "")) {
    mList.append(mVar1);
    mList.append(mVar2);
    mList.append(mVar3);
  }

  // Helper for ComponentSymbolVariantListHelpers::determineDefault() tests.
  std::shared_ptr<const ComponentSymbolVariant> getDefault(
      const QSet<Uuid>& usedUuids, const std::optional<Uuid>& lastUsedUuid,
      const QStringList& normOrder) {
    return ComponentSymbolVariantListHelpers::determineDefault(
        mList, usedUuids, lastUsedUuid, normOrder);
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(ComponentSymbolVariantTest, testDetermineDefaultEmptyList) {
  mList.clear();
  EXPECT_EQ(nullptr, getDefault({}, std::nullopt, {}));
}

TEST_F(ComponentSymbolVariantTest, testDetermineDefaultNoCriteriaMatching) {
  EXPECT_EQ(mVar1, getDefault({}, std::nullopt, {}));
  EXPECT_EQ(mVar1, getDefault({}, std::nullopt, {"DIN 40900"}));
}

TEST_F(ComponentSymbolVariantTest, testDetermineDefaultNormOrder) {
  EXPECT_EQ(mVar2, getDefault({}, std::nullopt, {"IEC 60617"}));
  EXPECT_EQ(mVar3, getDefault({}, std::nullopt, {"IEEE 315"}));
  EXPECT_EQ(mVar2, getDefault({}, std::nullopt, {"IEC 60617", "IEEE 315"}));
  EXPECT_EQ(mVar3, getDefault({}, std::nullopt, {"IEEE 315", "IEC 60617"}));
  // Norms which are not available in the list are simply skipped.
  EXPECT_EQ(mVar3, getDefault({}, std::nullopt, {"DIN 40900", "IEEE 315"}));
  // Norms are compared case insensitive and ignoring special characters.
  EXPECT_EQ(mVar2, getDefault({}, std::nullopt, {"iec-60617"}));
  EXPECT_EQ(mVar2, getDefault({}, std::nullopt, {"IEC60617"}));
  EXPECT_EQ(mVar1, getDefault({}, std::nullopt, {"IEC 6061"}));
}

TEST_F(ComponentSymbolVariantTest, testDetermineDefaultLastUsed) {
  // The last used variant has a higher priority than the norms.
  EXPECT_EQ(mVar3, getDefault({}, mVar3->getUuid(), {"IEC 60617"}));

  // An unknown UUID does not affect the result.
  const Uuid unknown = Uuid::fromString("5aa25a4b-6a5f-4a1f-9c6c-11ea6d2a02cb");
  EXPECT_EQ(mVar2, getDefault({}, unknown, {"IEC 60617"}));
}

TEST_F(ComponentSymbolVariantTest, testDetermineDefaultUsedInProject) {
  // Variants used in the project have the highest priority.
  EXPECT_EQ(mVar2,
            getDefault({mVar2->getUuid()}, mVar3->getUuid(), {"IEEE 315"}));

  // If several variants are used, the lower priorities break the tie.
  EXPECT_EQ(mVar3,
            getDefault({mVar2->getUuid(), mVar3->getUuid()}, std::nullopt,
                       {"IEEE 315"}));
  EXPECT_EQ(mVar2,
            getDefault({mVar2->getUuid(), mVar3->getUuid()}, mVar2->getUuid(),
                       {"IEEE 315"}));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace librepcb
