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
#include "../../testhelpers.h"

#include <gtest/gtest.h>
#include <librepcb/core/application.h>
#include <librepcb/core/fileio/fileutils.h>
#include <librepcb/core/fileio/transactionaldirectory.h>
#include <librepcb/core/fileio/transactionalfilesystem.h>
#include <librepcb/core/library/cmp/component.h>
#include <librepcb/core/library/dev/device.h>
#include <librepcb/core/library/pkg/package.h>
#include <librepcb/core/sqlitedatabase.h>
#include <librepcb/core/workspace/workspacelibrarydb.h>
#include <librepcb/core/workspace/workspacelibrarydbwriter.h>
#include <librepcb/core/workspace/workspacesettings.h>
#include <librepcb/editor/project/addcomponentdialog.h>

#include <QtTest>

#include <memory>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace tests {

using ::librepcb::tests::TestHelpers;

/*******************************************************************************
 *  Test Class
 ******************************************************************************/

class AddComponentDialogTest : public ::testing::Test {
public:
  FilePath mWsDir;
  std::unique_ptr<WorkspaceLibraryDb> mWsDb;
  std::unique_ptr<SQLiteDatabase> mDb;
  std::unique_ptr<WorkspaceLibraryDbWriter> mWriter;
  std::shared_ptr<TransactionalFileSystem> mFs;

  AddComponentDialogTest() : mWsDir(Application::getRandomTempPath()) {
    QSettings().clear();
    FileUtils::makePath(mWsDir);
    mWsDb = std::make_unique<WorkspaceLibraryDb>(mWsDir);
    mDb = std::make_unique<SQLiteDatabase>(mWsDb->getFilePath());
    mWriter = std::make_unique<WorkspaceLibraryDbWriter>(mWsDir, *mDb);
    mFs = std::make_shared<TransactionalFileSystem>(mWsDir, true);
  }

  ~AddComponentDialogTest() override {
    mFs.reset();
    mWriter.reset();
    mDb.reset();
    mWsDb.reset();
    QDir(mWsDir.toStr()).removeRecursively();
  }

  std::string str(const std::optional<Uuid>& uuid) {
    return uuid ? uuid->toStr().toStdString() : "";
  }

  FilePath toAbs(const QString& fp) { return mWsDir.getPathTo(fp); }

  Uuid uuid(int index = -1) {
    static QHash<int, Uuid> sCache;
    if (index >= 0) {
      auto it = sCache.find(index);
      if (it == sCache.end()) {
        it = sCache.insert(index, uuid());
      }
      return *it;
    } else {
      return Uuid::createRandom();
    }
  }

  Version version(const QString& version) {
    return Version::fromString(version);
  }
};

/*******************************************************************************
 *  Test Methods
 ******************************************************************************/

TEST_F(AddComponentDialogTest, testAddMore) {
  WorkspaceSettings settings;
  const bool defaultValue = true;
  const bool newValue = false;

  {
    AddComponentDialog dialog(*mWsDb, settings, {}, {}, nullptr);

    // Check the default value.
    QCheckBox& cbx = TestHelpers::getChild<QCheckBox>(dialog, "cbxAddMore");
    EXPECT_EQ(defaultValue, cbx.isChecked());
    EXPECT_EQ(defaultValue, dialog.getAutoOpenAgain());

    // Check if the value can be changed.
    cbx.setChecked(newValue);
    EXPECT_EQ(newValue, dialog.getAutoOpenAgain());
  }

  // Check if the setting is saved and restored automatically.
  {
    AddComponentDialog dialog(*mWsDb, settings, {}, {}, nullptr);
    QCheckBox& cbx = TestHelpers::getChild<QCheckBox>(dialog, "cbxAddMore");
    EXPECT_EQ(newValue, cbx.isChecked());
    EXPECT_EQ(newValue, dialog.getAutoOpenAgain());
  }
}

