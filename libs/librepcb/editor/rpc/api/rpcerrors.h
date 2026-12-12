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

// GENERATED FILE! DO NOT MODIFY!
// Run `uv run rpc/gen.py` to re-generate.

#ifndef LIBREPCB_EDITOR_RPCERRORS_H
#define LIBREPCB_EDITOR_RPCERRORS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../rpcerror.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/**
 * @brief The error codes of the RPC API (see the API specification)
 *
 * Keep in sync with the Rust enum in `rpc_api.rs` (both are generated
 * from the same specification).
 */
enum class RpcErrorCode : uint32_t {
  InvalidMessage = 10,
  MessageTooLarge = 11,
  InvalidRequest = 20,
  Unauthenticated = 30,
  MethodNotFound = 31,
  AccessDenied = 33,
  InternalError = 39,
  InvalidArgs = 40,
  InvalidHandle = 41,
  UnexpectedState = 50,
  Cancelled = 99,
  CommandFailed = 100,
};

/*******************************************************************************
 *  Error Classes
 ******************************************************************************/

// clang-format off

/**
 * @brief The received message could not be decoded (invalid MessagePack or a
 *        truncated value), so the stream framing is broken and the connection
 *        is closed without a response.
 */
class RpcInvalidMessage final : public RpcError {
public:
  RpcInvalidMessage(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::InvalidMessage, detail, properties) {}
};

/**
 * @brief The received message exceeded the maximum size of 32 MiB, so the
 *        connection is closed without a response.
 */
class RpcMessageTooLarge final : public RpcError {
public:
  RpcMessageTooLarge(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::MessageTooLarge, detail, properties) {}
};

/**
 * @brief The request doesn't conform to the message envelope.
 */
class RpcInvalidRequest final : public RpcError {
public:
  RpcInvalidRequest(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::InvalidRequest, detail, properties) {}
};

/**
 * @brief A request other than `initialize` or `authenticate` was sent on a
 *        connection which is not authenticated yet.
 */
class RpcUnauthenticated final : public RpcError {
public:
  RpcUnauthenticated(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::Unauthenticated, detail, properties) {}
};

/**
 * @brief The method was not found, e.g. because it was added in a newer
 *        application version than the running one, or the method has been
 *        removed from the application and is no longer available.
 */
class RpcMethodNotFound final : public RpcError {
public:
  RpcMethodNotFound(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::MethodNotFound, detail, properties) {}
};

/**
 * @brief The authentication failed (e.g. because the provided proof or token
 *        was invalid, or the connection request was denied by the user), or the
 *        client lacks a permission for the requested operation (not granted to
 *        the client, or denied by the user). In the latter case, the error has
 *        the additional properties `scope` (the missing permission, e.g.
 *        "project:write") and `path` (the affected project or library, relative
 *        to the workspace if located in it; "*" for the whole scope). Do not
 *        retry the operation without asking the user to grant the permission.
 */
class RpcAccessDenied final : public RpcError {
public:
  RpcAccessDenied(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::AccessDenied, detail, properties) {}
};

/**
 * @brief An unexpected internal error occurred, e.g. a command handler returned
 *        invalid data. This is a bug in LibrePCB, please open an issue on
 *        GitHub.
 */
class RpcInternalError final : public RpcError {
public:
  RpcInternalError(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::InternalError, detail, properties) {}
};

/**
 * @brief The method arguments are invalid, e.g. wrong value types, missing
 *        required arguments, invalid values, or unknown enum values.
 */
class RpcInvalidArgs final : public RpcError {
public:
  RpcInvalidArgs(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::InvalidArgs, detail, properties) {}
};

/**
 * @brief The provided object handle is invalid or has expired (e.g. object was
 *        deleted in the mean time). For example, this error is returned when
 *        accessing a project after it has been closed.
 */
class RpcInvalidHandle final : public RpcError {
public:
  RpcInvalidHandle(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::InvalidHandle, detail, properties) {}
};

/**
 * @brief The command is not valid for the current state of the application.
 *        Check which preconditions need to be met for executing this command.
 */
class RpcUnexpectedState final : public RpcError {
public:
  RpcUnexpectedState(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::UnexpectedState, detail, properties) {}
};

/**
 * @brief The request was cancelled by the client and the command stopped its
 *        work when it could. Note that if the work already completed, the
 *        normal result is sent instead (exactly one response per request).
 */
class RpcCancelled final : public RpcError {
public:
  RpcCancelled(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::Cancelled, detail, properties) {}
};

/**
 * @brief The command execution failed in an unspecified way, i.e. none of the
 *        specific error codes fit. The message contains details about the
 *        failure.
 */
class RpcCommandFailed final : public RpcError {
public:
  RpcCommandFailed(
      const QString& detail = QString(),
      const QVariantMap& properties = QVariantMap()) noexcept
    : RpcError(RpcErrorCode::CommandFailed, detail, properties) {}
};

// clang-format on

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif
