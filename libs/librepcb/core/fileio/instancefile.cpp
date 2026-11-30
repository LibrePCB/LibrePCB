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
#include "instancefile.h"

#include "../exceptions.h"
#include "filepath.h"

#include <librepcb/rust-core/ffi.h>

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {

/*******************************************************************************
 *  Class InstanceFile
 ******************************************************************************/

static RustHandle<rs::InstanceFile> construct(const FilePath& dir,
                                              const QString& name,
                                              const QByteArray& content) {
  const QString path = dir.toStr();
  QString err;
  if (auto obj = rs::ffi_instance_file_new(&path, &name, &content, &err)) {
    return RustHandle<rs::InstanceFile>(*obj, &rs::ffi_instance_file_delete);
  } else {
    throw RuntimeError(__FILE__, __LINE__,
                       QString("Failed to create instance file in '%1': %2")
                           .arg(dir.toNative(), err));
  }
}

InstanceFile::InstanceFile(const FilePath& dir, const QString& name,
                           const QByteArray& content)
  : mHandle(construct(dir, name, content)) {
}

InstanceFile::~InstanceFile() noexcept {
}

void InstanceFile::update(const QByteArray& content) {
  QString err;
  if (!rs::ffi_instance_file_update(*mHandle, &content, &err)) {
    throw RuntimeError(__FILE__, __LINE__,
                       "Failed to update instance file: " % err);
  }
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb
