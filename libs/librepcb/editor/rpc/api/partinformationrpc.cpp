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
#include "partinformationrpc.h"

#include "../../guiapplication.h"
#include "../../project/partinformationprovider.h"
#include "../rpccontext.h"
#include "../rpcnotification.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/serialization/sexpression.h>
#include <librepcb/core/workspace/workspace.h>
#include <librepcb/core/workspace/workspacesettings.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Constants
 ******************************************************************************/

using Part = PartInformationProvider::Part;

/// Maximum number of parts to fetch per call.
static constexpr int MAX_FETCH_PER_CALL = 10;

/// Maximum number of parts to fetch within #QUOTA_WINDOW_SECS.
static constexpr int QUOTA_LIMIT = 50;

/// Rolling window of the quota.
static constexpr qint64 QUOTA_WINDOW_SECS = 24 * 3600;

/// Timeout for the parts information service to become operational.
static constexpr qint64 OPERATION_TIMEOUT_MS = 5000;

/// Timeout for fetching parts.
static constexpr qint64 FETCH_TIMEOUT_MS = 20000;

/// Interval for checking whether fetching parts has finished.
static constexpr int POLL_INTERVAL_MS = 200;

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

/// Timestamps of all fetched parts within the quota window (global quota
/// shared by all RPC clients, the parts fetched by the GUI are not counted).
static QList<qint64> sFetchTimestamps;

static int getRemainingQuota() noexcept {
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  sFetchTimestamps.removeIf(
      [now](qint64 ts) { return (now - ts) >= QUOTA_WINDOW_SECS; });
  return std::max(QUOTA_LIMIT - static_cast<int>(sFetchTimestamps.count()), 0);
}

static void scheduleFetch(PartInformationProvider& provider,
                          const QList<Part>& parts) noexcept {
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  for (const Part& part : parts) {
    provider.scheduleRequest(part);
    sFetchTimestamps.append(now);
  }
  provider.requestScheduledParts();
}

static QVariantList toVariant(const QList<Part>& parts) noexcept {
  QVariantList list;
  for (const Part& part : parts) {
    list.append(QVariantMap{
        {"mpn", part.mpn},
        {"manufacturer", part.manufacturer},
    });
  }
  return list;
}

static QVariantMap buildResult(PartInformationProvider& provider,
                               const QList<Part>& parts,
                               const QList<Part>& skipped, bool available,
                               bool autofetch) {
  std::unique_ptr<SExpression> root = SExpression::createList("parts");
  for (const Part& part : parts) {
    if (auto info = provider.getPartInfo(part)) {
      info->serialize(root->appendList("part"));  // can throw
    }
  }
  return {
      {"content", toVariant(*root)},
      {"skipped", toVariant(skipped)},
      {"available", available},
      {"autofetch", autofetch},
      {"quota_remaining", getRemainingQuota()},
  };
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void PartInformationRpc::query(RpcContext& ctx, RpcRequest& request) {
  PartInformationProvider& provider = PartInformationProvider::instance();
  const WorkspaceSettings& settings = ctx.app.getWorkspace().getSettings();
  const bool autofetch = settings.autofetchLivePartInformation.get();
  const bool available = settings.getApiEndpointForPartsInfo().has_value();
  const bool fetch = getOptionalArg<bool>(request, "fetch").value_or(false);

  // Parse the requested parts.
  QList<Part> parts;
  for (const QVariantMap& map : getArg<QList<QVariantMap>>(request, "parts")) {
    const Part part{map.value("mpn").toString(),
                    map.value("manufacturer").toString()};
    if (part.mpn.isEmpty() || part.manufacturer.isEmpty()) {
      throw RpcInvalidArgs("MPN and manufacturer of parts must not be empty.");
    }
    if (!parts.contains(part)) {
      parts.append(part);
    }
  }

  // Check permissions.
  ctx.perms.require(request, RpcScope::Project, RpcLevel::Read);

  // Determine the parts to fetch (within the limits) and the parts which
  // are already being fetched (e.g. requested by the GUI). Parts exceeding
  // the limits are not fetched at all.
  QList<Part> toFetch;
  QList<Part> toWaitFor;
  QList<Part> skipped;
  const int maxFetch = std::min(MAX_FETCH_PER_CALL, getRemainingQuota());
  for (const Part& part : parts) {
    if (provider.getPartInfo(part)) {
      continue;  // Cached.
    } else if (fetch && (!available)) {
      continue;  // Service not available, not fetched.
    } else if (fetch && provider.isOngoing(part)) {
      toWaitFor.append(part);
    } else if (fetch && (toFetch.count() < maxFetch)) {
      toFetch.append(part);
      toWaitFor.append(part);
    } else {
      skipped.append(part);
    }
  }

  // If nothing needs to be fetched, respond immediately.
  if (toWaitFor.isEmpty()) {
    request.send(buildResult(provider, parts, skipped, available, autofetch));
    return;
  }

  // Otherwise, fetch the parts and respond asynchronously. If the service
  // is not operational yet, fetching is started once it is operational.
  bool scheduled = false;
  if (provider.isOperational()) {
    scheduleFetch(provider, toFetch);
    scheduled = true;
  } else {
    provider.startOperation();
  }
  request.makeAsync(provider);
  request.send(RpcNotification());
  QTimer* timer = new QTimer(&provider);
  QObject::connect(&request, &QObject::destroyed, timer, &QObject::deleteLater);
  QObject::connect(
      timer, &QTimer::timeout, &request,
      [&request, &provider, parts, toFetch, toWaitFor, skipped, autofetch,
       scheduled, startMs = QDateTime::currentMSecsSinceEpoch()]() mutable {
        try {
          const qint64 elapsedMs =
              QDateTime::currentMSecsSinceEpoch() - startMs;
          if (!scheduled) {
            if (provider.isOperational()) {
              scheduleFetch(provider, toFetch);
              scheduled = true;
            } else if (elapsedMs > OPERATION_TIMEOUT_MS) {
              // Service not available, the parts were not fetched.
              request.send(
                  buildResult(provider, parts, skipped, false, autofetch));
              return;
            } else {
              return;  // Keep waiting.
            }
          }
          // Note: Fetching might have stalled after an error, thus
          // re-triggering it.
          provider.requestScheduledParts();
          const bool ongoing = std::any_of(toWaitFor.begin(), toWaitFor.end(),
                                           [&provider](const Part& part) {
                                             return provider.isOngoing(part);
                                           });
          if ((!ongoing) || (elapsedMs > FETCH_TIMEOUT_MS)) {
            request.send(
                buildResult(provider, parts, skipped, true, autofetch));
          }
        } catch (const RpcError& e) {
          request.send(e);
        } catch (const std::exception& e) {
          request.send(RpcCommandFailed(e.what()));
        }
      });
  QObject::connect(&request, &RpcRequest::cancelled, &request,
                   [&request]() { request.send(RpcCancelled()); });
  timer->start(POLL_INTERVAL_MS);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
