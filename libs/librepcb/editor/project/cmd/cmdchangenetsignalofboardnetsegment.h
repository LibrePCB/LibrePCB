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

#ifndef LIBREPCB_EDITOR_CMDCHANGENETSIGNALOFBOARDNETSEGMENT_H
#define LIBREPCB_EDITOR_CMDCHANGENETSIGNALOFBOARDNETSEGMENT_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../../undocommandgroup.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class BI_NetSegment;
class NetSignal;

namespace editor {

/*******************************************************************************
 *  Class CmdChangeNetSignalOfBoardNetSegment
 ******************************************************************************/

/**
 * @brief Change the net signal of a whole board net segment
 *
 * @note This is only allowed for net segments whose net signal is not enforced
 *       by the schematics, see
 *       ::librepcb::BI_NetSegment::containsFootprintPads().
 */
class CmdChangeNetSignalOfBoardNetSegment final : public UndoCommandGroup {
public:
  // Constructors / Destructor
  CmdChangeNetSignalOfBoardNetSegment() = delete;
  CmdChangeNetSignalOfBoardNetSegment(
      const CmdChangeNetSignalOfBoardNetSegment& other) = delete;
  CmdChangeNetSignalOfBoardNetSegment(BI_NetSegment& seg,
                                      NetSignal* newSig) noexcept;
  ~CmdChangeNetSignalOfBoardNetSegment() noexcept override;

private:
  /// @copydoc ::librepcb::editor::UndoCommand::performExecute()
  bool performExecute() override;

private:
  BI_NetSegment& mNetSegment;
  NetSignal* mNewNetSignal;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
