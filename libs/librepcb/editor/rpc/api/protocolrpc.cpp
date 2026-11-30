/*
 * LibrePCB - Professional EDA for everyone!
 * Copyright (C) 2013 LibrePCB Developers, see AUTHORS.md for contributors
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
#include "protocolrpc.h"

#include "../../guiapplication.h"
#include "../../notification.h"
#include "../../notificationsmodel.h"
#include "../rpcnotification.h"
#include "../rpcrequest.h"
#include "rpcerrors.h"
#include "rpchelpers.h"

#include <librepcb/core/application.h>
#include <librepcb/core/types/uuid.h>
#include <librepcb/rust-core/ffi.h>

#include <QRegularExpression>
#include <QSettings>
#include <QtCore>

#include <algorithm>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {

using namespace rpc;

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

/// The range of protocol versions supported by this server (see the
/// negotiation rules in the RPC server documentation). The highest
/// supported version is generated from the API specification; the lowest
/// one is a server decision, specified manually (raising it drops
/// support for older versions). Every version N is a cumulative superset
/// of all versions < N.
static constexpr int MIN_PROTOCOL = 1;
static constexpr int MAX_PROTOCOL = PROTOCOL_VERSION;

/// The nonce of each connection, generated in `initialize` and consumed in
/// `authenticate`. Connections which never authenticate leak an entry,
/// which is acceptable (they are bounded by the connection counter).
static QHash<uint32_t, QString>& getConnectionNonces() noexcept {
  static QHash<uint32_t, QString> sNonces;
  return sNonces;
}

/// The public keys of external clients which the user has confirmed, as
/// 64 hex characters each (persisted per user & machine; the keys are
/// public, so no secret is stored).
static QStringList getKnownClientKeys() noexcept {
  return QSettings().value("rpc/known_clients").toStringList();
}

static void addKnownClientKey(const QString& pubkey) noexcept {
  QStringList keys = getKnownClientKeys();
  keys.append(pubkey);
  QSettings().setValue("rpc/known_clients", keys);
}

/// Verify an Ed25519 signature (hex encoded) over the given message.
static bool verifySignature(const QString& pubkeyHex,
                            const QString& signatureHex,
                            const QByteArray& message) noexcept {
  static const QRegularExpression sHex64("^[0-9a-fA-F]{64}$");
  static const QRegularExpression sHex128("^[0-9a-fA-F]{128}$");
  if ((!sHex64.match(pubkeyHex).hasMatch()) ||
      (!sHex128.match(signatureHex).hasMatch())) {
    return false;
  }
  const QByteArray pubkey = QByteArray::fromHex(pubkeyHex.toLatin1());
  const QByteArray signature = QByteArray::fromHex(signatureHex.toLatin1());
  return rs::ffi_ed25519_verify(
      reinterpret_cast<const uint8_t*>(pubkey.constData()),
      reinterpret_cast<const uint8_t*>(message.constData()),
      static_cast<std::size_t>(message.size()),
      reinterpret_cast<const uint8_t*>(signature.constData()));
}

/// Compute an instance proof: The HMAC-SHA256 (lowercase hex) over the given
/// nonce, keyed with the instance secret. The prefix separates the proofs
/// of the client and the server (so neither can be reflected).
static QString computeProof(GuiApplication& app, const QString& prefix,
                            const QString& nonce) noexcept {
  return QString::fromLatin1(
      QMessageAuthenticationCode::hash((prefix % nonce).toUtf8(),
                                       app.getInstanceSecret(),
                                       QCryptographicHash::Sha256)
          .toHex());
}

/// Verify the instance proof of a client in constant time.
static bool verifyClientProof(GuiApplication& app, const QString& proof,
                              const QString& nonce) noexcept {
  const QByteArray expected =
      computeProof(app, "librepcb-client:", nonce).toLatin1();
  const QByteArray actual = proof.toLatin1();
  if (actual.size() != expected.size()) {
    return false;
  }
  char diff = 0;
  for (int i = 0; i < expected.size(); ++i) {
    diff |= expected.at(i) ^ actual.at(i);
  }
  return diff == 0;
}

/// Reply to an authenticated `authenticate` request.
static void sendAuthenticated(GuiApplication& app, RpcRequest& request,
                              const QString& serverProof) noexcept {
  QVariantMap result = {
      {"server", "librepcb"},
      {"version", Application::getVersion()},
      {"session", app.getInstanceId().toStr()},
  };
  if (!serverProof.isEmpty()) {
    result.insert("proof", serverProof);
  }
  request.send(result);
}

/*******************************************************************************
 *  Command Handlers
 ******************************************************************************/

