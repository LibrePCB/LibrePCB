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

#ifndef LIBREPCB_CORE_INSTANCEFILE_H
#define LIBREPCB_CORE_INSTANCEFILE_H

/*******************************************************************************
 *  Includes
 ******************************************************************************/
#include "../utils/rusthandle.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace / Forward Declarations
 ******************************************************************************/
namespace librepcb {

class FilePath;

namespace rs {
struct InstanceFile;
}

/*******************************************************************************
 *  Class InstanceFile
 ******************************************************************************/

/**
 * @brief A file announcing a running process to other processes
 *
 * Creates the files `<name>` with the given content (e.g. `foo.json`) and
 * `<name>.lock` (e.g. `foo.json.lock`, locked as long as this object exists,
 * so other processes can detect stale files of crashed processes) in the given
 * directory. Both files are removed when this object is destroyed. Stale files
 * of other processes are removed when creating a new instance file.
 *
 * The directory is created with permissions 0700 and the files with
 * permissions 0600 (on Unix), so the content may contain secrets.
 *
 * @note This is just a wrapper around its Rust implementation, see
 *       `rust-core/src/instance_file.rs` for details.
 */
class InstanceFile final {
public:
  InstanceFile() = delete;
  InstanceFile(const InstanceFile& other) = delete;
  InstanceFile& operator=(const InstanceFile& rhs) = delete;

  /**
   * @brief Create the instance file
   *
   * @param dir       Directory to create the files in (created if needed).
   * @param name      Base name of the files, unique per process (e.g. a
   *                  random UUID).
   * @param content   Initial file content.
   *
   * @throws Exception on any error
   */
  InstanceFile(const FilePath& dir, const QString& name,
               const QByteArray& content);

  /**
   * @brief Destructor (removes the files)
   */
  ~InstanceFile() noexcept;

  /**
   * @brief Replace the file content atomically
   *
   * @param content   New file content.
   *
   * @throws Exception on any error
   */
  void update(const QByteArray& content);

private:
  RustHandle<rs::InstanceFile> mHandle;
};

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb

#endif
