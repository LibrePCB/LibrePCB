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
#include "bi_netsegment.h"

#include "../../../utils/scopeguardlist.h"
#include "../../circuit/circuit.h"
#include "../../circuit/componentsignalinstance.h"
#include "../../circuit/netsignal.h"
#include "../../project.h"
#include "../board.h"
#include "bi_device.h"
#include "bi_netline.h"
#include "bi_netpoint.h"
#include "bi_pad.h"
#include "bi_via.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

BI_NetSegment::BI_NetSegment(Board& board, const Uuid& uuid, NetSignal* signal)
  : BI_Base(board), mUuid(uuid), mNetSignal(signal) {
}

BI_NetSegment::~BI_NetSegment() noexcept {
  // delete all items
  qDeleteAll(mNetLines);
  mNetLines.clear();
  qDeleteAll(mNetPoints);
  mNetPoints.clear();
  qDeleteAll(mVias);
  mVias.clear();
}

/*******************************************************************************
 *  Getters
 ******************************************************************************/

QString BI_NetSegment::getNetNameToDisplay(bool fallback) const noexcept {
  return mNetSignal ? *mNetSignal->getName()
                    : (fallback ? tr("(no net)") : QString());
}

bool BI_NetSegment::containsFootprintPads() const noexcept {
  for (const BI_NetLine* netLine : mNetLines) {
    for (const BI_NetLineAnchor* anchor :
         {&netLine->getP1(), &netLine->getP2()}) {
      const BI_Pad* pad = dynamic_cast<const BI_Pad*>(anchor);
      if (pad && pad->getDevice()) {
        return true;
      }
    }
  }
  return false;
}

std::optional<Length> BI_NetSegment::calcLongestPathLength() const noexcept {
  if (mNetLines.isEmpty()) {
    return std::nullopt;  // There is no path at all.
  }

  // Determine the distance of each anchor to the given start anchor, assuming
  // there are no loops (then every anchor is reached exactly once).
  auto getDistances = [](const BI_NetLineAnchor& start) {
    QHash<const BI_NetLineAnchor*, Length> distances{{&start, Length(0)}};
    QVector<const BI_NetLineAnchor*> queue{&start};
    while (!queue.isEmpty()) {
      const BI_NetLineAnchor* anchor = queue.takeLast();
      const Length distance = distances.value(anchor);
      for (const BI_NetLine* netLine : anchor->getNetLines()) {
        const BI_NetLineAnchor* next = netLine->getOtherPoint(*anchor);
        if (!distances.contains(next)) {
          distances.insert(next, distance + netLine->getLength());
          queue.append(next);
        }
      }
    }
    return distances;
  };

  // Since net segments are always connected, they are loop-free exactly if
  // they contain one net line less than anchors.
  auto distances = getDistances(mNetLines.first()->getP1());
  if (mNetLines.count() != (distances.count() - 1)) {
    return std::nullopt;
  }

  // Double sweep algorithm: The anchor with the highest distance to an
  // arbitrary anchor is an endpoint of the longest path, thus a second sweep
  // starting from there leads to its length.
  const auto otherEnd = std::max_element(distances.begin(), distances.end());
  distances = getDistances(*otherEnd.key());
  return *std::max_element(distances.begin(), distances.end());
}

bool BI_NetSegment::isUsed() const noexcept {
  return ((!mVias.isEmpty()) || (!mNetPoints.isEmpty()) ||
          (!mNetLines.isEmpty()));
}

/*******************************************************************************
 *  Setters
 ******************************************************************************/

void BI_NetSegment::setNetSignal(NetSignal* netsignal) {
  if (netsignal != mNetSignal) {
    if ((isUsed() && isAddedToBoard()) ||
        (netsignal && (netsignal->getCircuit() != getCircuit()))) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (isAddedToBoard()) {
      ScopeGuardList sgl;
      if (mNetSignal) {
        mNetSignal->unregisterBoardNetSegment(*this);  // can throw
        sgl.add([&]() { mNetSignal->registerBoardNetSegment(*this); });
      }
      if (netsignal) {
        netsignal->registerBoardNetSegment(*this);  // can throw
        sgl.add([&]() { netsignal->unregisterBoardNetSegment(*this); });
      }
      sgl.dismiss();
    }
    mNetSignal = netsignal;
  }
}

/*******************************************************************************
 *  NetPoint+NetLine Methods
 ******************************************************************************/