TEST_F(AddComponentDialogTest, testChooseComponentDevice) {
  // - cat 1
  //   - cat 2
  //     - cmp 1
  //     - cmp 2
  //       - dev 1
  int catId = mWriter->addCategory<ComponentCategory>(
      0, toAbs("cat1"), uuid(1), version("0.1"), false, std::nullopt);
  mWriter->addTranslation<ComponentCategory>(catId, "", ElementName("cat 1"),
                                             std::nullopt, std::nullopt);
  catId = mWriter->addCategory<ComponentCategory>(
      0, toAbs("cat2"), uuid(2), version("0.1"), false, uuid(1));
  mWriter->addTranslation<ComponentCategory>(catId, "", ElementName("cat 2"),
                                             std::nullopt, std::nullopt);
  int cmpId = mWriter->addElement<Component>(0, toAbs("cmp1"), uuid(3),
                                             version("0.1"), false, QString());
  mWriter->addTranslation<Component>(cmpId, "", ElementName("cmp 1"),
                                     std::nullopt, std::nullopt);
  mWriter->addToCategory<Component>(cmpId, uuid(2));
  cmpId = mWriter->addElement<Component>(0, toAbs(uuid(4).toStr()), uuid(4),
                                         version("0.1"), false, QString());
  mWriter->addTranslation<Component>(cmpId, "", ElementName("cmp 2"),
                                     std::nullopt, std::nullopt);
  mWriter->addToCategory<Component>(cmpId, uuid(2));
  int pkgId = mWriter->addElement<Package>(0, toAbs(uuid(5).toStr()), uuid(5),
                                           version("0.1"), false, QString());
  mWriter->addTranslation<Package>(pkgId, "", ElementName("pkg 1"),
                                   std::nullopt, std::nullopt);
  int devId =
      mWriter->addDevice(0, toAbs(uuid(6).toStr()), uuid(6), version("0.1"),
                         false, QString(), uuid(4), uuid(5));
  mWriter->addTranslation<Device>(devId, "", ElementName("dev 1"), std::nullopt,
                                  std::nullopt);

  // Create component
  TransactionalDirectory cmp2Dir(mFs, uuid(4).toStr());
  Component cmp2(uuid(4), version("0.1"), "", QDateTime::currentDateTime(),
                 ElementName("cmp 2"), "", "");
  auto cmp2SymbVar1 = std::make_shared<ComponentSymbolVariant>(
      uuid(7), "", ElementName("var 1"), "");
  cmp2.getSymbolVariants().append(cmp2SymbVar1);
  auto cmp2SymbVar2 = std::make_shared<ComponentSymbolVariant>(
      uuid(8), "", ElementName("var 2"), "");
  cmp2.getSymbolVariants().append(cmp2SymbVar2);
  cmp2.saveTo(cmp2Dir);

  // Create package
  TransactionalDirectory pkg1Dir(mFs, uuid(5).toStr());
  Package pkg1(uuid(5), version("0.1"), "", QDateTime::currentDateTime(),
               ElementName("pkg 1"), "", "", Package::AssemblyType::Tht);
  pkg1.saveTo(pkg1Dir);

  // Create device
  TransactionalDirectory dev1Dir(mFs, uuid(6).toStr());
  Device dev1(uuid(6), version("0.1"), "", QDateTime::currentDateTime(),
              ElementName("dev 1"), "", "", uuid(4), uuid(5));
  dev1.saveTo(dev1Dir);

  // Save everything to disk
  mFs->save();

  // Create dialog
  WorkspaceSettings settings;
  AddComponentDialog dialog(*mWsDb, settings, {}, {}, nullptr);
  QTreeView& catView =
      TestHelpers::getChild<QTreeView>(dialog, "treeCategories");
  QTreeWidget& cmpView =
      TestHelpers::getChild<QTreeWidget>(dialog, "treeComponents");
  QLabel& lblCmpName = TestHelpers::getChild<QLabel>(dialog, "lblCompName");
  QComboBox& cbxSymbVar =
      TestHelpers::getChild<QComboBox>(dialog, "cbxSymbVar");
  QLabel& lblDevName = TestHelpers::getChild<QLabel>(dialog, "lblDeviceName");

  // Select cat 2
  QModelIndex cat1Index = catView.model()->index(0, 0);
  EXPECT_EQ("cat 1", cat1Index.data().toString().toStdString());
  QModelIndex cat2Index = catView.model()->index(0, 0, cat1Index);
  EXPECT_EQ("cat 2", cat2Index.data().toString().toStdString());
  catView.setCurrentIndex(cat2Index);
  EXPECT_EQ(2, cmpView.model()->rowCount());

  // Select cmp 2
  QModelIndex cmp2Index = cmpView.model()->index(1, 0);
  EXPECT_EQ("cmp 2", cmp2Index.data().toString().toStdString());
  cmpView.setCurrentIndex(cmp2Index);
  EXPECT_EQ("cmp 2", lblCmpName.text().toStdString());
  EXPECT_EQ(2, cbxSymbVar.count());
  EXPECT_EQ("var 1", cbxSymbVar.currentText().toStdString());

  // Select symbvar 2
  cbxSymbVar.setCurrentIndex(1);
  EXPECT_EQ("var 2", cbxSymbVar.currentText().toStdString());

  // Check getters
  ASSERT_TRUE(dialog.getSelectedComponent() != nullptr);
  EXPECT_EQ(str(uuid(4)), str(dialog.getSelectedComponent()->getUuid()));
  ASSERT_TRUE(dialog.getSelectedSymbolVariant() != nullptr);
  EXPECT_EQ(str(uuid(8)), str(dialog.getSelectedSymbolVariant()->getUuid()));
  EXPECT_EQ(nullptr, dialog.getSelectedDevice());

  // Now select dev 1
  QModelIndex dev1Index = cmpView.model()->index(0, 0, cmp2Index);
  EXPECT_EQ("dev 1", dev1Index.data().toString().toStdString());
  cmpView.setCurrentIndex(dev1Index);
  EXPECT_EQ("dev 1 [pkg 1]", lblDevName.text().toStdString());

  // Check getters again
  ASSERT_TRUE(dialog.getSelectedComponent() != nullptr);
  EXPECT_EQ(str(uuid(4)), str(dialog.getSelectedComponent()->getUuid()));
  ASSERT_TRUE(dialog.getSelectedSymbolVariant() != nullptr);
  EXPECT_EQ(str(uuid(8)), str(dialog.getSelectedSymbolVariant()->getUuid()));
  ASSERT_TRUE(dialog.getSelectedDevice() != nullptr);
  EXPECT_EQ(str(uuid(6)), str(dialog.getSelectedDevice()->getUuid()));
}

