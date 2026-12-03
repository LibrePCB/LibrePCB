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

#ifndef LIBREPCB_EDITOR_RPCERROR_H
#define LIBREPCB_EDITOR_RPCERROR_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <QtCore>

#include <exception>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {
enum class RpcErrorCode : uint32_t;  // Defined in api/rpcerrors.h (generated).
}  // namespace rpc

/*******************************************************************************
 *  Class RpcError
 ******************************************************************************/

/**
 * @brief The base class of all RPC error types
 *
 * RPC command implementations throw an instance of one of the error classes
 * (generated in rpcerrors.h) to reply an error; ::librepcb::editor::RpcServer
 * catches it and sends the response accordingly.
 *
 * @attention RPC exceptions shall only be used in RPC command handlers!
 *            Those errors are not safe to be thrown outside of the
 *            ::librepcb::editor::RpcServer::handleRequest() call stack,
 *            since those exceptions do not inherit from ::librepcb::Exception
 *            and would therefore not be caught anywhere else in the
 *            application, causing app termination. Inheritance is here not
 *            desired by intention, since it would cause annoying logging
 *            messages for each failed RPC command.
 */
class RpcError : public std::exception {
public:
  // Constructors / Destructor
  RpcError() = delete;
  RpcError(const RpcError& other) = default;
  RpcError& operator=(const RpcError& rhs) = delete;

  // Getters
  rpc::RpcErrorCode getCode() const noexcept { return mCode; }
  const QString& getDetail() const noexcept { return mDetail; }
  const QVariantMap& getProperties() const noexcept { return mProperties; }
  QVariantMap toVariant() const noexcept {
    QVariantMap result = mProperties;
    result.insert("message", mDetail);
    return result;
  }

protected:
  RpcError(rpc::RpcErrorCode code, const QString& detail = QString(),
           const QVariantMap& properties = QVariantMap()) noexcept
    : mCode(code), mDetail(detail), mProperties(properties) {}

private:  // Data
  const rpc::RpcErrorCode mCode;
  const QString mDetail;
  const QVariantMap mProperties;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
