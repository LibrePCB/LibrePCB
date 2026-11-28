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
#include "outputjobsrpc.h"

#include "../../project/cmd/cmdprojectedit.h"
#include "../../project/projecteditor.h"
#include "../../undostack.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/job/archiveoutputjob.h>
#include <librepcb/core/job/bomoutputjob.h>
#include <librepcb/core/job/gerberexcellonoutputjob.h>
#include <librepcb/core/job/graphicsoutputjob.h>
#include <librepcb/core/job/lppzoutputjob.h>
#include <librepcb/core/job/pickplaceoutputjob.h>
#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/boardfabricationoutputsettings.h>
#include <librepcb/core/project/outputjobrunner.h>
#include <librepcb/core/project/project.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

static QVariantList summaries(const OutputJobList& jobs) {
  QVariantList result;
  for (const OutputJob& job : jobs) {
    result.append(QVariantMap{
        {"uuid", toVariant(job.getUuid())},
        {"type", job.getType()},
        {"name", *job.getName()},
    });
  }
  return result;
}

/// Copied from OutputJobsDialog.
static std::shared_ptr<GerberExcellonOutputJob> migratedBoardFabSettings(
    const Project& prj) noexcept {
  if (auto brd = prj.getBoards().value(0)) {
    const BoardFabricationOutputSettings& old =
        brd->getFabricationOutputSettings();
    auto job = GerberExcellonOutputJob::defaultStyle();
    job->setSuffixDrills(old.getSuffixDrills());
    job->setSuffixDrillsNpth(old.getSuffixDrillsNpth());
    job->setSuffixDrillsPth(old.getSuffixDrillsPth());
    job->setSuffixDrillsBlindBuried(old.getSuffixDrillsBlindBuried());
    job->setSuffixOutlines(old.getSuffixOutlines());
    job->setSuffixCopperTop(old.getSuffixCopperTop());
    job->setSuffixCopperInner(old.getSuffixCopperInner());
    job->setSuffixCopperBot(old.getSuffixCopperBot());
    job->setSuffixSolderMaskTop(old.getSuffixSolderMaskTop());
    job->setSuffixSolderMaskBot(old.getSuffixSolderMaskBot());
    job->setSuffixSilkscreenTop(old.getSuffixSilkscreenTop());
    job->setSuffixSilkscreenBot(old.getSuffixSilkscreenBot());
    job->setSuffixSolderPasteTop(old.getSuffixSolderPasteTop());
    job->setSuffixSolderPasteBot(old.getSuffixSolderPasteBot());
    job->setMergeDrillFiles(old.getMergeDrillFiles());
    job->setUseG85SlotCommand(old.getUseG85SlotCommand());
    job->setEnableSolderPasteTop(old.getEnableSolderPasteTop());
    job->setEnableSolderPasteBot(old.getEnableSolderPasteBot());
    return job;
  }
  return nullptr;
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void OutputJobsRpc::list(GuiApplication& app, RpcObjectRegistry& registry,
                         RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  request.send({{"jobs", summaries(editor.getProject().getOutputJobs())}});
}

void OutputJobsRpc::add_defaults(GuiApplication& app,
                                 RpcObjectRegistry& registry,
                                 RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Project& project = editor.getProject();

  // Same as OutputJobsDialog does.
  OutputJobList jobs = project.getOutputJobs();
  auto gerber = migratedBoardFabSettings(project);
  if (!gerber) {
    gerber = GerberExcellonOutputJob::defaultStyle();
  }
  auto pnp = std::make_shared<PickPlaceOutputJob>();
  auto bom = std::make_shared<BomOutputJob>();
  bom->setCustomAttributes(project.getCustomBomAttributes());
  auto archive = std::make_shared<ArchiveOutputJob>();
  archive->setInputJobs({
      {gerber->getUuid(), QString()},
  });
  jobs.append(GraphicsOutputJob::schematicPdf());
  jobs.append(GraphicsOutputJob::boardAssemblyPdf());
  jobs.append(gerber);
  jobs.append(pnp);
  jobs.append(bom);
  jobs.append(archive);
  jobs.append(std::make_shared<LppzOutputJob>());

  auto cmd = std::make_unique<CmdProjectEdit>(project);
  cmd->setOutputJobs(jobs);
  editor.getUndoStack().execCmd(cmd.release());  // can throw
  request.send({{"jobs", summaries(project.getOutputJobs())}});
}

void OutputJobsRpc::run(GuiApplication& app, RpcObjectRegistry& registry,
                        RpcRequest& request) {
  Q_UNUSED(app);
  auto& editor = registry.getAs<ProjectEditor>(request.getArg("obj"));
  Project& project = editor.getProject();
  const OutputJobList& allJobs = project.getOutputJobs();

  // Determine the jobs to run (including dependencies of selected jobs, in
  // the same order as configured in the project).
  QVector<std::shared_ptr<OutputJob>> jobs;
  if (auto selected = getOptionalArg<QSet<Uuid>>(request, "jobs")) {
    QSet<Uuid> required = *selected;
    for (const Uuid& uuid : *selected) {
      std::shared_ptr<const OutputJob> job = allJobs.find(uuid);
      if (!job) {
        throw RpcInvalidArgs(
            QString("Output job '%1' does not exist.").arg(uuid.toStr()));
      }
      required |= job->getDependencies();
    }
    for (int i = 0; i < allJobs.count(); ++i) {
      if (required.contains(allJobs.at(i)->getUuid())) {
        jobs.append(allJobs.value(i)->cloneShared());
      }
    }
  } else {
    for (int i = 0; i < allJobs.count(); ++i) {
      jobs.append(allJobs.value(i)->cloneShared());
    }
  }

  // Run the jobs (blocking).
  QStringList warnings;
  OutputJobRunner runner(project);
  QObject::connect(&runner, &OutputJobRunner::warning,
                   [&warnings](const QString& msg) { warnings.append(msg); });
  runner.run(jobs);  // can throw

  QVariantList paths;
  for (const FilePath& fp : runner.getWrittenFiles()) {
    paths.append(fp.toStr());
  }
  request.send({
      {"directory", runner.getOutputDirectory().toStr()},
      {"paths", paths},
      {"warnings", toVariant(warnings)},
  });
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