TEST_F(AddComponentDialogTest, testSetNormOrder) {
  // - cat 1
  //   - cmp 1
  int catId = mWriter->addCategory<ComponentCategory>(
      0, toAbs("cat1"), uuid(1), version("0.1"), false, std::nullopt);
  mWriter->addTranslation<ComponentCategory>(catId, "", ElementName("cat 1"),
                                             std::nullopt, std::nullopt);
  int cmpId = mWriter->addElement<Component>(0, toAbs(uuid(3).toStr()), uuid(3),
                                             version("0.1"), false, QString());
  mWriter->addTranslation<Component>(cmpId, "", ElementName("cmp 1"),
                                     std::nullopt, std::nullopt);
  mWriter->addToCategory<Component>(cmpId, uuid(1));

  // Create component
  TransactionalDirectory cmp2Dir(mFs, uuid(3).toStr());
  Component cmp2(uuid(3), version("0.1"), "", QDateTime::currentDateTime(),
                 ElementName("cmp 2"), "", "");
  auto cmp2SymbVar1 = std::make_shared<ComponentSymbolVariant>(
      uuid(4), "", ElementName("var 1"), "");
  cmp2.getSymbolVariants().append(cmp2SymbVar1);
  auto cmp2SymbVar2 = std::make_shared<ComponentSymbolVariant>(
      uuid(5), "NORM", ElementName("var 2"), "");
  cmp2.getSymbolVariants().append(cmp2SymbVar2);
  cmp2.saveTo(cmp2Dir);

  // Save everything to disk
  mFs->save();

  // Create dialog
  WorkspaceSettings settings;
  AddComponentDialog dialog(*mWsDb, settings, {}, {"NORM"}, nullptr);
  QTreeView& catView =
      TestHelpers::getChild<QTreeView>(dialog, "treeCategories");
  QTreeWidget& cmpView =
      TestHelpers::getChild<QTreeWidget>(dialog, "treeComponents");
  QComboBox& cbxSymbVar =
      TestHelpers::getChild<QComboBox>(dialog, "cbxSymbVar");

  // Select cmp 1 and check selected symbol variant
  catView.setCurrentIndex(catView.model()->index(0, 0));
  cmpView.setCurrentIndex(cmpView.model()->index(0, 0));
  EXPECT_EQ("var 2 [NORM]", cbxSymbVar.currentText().toStdString());

  // Change norm order
  dialog.setNormOrder({});

  // Update selection and check selected symbol variant again
  catView.setCurrentIndex(QModelIndex());
  catView.setCurrentIndex(catView.model()->index(0, 0));
  cmpView.setCurrentIndex(cmpView.model()->index(0, 0));
  EXPECT_EQ("var 1", cbxSymbVar.currentText().toStdString());
}

