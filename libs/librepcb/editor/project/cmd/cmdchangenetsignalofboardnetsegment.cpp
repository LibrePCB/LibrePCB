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
#include "cmdchangenetsignalofboardnetsegment.h"

#include "cmdboardnetsegmentadd.h"
#include "cmdboardnetsegmentedit.h"
#include "cmdboardnetsegmentremove.h"

#include <librepcb/core/project/board/items/bi_netsegment.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

CmdChangeNetSignalOfBoardNetSegment::CmdChangeNetSignalOfBoardNetSegment(
    BI_NetSegment& seg, NetSignal* newSig) noexcept
  : UndoCommandGroup(tr("Change Net of Pads/Vias/Traces")),
    mNetSegment(seg),
    mNewNetSignal(newSig) {
}

CmdChangeNetSignalOfBoardNetSegment::
    ~CmdChangeNetSignalOfBoardNetSegment() noexcept {
}

/*******************************************************************************
 *  Inherited from UndoCommand
 ******************************************************************************/

bool CmdChangeNetSignalOfBoardNetSegment::performExecute() {
  if (mNewNetSignal == mNetSegment.getNetSignal()) {
    return false;  // The net signal is already correct.
  }

  // The net signal of a net segment can only be modified while the segment is
  // not added to the board.
  std::unique_ptr<CmdBoardNetSegmentEdit> cmd(
      new CmdBoardNetSegmentEdit(mNetSegment));
  cmd->setNetSignal(mNewNetSignal);
  appendChild(new CmdBoardNetSegmentRemove(mNetSegment));
  appendChild(cmd.release());
  appendChild(new CmdBoardNetSegmentAdd(mNetSegment));
  return UndoCommandGroup::performExecute();  // can throw
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