void ProtocolRpc::initialize(GuiApplication& app, RpcObjectRegistry& registry,
                             RpcRequest& request) {
  Q_UNUSED(app);
  Q_UNUSED(registry);

  // Parse and negotiate the protocol version. The server never rejects on
  // version grounds: Whatever the client offers, the connection speaks
  // the negotiated version from the response. If the offer is below the
  // oldest version still supported, the response carries that oldest
  // version, and it is up to the client to detect that it cannot speak
  // it and to close the connection.
  const qint64 clientProtocol = getArg<qint64>(request, "protocol");
  if (clientProtocol < 0) {
    throw RpcInvalidArgs(QString("Invalid value '%1' for argument "
                                 "'protocol' (expected a non-negative "
                                 "integer).")
                             .arg(clientProtocol));
  }
  const int negotiated = static_cast<int>(
      std::clamp(clientProtocol, static_cast<qint64>(MIN_PROTOCOL),
                 static_cast<qint64>(MAX_PROTOCOL)));
  qInfo().noquote() << "RPC connection (protocol" << clientProtocol << "->"
                    << negotiated << ").";

  // Issue the nonce for this connection, consumed by `authenticate`.
  const QString nonce = Uuid::createRandom().toStr();
  getConnectionNonces().insert(request.getConnId(), nonce);

  request.send({
      {"protocol", negotiated},
      {"nonce", nonce},
  });
}

void ProtocolRpc::authenticate(GuiApplication& app, RpcObjectRegistry& registry,
                               RpcRequest& request) {
  Q_UNUSED(registry);

  const QString clientName =
      getArg<QString>(request, "name").simplified().left(32);
  const auto clientNonce = getOptionalArg<QString>(request, "nonce");
  const auto proof = getOptionalArg<QString>(request, "proof");
  const auto pubkey = getOptionalArg<QString>(request, "pubkey");
  const auto signature = getOptionalArg<QString>(request, "signature");
  const auto token = getOptionalArg<QString>(request, "token");

  // Consume the nonce issued by `initialize` (rejects connections which
  // did not handshake first).
  const QString nonce = getConnectionNonces().take(request.getConnId());
  if (nonce.isEmpty()) {
    throw RpcAccessDenied("The connection was not initialized.");
  }

  // The client nonce must contain enough randomness, since the server
  // proves its identity by the proof over it.
  if (clientNonce &&
      ((clientNonce->size() < 32) || (clientNonce->size() > 256))) {
    throw RpcInvalidArgs(
        "The argument 'nonce' must have 32 to 256 characters.");
  }

  if (token) {
    // TODO: The spawned-process token mechanism is not implemented yet
    // (no tokens are issued), so any token is rejected.
    throw RpcAccessDenied("Invalid token.");
  }

  if (pubkey && signature) {
    // An external client must prove that it has read the instance file
    // (i.e. it is a process of the same user) *before* anything else
    // happens. Especially other users must not be able to trigger the
    // interactive confirmation, and the server proof is only revealed to
    // clients knowing the secret anyway.
    if ((!proof) || (!verifyClientProof(app, *proof, nonce))) {
      throw RpcAccessDenied("Invalid proof.");
    }
    // The client proves possession of an Ed25519 private key.
    if (!verifySignature(*pubkey, *signature, nonce.toUtf8())) {
      throw RpcAccessDenied("Invalid signature.");
    }
    const QString serverProof = clientNonce
        ? computeProof(app, "librepcb-server:", *clientNonce)
        : QString();
    if (getKnownClientKeys().contains(*pubkey)) {
      // The user confirmed this key before: Authenticate silently.
      qInfo() << "RPC client" << clientName << "authenticated (known key).";
      sendAuthenticated(app, request, serverProof);
      return;
    }
    // Unknown key: Ask the user whether to accept the connection. If the
    // user accepts it, the key is remembered for future connections.
    auto notification = std::make_shared<Notification>(
        ui::NotificationType::Warning, tr("RPC Connection Request"),
        tr("An external application, which identifies itself as '%1', wants "
           "to connect through the RPC interface to this process for the "
           "first time. Only accept this if you trust that application and "
           "the request was triggered by yourself.")
            .arg(clientName),
        tr("Accept Connection"), QString(), true);
    QObject::connect(notification.get(), &Notification::buttonClicked, &request,
                     [&app, pubkey = *pubkey, clientName, &request]() {
                       addKnownClientKey(pubkey);
                       qInfo() << "RPC client" << clientName
                               << "authenticated (key confirmed).";
                       // The proof was already sent in the notification.
                       sendAuthenticated(app, request, QString());
                     });
    QObject::connect(notification.get(), &Notification::destroyed, &request,
                     [&request]() { request.send(RpcAccessDenied()); });
    QObject::connect(&request, &RpcRequest::cancelled, notification.get(),
                     [&request]() { request.send(RpcCancelled()); });
    QObject::connect(&request, &RpcRequest::destroyed, notification.get(),
                     &Notification::dismiss);
    app.getNotifications().push(notification);
    request.makeAsync(*qApp);
    // Send the server proof right now, so the client can verify the server
    // before it trusts this notification or any later (error) response.
    RpcNotification waiting;
    waiting.message("Waiting for user confirmation...");
    if (!serverProof.isEmpty()) {
      waiting.result({{"proof", serverProof}});
    }
    request.send(waiting);
    return;
  }

  throw RpcInvalidArgs(
      "Either 'pubkey'+'signature' or 'token' must be "
      "provided.");
}

void ProtocolRpc::ping(GuiApplication& app, RpcObjectRegistry& registry,
                       RpcRequest& request) {
  Q_UNUSED(app);
  Q_UNUSED(registry);
  request.send();
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb
