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

#ifndef LIBREPCB_EDITOR_RPCTYPES_H
#define LIBREPCB_EDITOR_RPCTYPES_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <type_traits>

#include <QtCore>

#include <optional>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace editor {
namespace rpc {

/*******************************************************************************
 *  Constants
 ******************************************************************************/

/**
 * @brief The highest wire protocol version this server implements
 *
 * See the format negotiation rules in the RPC server documentation. The
 * oldest still-supported version is a server decision and thus specified
 * manually, not generated.
 */
constexpr int PROTOCOL_VERSION = 1;

/*******************************************************************************
 *  Type Traits
 ******************************************************************************/

// Primary declaration of the per-enum conversion traits (the specializations
// below are generated).
template <typename T>
struct RpcEnumTraits;

/// Convert an enum value of the specification into its wire string.
template <typename T>
  requires std::is_enum_v<T>
QString toString(T value) noexcept {
  return RpcEnumTraits<T>::mapToString().value(value);
}

/// Convert a wire string into an enum value of the specification.
template <typename T>
  requires std::is_enum_v<T>
std::optional<T> fromString(const QString& str) noexcept {
  const auto& map = RpcEnumTraits<T>::mapFromString();
  const auto it = map.constFind(str);
  return (it != map.constEnd()) ? std::make_optional(*it) : std::nullopt;
}

/*******************************************************************************
 *  Enum Types
 ******************************************************************************/

/**
 * @brief The AttributeType enum (see the API specification)
 */
enum class AttributeType {
  String,
  Resistance,
  Capacitance,
  Inductance,
  Voltage,
  Current,
  Power,
  Frequency,
};

/**
 * @brief Conversion data for the AttributeType enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<AttributeType> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "AttributeType";

  /// The map from wire strings to enum values.
  static const QHash<QString, AttributeType>& mapFromString() noexcept {
    static const QHash<QString, AttributeType> sMap = {
        {"string", AttributeType::String},
        {"resistance", AttributeType::Resistance},
        {"capacitance", AttributeType::Capacitance},
        {"inductance", AttributeType::Inductance},
        {"voltage", AttributeType::Voltage},
        {"current", AttributeType::Current},
        {"power", AttributeType::Power},
        {"frequency", AttributeType::Frequency},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<AttributeType, QString>& mapToString() noexcept {
    static const QHash<AttributeType, QString> sMap = {
        {AttributeType::String, "string"},
        {AttributeType::Resistance, "resistance"},
        {AttributeType::Capacitance, "capacitance"},
        {AttributeType::Inductance, "inductance"},
        {AttributeType::Voltage, "voltage"},
        {AttributeType::Current, "current"},
        {AttributeType::Power, "power"},
        {AttributeType::Frequency, "frequency"},
    };
    return sMap;
  }
};

/**
 * @brief The LibraryElementType enum (see the API specification)
 */
enum class LibraryElementType {
  Library,
  ComponentCategory,
  PackageCategory,
  Symbol,
  Package,
  Component,
  Device,
  Organization,
};

/**
 * @brief Conversion data for the LibraryElementType enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<LibraryElementType> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "LibraryElementType";

  /// The map from wire strings to enum values.
  static const QHash<QString, LibraryElementType>& mapFromString() noexcept {
    static const QHash<QString, LibraryElementType> sMap = {
        {"library", LibraryElementType::Library},
        {"component_category", LibraryElementType::ComponentCategory},
        {"package_category", LibraryElementType::PackageCategory},
        {"symbol", LibraryElementType::Symbol},
        {"package", LibraryElementType::Package},
        {"component", LibraryElementType::Component},
        {"device", LibraryElementType::Device},
        {"organization", LibraryElementType::Organization},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<LibraryElementType, QString>& mapToString() noexcept {
    static const QHash<LibraryElementType, QString> sMap = {
        {LibraryElementType::Library, "library"},
        {LibraryElementType::ComponentCategory, "component_category"},
        {LibraryElementType::PackageCategory, "package_category"},
        {LibraryElementType::Symbol, "symbol"},
        {LibraryElementType::Package, "package"},
        {LibraryElementType::Component, "component"},
        {LibraryElementType::Device, "device"},
        {LibraryElementType::Organization, "organization"},
    };
    return sMap;
  }
};

/**
 * @brief The PackageAssemblyType enum (see the API specification)
 */
enum class PackageAssemblyType {
  None,
  Tht,
  Smt,
  Mixed,
  Other,
};

/**
 * @brief Conversion data for the PackageAssemblyType enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<PackageAssemblyType> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "PackageAssemblyType";

  /// The map from wire strings to enum values.
  static const QHash<QString, PackageAssemblyType>& mapFromString() noexcept {
    static const QHash<QString, PackageAssemblyType> sMap = {
        {"none", PackageAssemblyType::None},
        {"tht", PackageAssemblyType::Tht},
        {"smt", PackageAssemblyType::Smt},
        {"mixed", PackageAssemblyType::Mixed},
        {"other", PackageAssemblyType::Other},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<PackageAssemblyType, QString>& mapToString() noexcept {
    static const QHash<PackageAssemblyType, QString> sMap = {
        {PackageAssemblyType::None, "none"},
        {PackageAssemblyType::Tht, "tht"},
        {PackageAssemblyType::Smt, "smt"},
        {PackageAssemblyType::Mixed, "mixed"},
        {PackageAssemblyType::Other, "other"},
    };
    return sMap;
  }
};

/**
 * @brief The BackupRestoreMode enum (see the API specification)
 */
enum class BackupRestoreMode {
  Abort,
  Discard,
  Restore,
};

/**
 * @brief Conversion data for the BackupRestoreMode enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<BackupRestoreMode> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "BackupRestoreMode";

  /// The map from wire strings to enum values.
  static const QHash<QString, BackupRestoreMode>& mapFromString() noexcept {
    static const QHash<QString, BackupRestoreMode> sMap = {
        {"abort", BackupRestoreMode::Abort},
        {"discard", BackupRestoreMode::Discard},
        {"restore", BackupRestoreMode::Restore},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<BackupRestoreMode, QString>& mapToString() noexcept {
    static const QHash<BackupRestoreMode, QString> sMap = {
        {BackupRestoreMode::Abort, "abort"},
        {BackupRestoreMode::Discard, "discard"},
        {BackupRestoreMode::Restore, "restore"},
    };
    return sMap;
  }
};

/**
 * @brief The RuleCheckSeverity enum (see the API specification)
 */
enum class RuleCheckSeverity {
  Hint,
  Warning,
  Error,
};

/**
 * @brief Conversion data for the RuleCheckSeverity enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<RuleCheckSeverity> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "RuleCheckSeverity";

  /// The map from wire strings to enum values.
  static const QHash<QString, RuleCheckSeverity>& mapFromString() noexcept {
    static const QHash<QString, RuleCheckSeverity> sMap = {
        {"hint", RuleCheckSeverity::Hint},
        {"warning", RuleCheckSeverity::Warning},
        {"error", RuleCheckSeverity::Error},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<RuleCheckSeverity, QString>& mapToString() noexcept {
    static const QHash<RuleCheckSeverity, QString> sMap = {
        {RuleCheckSeverity::Hint, "hint"},
        {RuleCheckSeverity::Warning, "warning"},
        {RuleCheckSeverity::Error, "error"},
    };
    return sMap;
  }
};

/**
 * @brief The RpcScope enum (see the API specification)
 */
enum class RpcScope {
  Project,
  Library,
  RemoteLibrary,
};

/**
 * @brief Conversion data for the RpcScope enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<RpcScope> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "RpcScope";

  /// The map from wire strings to enum values.
  static const QHash<QString, RpcScope>& mapFromString() noexcept {
    static const QHash<QString, RpcScope> sMap = {
        {"project", RpcScope::Project},
        {"library", RpcScope::Library},
        {"remote_library", RpcScope::RemoteLibrary},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<RpcScope, QString>& mapToString() noexcept {
    static const QHash<RpcScope, QString> sMap = {
        {RpcScope::Project, "project"},
        {RpcScope::Library, "library"},
        {RpcScope::RemoteLibrary, "remote_library"},
    };
    return sMap;
  }
};

/**
 * @brief The RpcLevel enum (see the API specification)
 */
enum class RpcLevel {
  None,
  Read,
  Write,
  Admin,
};

/**
 * @brief Conversion data for the RpcLevel enum
 *
 * Used by the generic argument readers in rpchelpers.h.
 */
template <>
struct RpcEnumTraits<RpcLevel> {
  /// The enum name (used in error messages).
  static constexpr const char* NAME = "RpcLevel";

  /// The map from wire strings to enum values.
  static const QHash<QString, RpcLevel>& mapFromString() noexcept {
    static const QHash<QString, RpcLevel> sMap = {
        {"none", RpcLevel::None},
        {"read", RpcLevel::Read},
        {"write", RpcLevel::Write},
        {"admin", RpcLevel::Admin},
    };
    return sMap;
  }

  /// The map from enum values to wire strings.
  static const QHash<RpcLevel, QString>& mapToString() noexcept {
    static const QHash<RpcLevel, QString> sMap = {
        {RpcLevel::None, "none"},
        {RpcLevel::Read, "read"},
        {RpcLevel::Write, "write"},
        {RpcLevel::Admin, "admin"},
    };
    return sMap;
  }
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rpc
}  // namespace editor
}  // namespace librepcb

#endif