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
#include "rpchelpers.h"

#include <QtCore>

#include <utility>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Local Functions
 ******************************************************************************/

template <typename T>
static std::optional<T> getInt(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::LongLong) {
    const int64_t val = v.toLongLong();
    return std::in_range<T>(val) ? std::make_optional(static_cast<T>(val))
                                 : std::nullopt;
  } else if (v.userType() == QMetaType::ULongLong) {
    const uint64_t val = v.toULongLong();
    return std::in_range<T>(val) ? std::make_optional(static_cast<T>(val))
                                 : std::nullopt;
  }
  return std::nullopt;
}

static std::optional<QString> getString(const QVariant& v) noexcept {
  if (v.userType() == QMetaType::QString) return v.toString();
  return std::nullopt;
}

/*******************************************************************************
 *  Argument Parsing
 ******************************************************************************/

std::optional<uint32_t> RpcArgTraits<uint32_t>::parse(
    const QVariant& v) noexcept {
  return getInt<uint32_t>(v);
}

std::optional<QString> RpcArgTraits<QString>::parse(
    const QVariant& v) noexcept {
  return getString(v);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb
