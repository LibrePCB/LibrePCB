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

#ifndef LIBREPCB_CORE_WORKSPACESETTINGS_H
#define LIBREPCB_CORE_WORKSPACESETTINGS_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../exceptions.h"
#include "../types/enums.h"
#include "../types/lengthunit.h"
#include "../types/url.h"
#include "workspacesettingsitem_colorschemes.h"
#include "workspacesettingsitem_genericvalue.h"
#include "workspacesettingsitem_genericvaluelist.h"
#include "workspacesettingsitem_keyboardshortcuts.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class SExpression;
class Version;

/*******************************************************************************
 *  Class WorkspaceSettings
 ******************************************************************************/

/**
 * @brief Container for all workspace related settings
 *
 * The "settings.lp" file in a workspace is used to store workspace related
 * settings. This class is an interface to those settings. A
 * ::librepcb::WorkspaceSettings object is created in the
 * constructor of the ::librepcb::Workspace object.
 *
 * Each settings item is represented by an instance of a
 * ::librepcb::WorkspaceSettingsItem subclass.
 *
 * @see ::librepcb::WorkspaceSettingsItem
 */
class WorkspaceSettings final : public QObject {
  Q_OBJECT

public:
  // Types
  struct ApiEndpoint {
    Url url;
    bool useForLibraries = false;  ///< Can be set on 0..n endpoints
    bool useForPartsInfo = false;  ///< Can be set on 0..1 endpoints
    bool useForOrder = false;  ///< Can be set on 0..1 endpoints

    bool operator==(const ApiEndpoint& rhs) const noexcept = default;
  };
  /// An RPC client which the user has accepted, with its permissions
  struct RpcClient {
    QString key;  ///< Public key of the client (hex)
    QString name;  ///< Name of the client, as reported by itself
    bool permissionsOnDemand;  ///< Whether the client may request more
                               ///< permissions from the user
    /// Permission levels (e.g. "write") by scope (e.g. "project") and
    /// path ("*" for the whole scope, otherwise a relative or absolute
    /// directory path). Unknown scopes and levels are kept.
    QMap<QString, QMap<QString, QString>> permissions;

    bool operator==(const RpcClient& rhs) const noexcept = default;
  };

  // Constructors / Destructor
  WorkspaceSettings(const WorkspaceSettings& other) = delete;
  explicit WorkspaceSettings(QObject* parent = nullptr);
  ~WorkspaceSettings() noexcept override;

  /**
   * @brief Load settings from file
   *
   * @param node        S-Expression node of settings file.
   * @param fileFormat  File format of settings file.
   */
  void load(const SExpression& node, const Version& fileFormat);

  /**
   * @brief Reset all settings to their default value
   */
  void restoreDefaults() noexcept;

  /**
   * @brief Check if any of the settings has been edited
   *
   * @retval true   Settings have been modified.
   * @retval false  Settings not modified.
   *
   * @see ::librepcb::WorkspaceSettingsItem::isEdited()
   */
  bool isEdited() const noexcept;

  /**
   * @brief Serialize settings to ::librepcb::SExpression
   *
   * @return ::librepcb::SExpression node containing all settings.
   */
  std::unique_ptr<SExpression> serialize();

  /**
   * @brief Get the API endpoint which is configured for parts information
   *
   * @return Endpoint for parts information, or std::nullopt if none
   */
  std::optional<ApiEndpoint> getApiEndpointForPartsInfo() const noexcept;

  /**
   * @brief Get the API endpoint which is configured for ordering projects
   *
   * @return Endpoint for ordering projects, or std::nullopt if none
   */
  std::optional<ApiEndpoint> getApiEndpointForOrder() const noexcept;

