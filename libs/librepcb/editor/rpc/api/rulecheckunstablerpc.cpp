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
#include "rulecheckunstablerpc.h"

#include "../../library/libraryeditortab.h"
#include "../../project/board/boardeditor.h"
#include "../../project/projecteditor.h"
#include "../rpccontext.h"
#include "../rpcnotification.h"
#include "../rpcobjectregistry.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/project/board/board.h>
#include <librepcb/core/project/board/drc/boarddesignrulecheck.h>
#include <librepcb/core/project/erc/electricalrulecheck.h>
#include <librepcb/core/project/project.h>
#include <librepcb/core/rulecheck/rulecheckmessage.h>
#include <librepcb/core/serialization/sexpression.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

using namespace rpc;

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

static QString getHandle(const RuleCheckMessage& msg) noexcept {
  return QCryptographicHash::hash(msg.getApproval().toByteArray(),
                                  QCryptographicHash::Sha256)
      .toHex();
}

static const char* severityToString(RuleCheckMessage::Severity severity) {
  switch (severity) {
    case RuleCheckMessage::Severity::Hint:
      return "hint";
    case RuleCheckMessage::Severity::Warning:
      return "warning";
    case RuleCheckMessage::Severity::Error:
      return "error";
  }
  throw RpcInternalError();
}

static std::pair<RuleCheckMessageList, QSet<SExpression>> runChecks(
    LibraryEditorTab& tab) {
  if (auto result = tab.runChecks()) {
    return *result;
  } else {
    throw RpcUnexpectedState(
        "The checks are currently not available (e.g. because a tool is active "
        "in the editor, or the checks failed).");
  }
}

static QVariantMap summary(const RuleCheckMessage& msg,
                           const QSet<SExpression>& approved) {
  return {
      {"obj", getHandle(msg)},
      {"severity", severityToString(msg.getSeverity())},
      {"message", msg.getMessage()},
      {"description", msg.getDescription()},
      {"approved", approved.contains(msg.getApproval())},
      {"locations",
       toVariant(msg.getLocations(),
                 [](const Path& p) { return toVariant(p); })},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void RuleCheckUnstableRpc::run(RpcContext& ctx, RpcRequest& request) {
  const bool quick = getOptionalArg<bool>(request, "quick").value_or(false);

  auto sendResponse = [&request](const RuleCheckMessageList& messages,
                                 const QSet<SExpression>& approved) {
    request.send({
        {"messages",
         toVariant(messages,
                   [&](const std::shared_ptr<const RuleCheckMessage>& msg) {
                     return summary(*msg, approved);
                   })},
    });
  };

  if (auto tab = tryGetLibraryElementTab(ctx.registry, request.getArg("obj"))) {
    // Library element checks: Synchronous.
    requireObject(ctx, request, *tab, RpcLevel::Read);
    const auto result = runChecks(*tab);  // can throw
    sendResponse(result.first, result.second);
  } else if (auto editor =
                 ctx.registry.tryGetAs<ProjectEditor>(request.getArg("obj"))) {
    // ERC: Synchronous.
    requireObject(ctx, request, *editor, RpcLevel::Read);
    const auto messages = editor->runErc();
    if (!messages) throw RpcInternalError("ERC failed.");
    sendResponse(*messages, editor->getProject().getErcMessageApprovals());
  } else if (auto editor =
                 ctx.registry.tryGetAs<BoardEditor>(request.getArg("obj"))) {
    // DRC: Asynchronous.
    requireObject(ctx, request, *editor, RpcLevel::Read);
    request.send(RpcNotification().progress(5));
    // Starting the DRC processes events, keep the project alive in case the
    // user closes it in the meantime. The board could still be removed.
    // Note: The finished signal might still be delivered after the board
    // editor got destroyed, thus the QPointer is used there too.
    const auto prjEditorPtr =
        getSharedProjectEditor(ctx.app, editor->getProjectEditor());
    const QPointer<BoardEditor> editorPtr(editor);
    BoardDesignRuleCheck& drc = editor->startDrc(quick);
    if (!editorPtr) throw RpcUnexpectedState("The board has been closed.");
    if (!drc.isRunning()) throw RpcInternalError();
    request.makeAsync(drc);
    QObject::connect(&request, &RpcRequest::cancelled, &drc,
                     &BoardDesignRuleCheck::cancel);
    QObject::connect(&drc, &BoardDesignRuleCheck::progressPercent, &request,
                     [&request](int percent) {
                       request.send(RpcNotification().progress(percent));
                     });
    QObject::connect(
        &drc, &BoardDesignRuleCheck::finished, &request,
        [editorPtr, &request,
         sendResponse](const BoardDesignRuleCheck::Result& result) {
          request.run([&]() {
            if (!editorPtr) {
              request.send(RpcUnexpectedState("The board has been closed."));
            } else if (result.errors.isEmpty()) {
              sendResponse(result.messages,
                           editorPtr->getBoard().getDrcMessageApprovals());
            } else {
              request.send(RpcCommandFailed(result.errors.join("\n")));
            }
          });
        });
  } else {
    throw RpcInvalidHandle();
  }
}

void RuleCheckUnstableRpc::set(RpcContext& ctx, RpcRequest& request) {
  const auto handles = getArg<QStringList>(request, "messages");
  const bool approved = getArg<bool>(request, "approved");

  // Only accept approvals of existing messages, to avoid injecting arbitrary
  // S-expressions into the approvals.
  auto getApprovals = [&handles](const RuleCheckMessageList& messages) {
    QHash<QString, SExpression> approvals;
    for (const auto& msg : messages) {
      approvals.insert(getHandle(*msg), msg->getApproval());
    }
    QList<SExpression> result;
    for (const QString& handle : handles) {
      if (!approvals.contains(handle)) {
        throw RpcInvalidArgs(QString("Unknown message: %1").arg(handle));
      }
      result.append(approvals.value(handle));
    }
    return result;
  };

  if (auto tab = tryGetLibraryElementTab(ctx.registry, request.getArg("obj"))) {
    // Library element checks
    requireObject(ctx, request, *tab, RpcLevel::Write);
    checkWritable(*tab);
    const QList<SExpression> approvals =
        getApprovals(runChecks(*tab).first);  // can throw
    for (const SExpression& approval : approvals) {
      tab->setMessageApproved(approval, approved);
    }
    request.send();
  } else if (auto editor =
                 ctx.registry.tryGetAs<ProjectEditor>(request.getArg("obj"))) {
    // ERC
    requireObject(ctx, request, *editor, RpcLevel::Write);
    const auto messages = editor->runErc();
    if (!messages) throw RpcInternalError("ERC failed.");
    const QList<SExpression> approvals = getApprovals(*messages);
    for (const SExpression& approval : approvals) {
      editor->setErcMessageApproved(approval, approved);
    }
    request.send();
  } else if (auto editor =
                 ctx.registry.tryGetAs<BoardEditor>(request.getArg("obj"))) {
    // DRC (messages of the last run)
    requireObject(ctx, request, *editor, RpcLevel::Write);
    const QList<SExpression> approvals = getApprovals(editor->getDrcMessages());
    for (const SExpression& approval : approvals) {
      editor->setDrcMessageApproved(approval, approved);
    }
    request.send();
  } else {
    throw RpcInvalidHandle();
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
