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

#ifndef LIBREPCB_CORE_APPLICATION_H
#define LIBREPCB_CORE_APPLICATION_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include <QtCore>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class FilePath;
class StrokeFont;
class StrokeFontPool;
class Version;

/*******************************************************************************
 *  Class Application
 ******************************************************************************/

/**
 * @brief Static functions to access some global application configuration
 */
class Application final {
public:
  // Constructors / Destructor
  Application() = delete;
  Application(const Application& other) = delete;
  ~Application() = delete;

  // Getters

  /**
   * @brief Get the application version
   *
   * @note This function is thread-safe.
   *
   * @return Version string (e.g. "0.2.0-unstable")
   */
  static QString getVersion() noexcept;

  /**
   * @brief Get the git revision of the sources used to build the application
   *
   * @note This function is thread-safe.
   *
   * @return Revision hash (might be empty)
   */
  static QString getGitRevision() noexcept;

  /**
   * @brief Get the commit datetime of the sources used to build the application
   *
   * @note This function is thread-safe.
   *
   * @return Date/time (might be invalid)
   */
  static QDateTime getGitCommitDate() noexcept;

  /**
   * @brief Get the author who has built the application
   *
   * @note This function is thread-safe.
   *
   * @return Author (e.g. "LibrePCB CI"; might be empty)
   */
  static QString getBuildAuthor() noexcept;

  /**
   * @brief Get the used file format version
   *
   * @note This function is thread-safe.
   *
   * @return File format version number
   */
  static const Version& getFileFormatVersion() noexcept;

  /**
   * @brief Check whether the used file format is stable
   *
   * @note This function is thread-safe.
   *
   * @retval true Stable
   * @retval false Unstable
   */
  static bool isFileFormatStable() noexcept;

  /**
   * @brief Build a copyable text with all the version numbers etc.
   *
   * Contains application version, dependency versions, host architecture,
   * runtime environment etc.
   *
   * @return Text intended to be formatted as monospace
   */
  static QString buildFullVersionDetails() noexcept;

  /**
   * @brief Get the path to the application's temporary directory
   *
   * This is the subdirectory `tmp` of the per-user application directory
   * (see #getInstancesDir() for its sibling). Typically returned paths:
   *
   * - Windows: `C:/Users/$USER/AppData/Local/Temp/LibrePCB/tmp`
   * - MacOS: Random, e.g.
   *   `/private/var/folders/g3/pffjr_y96bq06blnkf72x_hw0000gn/T/LibrePCB/tmp`
   * - Linux:
   *   - `$XDG_RUNTIME_DIR/LibrePCB/tmp` -> `/run/user/$USER/LibrePCB/tmp`
   *   - `$TMPDIR/runtime-$USER/LibrePCB/tmp`
   *   - `/tmp/runtime-$USER/LibrePCB/tmp`
   *
   * @note This function is thread-safe.
   *
   * @attention Do not use this to store any files in it!
   *            Use #getRandomTempPath() instead.
   *
   * @return Guaranteed valid file path to a librepcb-specific directory
   *         for the current user (i.e. this temp dir is neither shared
   *         between applications, not shared between users). However, the
   *         directory may not exist (yet).
   */
  static FilePath getTempDir() noexcept;

  /**
   * @brief Get a random temporary file path
   *
   * This will return a path inside the directory #getTempDir(),
   * which then can be used to create a temporary file or folder. The random
   * name follows the pattern `<UNIX_TIMESTAMP_MS>_<RANDOM_NUMBER>` as required
   * by ::librepcb::Application::cleanTemporaryDirectory() for the automatic
   * cleanup.
   *
   * @return The random filepath to a non-existent file or folder.
   */
  static FilePath getRandomTempPath() noexcept;

  /**
   * @brief Get the path to the directory containing the instance files
   *
   * Every running application instance announces itself with an instance
   * file in this directory, to be discovered by other processes of the
   * same user (e.g. RPC clients). Typically returned paths:
   *
   * - Windows: `C:/Users/$USER/AppData/Local/Temp/LibrePCB/instances`
   * - MacOS: Random, e.g.
   *   `/private/var/folders/g3/pffjr_y96bq06blnkf72x_hw0000gn/T/LibrePCB/instances`
   * - Linux (and other Unix systems):
   *   - `$XDG_RUNTIME_DIR/LibrePCB/instances`
   *   - `$TMPDIR/runtime-$USER/LibrePCB/instances`
   *   - `/tmp/runtime-$USER/LibrePCB/instances`
   * - Flatpak: `$XDG_RUNTIME_DIR/app/$FLATPAK_ID/LibrePCB/instances` (the
   *   only part of the runtime directory which is shared with the host)
   *
   * @note This function is thread-safe.
   *
   * @return Guaranteed valid file path to a directory which is neither
   *         shared between applications, nor shared between users.
   *         However, the directory may not exist (yet).
   */
  static FilePath getInstancesDir() noexcept;

  /**
   * @brief Get the path to the cache directory
   *
   * @note This function is thread-safe.
   *
   * @return Guaranteed valid file path
   *         (e.g. "/home/user/.cache/LibrePCB/LibrePCB/")
   */
  static FilePath getCacheDir() noexcept;

  /**
   * @brief Get the path to the resources directory
   *
   * @note This function is thread-safe.
   *
   * @param valid   If not `nullptr`, the validity of the runtime resources
   *                directory will be reported here (true = valid).
   *
   * @return Guaranteed valid file path (e.g. "/usr/share/librepcb/")
   */
  static const FilePath& getResourcesDir(bool* valid = nullptr) noexcept;

  /**
   * @brief Get all available translation locales
   *
   * @return Locales like "de_CH"
   */
  static QStringList getTranslationLocales() noexcept;

  /**
   * @brief Get the default sans serif font
   *
   * Font to be used e.g. in schematics.
   *
   * @warning This function is not thread-safe!
   *
   * @return Reference to font object
   */
  static const QFont& getDefaultSansSerifFont() noexcept;

  /**
   * @brief Get the default monospace font
   *
   * Font to be used e.g. in schematics.
   *
   * @warning This function is not thread-safe!
   *
   * @return Reference to font object
   */
  static const QFont& getDefaultMonospaceFont() noexcept;

  /**
   * @brief Get all globally available stroke fonts
   *
   * @note This function is thread-safe.
   *
   * @return Reference to stroke font pool
   */
  static const StrokeFontPool& getStrokeFonts() noexcept;

  /**
   * @brief Get the default stroke font
   *
   * @note This function is thread-safe.
   *
   * @return Reference to stroke font
   */
  static const StrokeFont& getDefaultStrokeFont() noexcept;

  /**
   * @brief Get the name of the default stroke font
   *
   * @note This function is thread-safe.
   *
   * @return Name of the default stroke font
   */
  static QString getDefaultStrokeFontName() noexcept;

  // General Methods

  /**
   * @brief Load all bundled fonts to make them available in the application
   *
   * To be called once at application startup.
   */
  static void loadBundledFonts() noexcept;

  /**
   * @brief Install all translators for a given locale
   *
   * @param locale    Locale to use for translated strings.
   */
  static void setTranslationLocale(const QLocale& locale) noexcept;

  /**
   * @brief Clean up old files & folders in the temporary directory
   *
   * To be called from time to time (e.g. once on application startup) to
   * keep the temporary directory clean, i.e. avoid filling the disk with
   * data no longer used.
   *
   * @note This function is safe to be called from a thread.
   */
  static void cleanTemporaryDirectory() noexcept;

  // Operator Overloadings
  Application& operator=(const Application& rhs) = delete;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb

#endif