  // Operator Overloadings
  WorkspaceSettings& operator=(const WorkspaceSettings& rhs) = delete;

private:  // Methods
  /**
   * @brief Get all ::librepcb::WorkspaceSettingsItem objects
   *
   * @return List of ::librepcb::WorkspaceSettingsItem objects
   */
  QList<WorkspaceSettingsItem*> getAllItems() const noexcept;

private:  // Data
  /**
   * @brief Settings nodes loaded by #load()
   *
   * This map is filled with all settings S-Expression nodes when loading the
   * settings from file. When modifying settings with the workspace settings
   * dialog, the nodes in this map are updated accordingly. When saving the
   * settings to file, these S-Expression nodes will be written to the file.
   *
   * - Key: Settings key, e.g. "use_opengl"
   * - Value: The corresponding serialization, e.g. "(use_opengl true)"
   *
   * Important:
   *
   *   - Keeping unknown settings is important to not loose them when opening
   *     a workspace after an application downgrade.
   *   - When restoring default settings, the corresponding (or all) entries
   *     are removed from this map (i.e. not written to file at all). This
   *     ensures that users will automatically profit from improved default
   *     values after an application upgrade unless they have manually changed
   *     them.
   *   - QMap is sorted by key, which will lead to sorted entries in the
   *     S-Expression file for a clean file format.
   */
  QMap<QString, SExpression> mFileContent;

  /**
   * @brief Whether #mFileContent needs to be upgraded or not
   */
  bool mUpgradeRequired;

public:
  // All settings item objects below. The order is not relevant for saving,
  // it should be ordered logically.
  //
  // Note: Generally we don't make member variables public, but in this case
  //       it would create a lot of boilerplate to wrap all objects with
  //       both const- and non-const methods, and it's totally safe to access
  //       them directly.

  /**
   * @brief UI theme ID
   *
   * Supported values:
   *  - "": Auto-detecting dark or light theme from system settings
   *  - Any value of ::librepcb::UiTheme::id from ::librepcb::UiTheme::all()
   *
   * Default: ""
   */
  WorkspaceSettingsItem_GenericValue<QString> uiTheme;

  /**
   * @brief The application's locale (e.g. "en_US")
   *
   * An empty string means that the system locale will be used.
   *
   * Default: ""
   */
  WorkspaceSettingsItem_GenericValue<QString> applicationLocale;

  /**
   * @brief The application's default length unit
   *
   * Default: millimeters
   */
  WorkspaceSettingsItem_GenericValue<LengthUnit> defaultLengthUnit;

  /**
   * @brief Project autosave interval [seconds] (0 = autosave disabled)
   *
   * Default: 600
   */
  WorkspaceSettingsItem_GenericValue<uint> projectAutosaveIntervalSeconds;

  /**
   * @brief Use OpenGL hardware acceleration
   *
   * Default: False
   */
  WorkspaceSettingsItem_GenericValue<bool> useOpenGl;

  /**
   * @brief Enable the RPC server for external tools (MCP, plugins, ...)
   *
   * If enabled, the application accepts JSON-RPC commands on a local TCP
   * socket, which allows external tools to control the running application.
   * See `dev/plans/rpc-server.md` for details.
   *
   * Default: False
   */
  WorkspaceSettingsItem_GenericValue<bool> enableRpcServer;

  /**
   * @brief RPC clients accepted by the user, with their permissions
   *
   * Only modified by the user (through the UI), never through the RPC
   * interface itself.
   */
  WorkspaceSettingsItem_GenericValueList<QList<RpcClient>, true> rpcClients;

  /**
   * @brief User name
   *
   * Used when creating new library elements or projects.
   *
   * Default: "" (but gets initialized when creating a new workspace)
   */
  WorkspaceSettingsItem_GenericValue<QString> userName;

  /**
   * @brief Preferred library locales (like "de_CH") in the right order
   *
   * The locale which should be used first is at index 0 of the list. If no
   * translation strings are found for all locales in this list, the fallback
   * locale "en_US" will be used automatically, so the list do not have to
   * contain "en_US". An empty list is also valid, then the fallback locale
   * "en_US" will be used.
   *
   * Default: []
   */
  WorkspaceSettingsItem_GenericValueList<QStringList> libraryLocaleOrder;

  /**
   * @brief Preferred library norms (like "DIN EN 81346") in the right order
   *
   * The norm which should be used first is at index 0 of the list.
   *
   * Default: []
   */
  WorkspaceSettingsItem_GenericValueList<QStringList> libraryNormOrder;