void BI_NetSegment::addElements(const QList<BI_Pad*>& pads,
                                const QList<BI_Via*>& vias,
                                const QList<BI_NetPoint*>& netpoints,
                                const QList<BI_NetLine*>& netlines) {
  ScopeGuardList sgl(pads.count() + vias.count() + netpoints.count() +
                     netlines.count());
  foreach (BI_Pad* pad, pads) {
    // NOLINTNEXTLINE
    if ((mPads.values().contains(pad)) || (pad->getNetSegment() != this)) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (mPads.contains(pad->getUuid())) {
      throw RuntimeError(__FILE__, __LINE__,
                         QString("There is already a pad with the UUID \"%1\"!")
                             .arg(pad->getUuid().toStr()));
    }
    if (isAddedToBoard()) {
      pad->addToBoard();  // can throw
    }
    mPads.insert(pad->getUuid(), pad);
    sgl.add([this, pad]() {
      if (isAddedToBoard()) {
        pad->removeFromBoard();
      }
      mPads.remove(pad->getUuid());
    });
  }
  foreach (BI_Via* via, vias) {
    // NOLINTNEXTLINE
    if ((mVias.values().contains(via)) || (&via->getNetSegment() != this)) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (mVias.contains(via->getUuid())) {
      throw RuntimeError(__FILE__, __LINE__,
                         QString("There is already a via with the UUID \"%1\"!")
                             .arg(via->getUuid().toStr()));
    }
    if (isAddedToBoard()) {
      via->addToBoard();  // can throw
    }
    mVias.insert(via->getUuid(), via);
    sgl.add([this, via]() {
      if (isAddedToBoard()) {
        via->removeFromBoard();
      }
      mVias.remove(via->getUuid());
    });
  }
  foreach (BI_NetPoint* netpoint, netpoints) {
    // NOLINTNEXTLINE
    if ((mNetPoints.values().contains(netpoint)) ||
        (&netpoint->getNetSegment() != this)) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (mNetPoints.contains(netpoint->getUuid())) {
      throw RuntimeError(
          __FILE__, __LINE__,
          QString("There is already a netpoint with the UUID \"%1\"!")
              .arg(netpoint->getUuid().toStr()));
    }
    if (isAddedToBoard()) {
      netpoint->addToBoard();  // can throw
    }
    mNetPoints.insert(netpoint->getUuid(), netpoint);
    sgl.add([this, netpoint]() {
      if (isAddedToBoard()) {
        netpoint->removeFromBoard();
      }
      mNetPoints.remove(netpoint->getUuid());
    });
  }
  foreach (BI_NetLine* netline, netlines) {
    // NOLINTNEXTLINE
    if ((mNetLines.values().contains(netline)) ||
        (&netline->getNetSegment() != this)) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (mNetLines.contains(netline->getUuid())) {
      throw RuntimeError(
          __FILE__, __LINE__,
          QString("There is already a netline with the UUID \"%1\"!")
              .arg(netline->getUuid().toStr()));
    }
    if (isAddedToBoard()) {
      netline->addToBoard();  // can throw
    }
    mNetLines.insert(netline->getUuid(), netline);
    sgl.add([this, netline]() {
      if (isAddedToBoard()) {
        netline->removeFromBoard();
      }
      mNetLines.remove(netline->getUuid());
    });
  }

  if (!areAllNetPointsConnectedTogether()) {
    throw LogicError(
        __FILE__, __LINE__,
        QString("The netsegment with the UUID \"%1\" is not cohesive! If this "
                "error occurs after opening an existing project with a newer "
                "LibrePCB version, please contact us.")
            .arg(mUuid.toStr()));
  }

  sgl.dismiss();

  emit elementsAdded(pads, vias, netpoints, netlines);
}