// https://github.com/LibrePCB/LibrePCB/issues/1797
TEST_F(AddComponentDialogTest, testPreselectedSymbolVariant) {
  // - cat 1
  //   - cmp 1
  int catId = mWriter->addCategory<ComponentCategory>(
      0, toAbs("cat1"), uuid(1), version("0.1"), false, std::nullopt);
  mWriter->addTranslation<ComponentCategory>(catId, "", ElementName("cat 1"),
                                             std::nullopt, std::nullopt);
  int cmpId = mWriter->addElement<Component>(0, toAbs(uuid(2).toStr()), uuid(2),
                                             version("0.1"), false, QString());
  mWriter->addTranslation<Component>(cmpId, "", ElementName("cmp 1"),
                                     std::nullopt, std::nullopt);
  mWriter->addToCategory<Component>(cmpId, uuid(1));

  // Create component with three symbol variants
  TransactionalDirectory cmpDir(mFs, uuid(2).toStr());
  Component cmp(uuid(2), version("0.1"), "", QDateTime::currentDateTime(),
                ElementName("cmp 1"), "", "");
  cmp.getSymbolVariants().append(std::make_shared<ComponentSymbolVariant>(
      uuid(3), "", ElementName("var 1"), ""));
  cmp.getSymbolVariants().append(std::make_shared<ComponentSymbolVariant>(
      uuid(4), "IEC 60617", ElementName("var 2"), ""));
  cmp.getSymbolVariants().append(std::make_shared<ComponentSymbolVariant>(
      uuid(5), "IEEE 315", ElementName("var 3"), ""));
  cmp.saveTo(cmpDir);

  // Save everything to disk
  mFs->save();

  // Helper to select the component and return the preselected symbol variant
  auto getPreselectedSymbVar = [](AddComponentDialog& dialog) {
    QTreeView& catView =
        TestHelpers::getChild<QTreeView>(dialog, "treeCategories");
    QTreeWidget& cmpView =
        TestHelpers::getChild<QTreeWidget>(dialog, "treeComponents");
    catView.setCurrentIndex(catView.model()->index(0, 0));
    cmpView.setCurrentIndex(cmpView.model()->index(0, 0));
    return TestHelpers::getChild<QComboBox>(dialog, "cbxSymbVar")
        .currentText()
        .toStdString();
  };

  WorkspaceSettings settings;
  settings.libraryNormOrder.set({"IEEE 315"});

  // Without any norms configured, the first variant is preselected.
  {
    WorkspaceSettings emptySettings;
    AddComponentDialog dialog(*mWsDb, emptySettings, {}, {}, nullptr);
    EXPECT_EQ("var 1", getPreselectedSymbVar(dialog));
  }

  // If no variant matches the project norm, the workspace norm is used.
  {
    AddComponentDialog dialog(*mWsDb, settings, {}, {"DIN 40900"}, nullptr);
    EXPECT_EQ("var 3 [IEEE 315]", getPreselectedSymbVar(dialog));
  }

  // The project norm has priority over the workspace norm. In addition, the
  // norms are compared case insensitive and ignoring special characters.
  {
    AddComponentDialog dialog(*mWsDb, settings, {}, {"iec-60617"}, nullptr);
    EXPECT_EQ("var 2 [IEC 60617]", getPreselectedSymbVar(dialog));
  }

  // A variant which is already used in the project has the highest priority.
  {
    auto getUsedSymbVars = [this](const Uuid& libCmp) {
      return (libCmp == uuid(2)) ? QSet<Uuid>{uuid(5)} : QSet<Uuid>();
    };
    AddComponentDialog dialog(*mWsDb, settings, {}, {"IEC 60617"},
                              getUsedSymbVars);
    EXPECT_EQ("var 3 [IEEE 315]", getPreselectedSymbVar(dialog));
  }

  // A manually chosen variant is memorized for the next time.
  {
    AddComponentDialog dialog(*mWsDb, settings, {}, {"IEC 60617"},
                              [](const Uuid&) { return QSet<Uuid>(); });
    EXPECT_EQ("var 2 [IEC 60617]", getPreselectedSymbVar(dialog));
    TestHelpers::getChild<QComboBox>(dialog, "cbxSymbVar").setCurrentIndex(0);
    TestHelpers::getChild<QDialogButtonBox>(dialog, "buttonBox")
        .button(QDialogButtonBox::Ok)
        ->click();
  }
  {
    AddComponentDialog dialog(*mWsDb, settings, {}, {"IEC 60617"},
                              [](const Uuid&) { return QSet<Uuid>(); });
    EXPECT_EQ("var 1", getPreselectedSymbVar(dialog));
  }

  // But a variant already used in the project still has a higher priority.
  {
    auto getUsedSymbVars = [this](const Uuid& libCmp) {
      return (libCmp == uuid(2)) ? QSet<Uuid>{uuid(4)} : QSet<Uuid>();
    };
    AddComponentDialog dialog(*mWsDb, settings, {}, {}, getUsedSymbVars);
    EXPECT_EQ("var 2 [IEC 60617]", getPreselectedSymbVar(dialog));
  }
}