  /**
   * @brief The list of API endpoint URLs in the right order
   *
   * The endpoint with the highest priority is at index 0 of the list. In case
   * of version conflicts, the endpoint with the higher priority will be used.
   *
   * Default: ["https://api.librepcb.org"]
   */
  WorkspaceSettingsItem_GenericValueList<QList<ApiEndpoint>, true> apiEndpoints;

  /**
   * @brief Automatic update mode for libraries
   *
   * Default: ::librepcb::AutoUpdateMode::Install
   */
  WorkspaceSettingsItem_GenericValue<AutoUpdateMode> librariesAutoUpdateMode;

  /**
   * @brief Enable auto-fetch of live parts information (through #apiEndpoints)
   *
   * Default: True
   */
  WorkspaceSettingsItem_GenericValue<bool> autofetchLivePartInformation;

  /**
   * @brief Custom command(s) to be used for opening web URLs
   *
   * When opening an URL, the application will iterate through this list of
   * commands until a command was successful. If none was successful, the
   * system's default command will be used as fallback.
   *
   * Supported placeholders: `{{URL}}`
   *
   * Default: []
   */
  WorkspaceSettingsItem_GenericValueList<QStringList>
      externalWebBrowserCommands;

  /**
   * @brief Custom command(s) to be used for opening directories
   *
   * When opening a directory, the application will iterate through this list
   * of commands until a command was successful. If none was successful, the
   * system's default command will be used as fallback.
   *
   * Supported placeholders: `{{URL}}`, `{{FILEPATH}}`
   *
   * Default: []
   */
  WorkspaceSettingsItem_GenericValueList<QStringList>
      externalFileManagerCommands;

  /**
   * @brief Custom command(s) to be used for opening PDF files
   *
   * When opening a PDF file, the application will iterate through this list
   * of commands until a command was successful. If none was successful, the
   * system's default command will be used as fallback.
   *
   * Supported placeholders: `{{URL}}`, `{{FILEPATH}}`
   *
   * Default: []
   */
  WorkspaceSettingsItem_GenericValueList<QStringList> externalPdfReaderCommands;

  /**
   * @brief Keyboard shortcuts
   *
   * @note Expected to contain only the shortcuts explicitly set (overridden)
   *       by the user, not all available shortcuts. This way we are able to
   *       improve the default shortcuts with each new release without users
   *       staying at the old shortcuts.
   *
   * @see ::librepcb::WorkspaceSettingsItem_KeyboardShortcuts
   */
  WorkspaceSettingsItem_KeyboardShortcuts keyboardShortcuts;

  /**
   * @brief Schematic grid style
   *
   * Default: ::librepcb::GridStyle::Lines
   */
  WorkspaceSettingsItem_GenericValue<GridStyle> schematicGridStyle;

  /**
   * @brief Schematic grid style
   *
   * Default: ::librepcb::GridStyle::Lines
   */
  WorkspaceSettingsItem_GenericValue<GridStyle> boardGridStyle;

  /**
   * @brief Schematic color schemes
   *
   * @see ::librepcb::WorkspaceSettingsItem_ColorSchemes
   */
  WorkspaceSettingsItem_ColorSchemes schematicColorSchemes;

  /**
   * @brief Board 2D color schemes
   *
   * @see ::librepcb::WorkspaceSettingsItem_ColorSchemes
   */
  WorkspaceSettingsItem_ColorSchemes boardColorSchemes;

  /**
   * @brief 3D view color schemes
   *
   * @see ::librepcb::WorkspaceSettingsItem_ColorSchemes
   */
  WorkspaceSettingsItem_ColorSchemes view3dColorSchemes;

  /**
   * @brief Dismissed messages
   *
   * List of messages which the user dismissed with "do not show again". It's
   * just a generic list of strings, where each message is identified by some
   * locale-independent string. It's recommended to use UPPER_SNAKE_CASE
   * strings, For example: "WORKSPACE_V0.1_HAS_NO_LIBRARIES".
   *
   * Default: []
   */
  WorkspaceSettingsItem_GenericValueList<QSet<QString>> dismissedMessages;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb

#endif
