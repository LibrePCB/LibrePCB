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

#ifndef LIBREPCB_EDITOR_RPCNOTIFICATION_H
#define LIBREPCB_EDITOR_RPCNOTIFICATION_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <QtCore>

#include <algorithm>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {
namespace editor {

/*******************************************************************************
 *  Class RpcNotification
 ******************************************************************************/

/**
 * @brief The payload of a notification sent with
 *        ::librepcb::editor::RpcRequest::send(const RpcNotification&)
 *
 * A builder for the notification payload (see the protocol documentation):
 * The properties `progress`, `step`, `steps` and `message` carry state
 * (the latest value replaces the previous one on the client side), and
 * `result` carries a fragment of the method's result, which is merged into
 * the client's rolling result. Every instance is a fresh payload — create
 * a new one per notification, since result fragments must not be sent twice.
 */
class RpcNotification final {
public:
  // Constructors / Destructor
  RpcNotification() = default;
  RpcNotification(const RpcNotification& other) = default;

  // General Methods

  /**
   * @brief Set the progress in percent (0..100), transferred as an integer
   */
  RpcNotification& progress(int percent) noexcept {
    mPayload.insert("progress", QVariant(std::clamp(percent, 0, 100)));
    return *this;
  }

  /**
   * @brief Set the progress in percent (0..100), transferred as a float
   *
   * For fractional resolution. Clients handle both variants the same way.
   */
  RpcNotification& progress(float percent) noexcept {
    mPayload.insert("progress", QVariant(std::clamp(percent, 0.0f, 100.0f)));
    return *this;
  }

  /**
   * @brief Set the current step and the total number of steps
   *
   * Example if the command has 10 files to copy:
   * - Call with (0, 10) *before* copying the first file
   * - After the first file was copied, call with (1, 10)
   * - After all files were copied, call with (10, 10)
   */
  RpcNotification& step(int current, int total) noexcept {
    mPayload.insert("step", QVariant(current));
    mPayload.insert("steps", QVariant(total));
    return *this;
  }

  /**
   * @brief Set whether the request is currently blocked by a user interaction
   *
   * @param interactive   True while the request waits for the user (e.g.
   *                      for a confirmation), false when it continues.
   */
  RpcNotification& interactive(bool interactive) noexcept {
    mPayload.insert("interactive", QVariant(interactive));
    return *this;
  }

  /**
   * @brief Set a short, human-readable message line
   *
   * Examples:
   * - "Uploading project..."
   * - "Waiting for user confirmation..."
   */
  RpcNotification& message(const QString& message) noexcept {
    mPayload.insert("message", QVariant(message));
    return *this;
  }

  /**
   * @brief Add a fragment of the method's result
   *
   * The layout of the fragment shall match the documented result of the
   * method (any subset of members), and it shall only contain data which
   * was not delivered yet — the client merges it into its rolling result.
   */
  RpcNotification& result(const QVariantMap& fragment) noexcept {
    mPayload.insert("result", QVariant(fragment));
    return *this;
  }

  /**
   * @brief Get the payload, as sent by
   *        ::librepcb::editor::RpcRequest::send(const RpcNotification&)
   */
  QVariant toVariant() const noexcept { return QVariant(mPayload); }

  // Operator Overloadings
  RpcNotification& operator=(const RpcNotification& rhs) = delete;

private:  // Data
  QVariantMap mPayload;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace editor
}  // namespace librepcb

#endif