TEST_F(AddComponentDialogTest, testSearch) {
  int cmpId = mWriter->addElement<Component>(0, toAbs("cmp1"), uuid(1),
                                             version("0.1"), false, QString());
  mWriter->addTranslation<Component>(cmpId, "", ElementName("cmp 1"),
                                     std::nullopt, "key 1");
  cmpId = mWriter->addElement<Component>(0, toAbs("cmp2"), uuid(2),
                                         version("0.1"), false, QString());
  mWriter->addTranslation<Component>(cmpId, "", ElementName("cmp 2"),
                                     std::nullopt, std::nullopt);

  // Create dialog
  WorkspaceSettings settings;
  AddComponentDialog dialog(*mWsDb, settings, {}, {}, nullptr);
  QLineEdit& edtSearch = TestHelpers::getChild<QLineEdit>(dialog, "edtSearch");
  QTreeWidget& cmpView =
      TestHelpers::getChild<QTreeWidget>(dialog, "treeComponents");

  // Search "cmp" -> 2 results
  edtSearch.setText("cmp");
  EXPECT_EQ(2, cmpView.model()->rowCount());
  EXPECT_EQ("cmp 1",
            cmpView.model()->index(0, 0).data().toString().toStdString());
  EXPECT_EQ("cmp 2",
            cmpView.model()->index(1, 0).data().toString().toStdString());

  // Search "foo" -> 0 results
  edtSearch.setText("foo");
  EXPECT_EQ(0, cmpView.model()->rowCount());

  // Search "key" -> 1 results
  edtSearch.setText("key");
  EXPECT_EQ(1, cmpView.model()->rowCount());
  EXPECT_EQ("cmp 1",
            cmpView.model()->index(0, 0).data().toString().toStdString());
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace tests
}  // namespace editor
}  // namespace librepcb
