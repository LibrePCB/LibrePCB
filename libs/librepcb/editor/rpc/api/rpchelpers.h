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

#ifndef LIBREPCB_EDITOR_RPCHELPERS_H
#define LIBREPCB_EDITOR_RPCHELPERS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../rpccontext.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpctypes.h"

#include <QtCore>

#include <optional>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Argument Parsing
 ******************************************************************************/

/**
 * @brief Helper to read an argument of type T from an RPC request
 *
 * Specialized for every supported RPC argument type.
 */
template <typename T>
struct RpcArgTraits;

template <>
struct RpcArgTraits<uint32_t> {
  static constexpr const char* NAME = "uint";
  static std::optional<uint32_t> parse(const QVariant& v) noexcept;
};

template <>
struct RpcArgTraits<QString> {
  static constexpr const char* NAME = "string";
  static std::optional<QString> parse(const QVariant& v) noexcept;
};

/**
 * @brief Read an optional RPC request argument
 *
 * @param request   RPC request object.
 * @param argName   Argument name to read.
 * @return Argument value, or `std::nullopt` if not provided.
 * @throws ::librepcb::editor::rpc::RpcInvalidArgs if the argument is provided,
 *         but contains an invalid value.
 */
template <typename T>
std::optional<T> getOptionalArg(const RpcRequest& request,
                                const QString& argName) {
  const auto& args = request.getArgs();
  const auto it = args.constFind(argName);
  if (it == args.constEnd()) {
    return std::nullopt;
  }
  if (auto converted = RpcArgTraits<T>::parse(*it)) {
    return *converted;
  }
  if constexpr (std::is_enum_v<T>) {
    throw RpcInvalidArgs(
        QString("Unknown value '%1' for argument '%2' of enum %3. "
                "Supported values are [%4].")
            .arg(it->toString(), argName, RpcEnumTraits<T>::NAME,
                 RpcEnumTraits<T>::mapFromString().keys().join(", ")));
  } else {
    throw RpcInvalidArgs(
        QString("Invalid value '%1' for argument '%2' (expected %3).")
            .arg(it->toString(), argName, RpcArgTraits<T>::NAME));
  }
}

/**
 * @brief Read a required RPC request argument
 *
 * @param request   RPC request object.
 * @param argName   Argument name to read.
 * @return Argument value.
 * @throws ::librepcb::editor::rpc::RpcInvalidArgs if the argument is not
 *         provided or contains an invalid value.
 */
template <typename T>
T getArg(const RpcRequest& request, const QString& argName) {
  if (auto value = getOptionalArg<T>(request, argName)) {
    return *value;
  }
  throw RpcInvalidArgs(QString("Missing value for argument '%1' (expected %2).")
                           .arg(argName, RpcArgTraits<T>::NAME));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