void BI_NetSegment::removeElements(const QList<BI_Pad*>& pads,
                                   const QList<BI_Via*>& vias,
                                   const QList<BI_NetPoint*>& netpoints,
                                   const QList<BI_NetLine*>& netlines) {
  ScopeGuardList sgl(pads.count() + vias.count() + netpoints.count() +
                     netlines.count());
  foreach (BI_NetLine* netline, netlines) {
    if (mNetLines.value(netline->getUuid()) != netline) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (isAddedToBoard()) {
      netline->removeFromBoard();  // can throw
    }
    mNetLines.remove(netline->getUuid());
    sgl.add([this, netline]() {
      if (isAddedToBoard()) {
        netline->addToBoard();
      }
      mNetLines.insert(netline->getUuid(), netline);
    });
  }
  foreach (BI_NetPoint* netpoint, netpoints) {
    if (mNetPoints.value(netpoint->getUuid()) != netpoint) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (isAddedToBoard()) {
      netpoint->removeFromBoard();  // can throw
    }
    mNetPoints.remove(netpoint->getUuid());
    sgl.add([this, netpoint]() {
      if (isAddedToBoard()) {
        netpoint->addToBoard();
      }
      mNetPoints.insert(netpoint->getUuid(), netpoint);
    });
  }
  foreach (BI_Via* via, vias) {
    if (mVias.value(via->getUuid()) != via) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (isAddedToBoard()) {
      via->removeFromBoard();  // can throw
    }
    mVias.remove(via->getUuid());
    sgl.add([this, via]() {
      if (isAddedToBoard()) {
        via->addToBoard();
      }
      mVias.insert(via->getUuid(), via);
    });
  }
  foreach (BI_Pad* pad, pads) {
    if (mPads.value(pad->getUuid()) != pad) {
      throw LogicError(__FILE__, __LINE__);
    }
    if (isAddedToBoard()) {
      pad->removeFromBoard();  // can throw
    }
    mPads.remove(pad->getUuid());
    sgl.add([this, pad]() {
      if (isAddedToBoard()) {
        pad->addToBoard();
      }
      mPads.insert(pad->getUuid(), pad);
    });
  }

  if (!areAllNetPointsConnectedTogether()) {
    throw LogicError(
        __FILE__, __LINE__,
        QString("The netsegment with the UUID \"%1\" is not cohesive!")
            .arg(mUuid.toStr()));
  }

  sgl.dismiss();

  emit elementsRemoved(pads, vias, netpoints, netlines);
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

void BI_NetSegment::addToBoard() {
  if (isAddedToBoard()) {
    throw LogicError(__FILE__, __LINE__);
  }

  ScopeGuardList sgl(mPads.count() + mVias.count() + mNetPoints.count() +
                     mNetLines.count() + 1);
  if (mNetSignal) {
    mNetSignal->registerBoardNetSegment(*this);  // can throw
    sgl.add([&]() { mNetSignal->unregisterBoardNetSegment(*this); });
  }
  foreach (BI_Pad* pad, mPads) {
    pad->addToBoard();  // can throw
    sgl.add([pad]() { pad->removeFromBoard(); });
  }
  foreach (BI_Via* via, mVias) {
    via->addToBoard();  // can throw
    sgl.add([via]() { via->removeFromBoard(); });
  }
  foreach (BI_NetPoint* netpoint, mNetPoints) {
    netpoint->addToBoard();  // can throw
    sgl.add([netpoint]() { netpoint->removeFromBoard(); });
  }
  foreach (BI_NetLine* netline, mNetLines) {
    netline->addToBoard();  // can throw
    sgl.add([netline]() { netline->removeFromBoard(); });
  }

  BI_Base::addToBoard();
  sgl.dismiss();
}

void BI_NetSegment::removeFromBoard() {
  if ((!isAddedToBoard())) {
    throw LogicError(__FILE__, __LINE__);
  }

  ScopeGuardList sgl(mPads.count() + mVias.count() + mNetPoints.count() +
                     mNetLines.count() + 1);
  foreach (BI_NetLine* netline, mNetLines) {
    netline->removeFromBoard();  // can throw
    sgl.add([netline]() { netline->addToBoard(); });
  }
  foreach (BI_NetPoint* netpoint, mNetPoints) {
    netpoint->removeFromBoard();  // can throw
    sgl.add([netpoint]() { netpoint->addToBoard(); });
  }
  foreach (BI_Via* via, mVias) {
    via->removeFromBoard();  // can throw
    sgl.add([via]() { via->addToBoard(); });
  }
  foreach (BI_Pad* pad, mPads) {
    pad->removeFromBoard();  // can throw
    sgl.add([pad]() { pad->addToBoard(); });
  }
  if (mNetSignal) {
    mNetSignal->unregisterBoardNetSegment(*this);  // can throw
    sgl.add([&]() { mNetSignal->registerBoardNetSegment(*this); });
  }

  BI_Base::removeFromBoard();
  sgl.dismiss();
}

void BI_NetSegment::serialize(SExpression& root) const {
  if (!checkAttributesValidity()) throw LogicError(__FILE__, __LINE__);

  root.appendChild(mUuid);
  root.ensureLineBreak();
  root.appendChild("net",
                   mNetSignal ? mNetSignal->getUuid() : std::optional<Uuid>());
  root.ensureLineBreak();
  for (const BI_Pad* obj : mPads) {
    root.ensureLineBreak();
    obj->getProperties().serialize(root.appendList("pad"));
  }
  root.ensureLineBreak();
  for (const BI_Via* obj : mVias) {
    root.ensureLineBreak();
    obj->getVia().serialize(root.appendList("via"));
  }
  root.ensureLineBreak();
  for (const BI_NetPoint* obj : mNetPoints) {
    root.ensureLineBreak();
    obj->getJunction().serialize(root.appendList("junction"));
  }
  root.ensureLineBreak();
  for (const BI_NetLine* obj : mNetLines) {
    root.ensureLineBreak();
    obj->getTrace().serialize(root.appendList("trace"));
  }
  root.ensureLineBreak();
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

bool BI_NetSegment::checkAttributesValidity() const noexcept {
  if (!areAllNetPointsConnectedTogether()) return false;
  return true;
}

bool BI_NetSegment::areAllNetPointsConnectedTogether() const noexcept {
  const BI_NetLineAnchor* p = nullptr;
  if (mPads.count() > 0) {
    p = mPads.first();
  } else if (mVias.count() > 0) {
    p = mVias.first();
  } else if (mNetPoints.count() > 0) {
    p = mNetPoints.first();
  } else if (mNetLines.count() > 0) {
    p = &mNetLines.first()->getP1();
  } else {
    return true;  // Empty net segment is considered as valid.
  }
  Q_ASSERT(p);
  QSet<const BI_Via*> vias;
  QSet<const BI_NetPoint*> points;
  QSet<const BI_NetLine*> lines;
  QSet<const BI_Pad*> pads;
  int boardPads = 0;
  findAllConnectedNetPoints(*p, vias, pads, points, lines, boardPads);
  return (boardPads == mPads.count()) && (vias.count() == mVias.count()) &&
      (points.count() == mNetPoints.count()) &&
      (lines.count() == mNetLines.count());
}

void BI_NetSegment::findAllConnectedNetPoints(const BI_NetLineAnchor& p,
                                              QSet<const BI_Via*>& vias,
                                              QSet<const BI_Pad*>& pads,
                                              QSet<const BI_NetPoint*>& points,
                                              QSet<const BI_NetLine*>& lines,
                                              int& boardPads) const noexcept {
  if (const BI_Via* via = dynamic_cast<const BI_Via*>(&p)) {
    if (vias.contains(via)) return;
    vias.insert(via);
    foreach (const BI_NetLine* netline, mNetLines) {
      if (&netline->getP1() == via) {
        findAllConnectedNetPoints(netline->getP2(), vias, pads, points, lines,
                                  boardPads);
      }
      if (&netline->getP2() == via) {
        findAllConnectedNetPoints(netline->getP1(), vias, pads, points, lines,
                                  boardPads);
      }
      if ((&netline->getP1() == via) || (&netline->getP2() == via)) {
        lines.insert(netline);
      }
    }
  } else if (const BI_Pad* pad = dynamic_cast<const BI_Pad*>(&p)) {
    if (pads.contains(pad)) return;
    pads.insert(pad);
    if (pad->getNetSegment()) {
      Q_ASSERT(pad->getNetSegment() == this);
      ++boardPads;
    }
    foreach (const BI_NetLine* netline, mNetLines) {
      if (&netline->getP1() == pad) {
        findAllConnectedNetPoints(netline->getP2(), vias, pads, points, lines,
                                  boardPads);
      }
      if (&netline->getP2() == pad) {
        findAllConnectedNetPoints(netline->getP1(), vias, pads, points, lines,
                                  boardPads);
      }
      if ((&netline->getP1() == pad) || (&netline->getP2() == pad)) {
        lines.insert(netline);
      }
    }
  } else if (const BI_NetPoint* np = dynamic_cast<const BI_NetPoint*>(&p)) {
    if (points.contains(np)) return;
    points.insert(np);
    foreach (const BI_NetLine* netline, mNetLines) {
      if (&netline->getP1() == np) {
        findAllConnectedNetPoints(netline->getP2(), vias, pads, points, lines,
                                  boardPads);
      }
      if (&netline->getP2() == np) {
        findAllConnectedNetPoints(netline->getP1(), vias, pads, points, lines,
                                  boardPads);
      }
      if ((&netline->getP1() == np) || (&netline->getP2() == np)) {
        lines.insert(netline);
      }
    }
  } else {
    Q_ASSERT(false);
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb
