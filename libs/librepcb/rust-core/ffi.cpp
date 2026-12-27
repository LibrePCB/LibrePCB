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
#include "ffi.h"

#include <QtCore>

#include <cstring>
#include <iterator>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {
namespace rs {

/*******************************************************************************
 *  Helpers
 ******************************************************************************/

static const QByteArray* byteArrayData(const QVariant* obj) {
  if (obj->userType() == QMetaType::QByteArray) {
    return static_cast<const QByteArray*>(obj->data());
  } else {
    return nullptr;
  }
}

static QVariantList* listData(QVariant* obj) {
  if (obj->userType() == QMetaType::QVariantList) {
    return static_cast<QVariantList*>(obj->data());
  } else {
    return nullptr;
  }
}

static const QVariantList* listData(const QVariant* obj) {
  if (obj->userType() == QMetaType::QVariantList) {
    return static_cast<const QVariantList*>(obj->data());
  } else {
    return nullptr;
  }
}

static QVariantMap* mapData(QVariant* obj) {
  if (obj->userType() == QMetaType::QVariantMap) {
    return static_cast<QVariantMap*>(obj->data());
  } else {
    return nullptr;
  }
}

static const QVariantMap* mapData(const QVariant* obj) {
  if (obj->userType() == QMetaType::QVariantMap) {
    return static_cast<const QVariantMap*>(obj->data());
  } else {
    return nullptr;
  }
}

/*******************************************************************************
 *  Functions
 ******************************************************************************/

extern "C" std::size_t ffi_qbytearray_len(const QByteArray* obj) {
  return static_cast<std::size_t>(obj->size());
}

extern "C" const uint8_t* ffi_qbytearray_data(const QByteArray* obj) {
  return reinterpret_cast<const uint8_t*>(obj->data());
}

extern "C" uint8_t* ffi_qbytearray_data_mut(QByteArray* obj) {
  return reinterpret_cast<uint8_t*>(obj->data());
}

extern "C" void ffi_qbytearray_resize(QByteArray* obj, std::size_t len,
                                      uint8_t value) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
  obj->resize(len, value);
#else
  if (len > static_cast<std::size_t>(obj->size())) {
    obj->append(len - obj->size(), value);
  } else {
    obj->resize(len);
  }
#endif
}

extern "C" QString* ffi_qstring_new() {
  return new QString();
}

extern "C" void ffi_qstring_delete(QString* obj) {
  delete obj;
}

extern "C" std::size_t ffi_qstring_len(const QString* obj) {
  return static_cast<std::size_t>(obj->size());
}

extern "C" const uint16_t* ffi_qstring_utf16(const QString* obj) {
  return obj->utf16();
}

extern "C" void ffi_qstring_set(QString* obj, const char* s, std::size_t len) {
  *obj = QString::fromUtf8(s, len);
}

extern "C" QVariant* ffi_qvariant_new() {
  return new QVariant();  // An invalid QVariant represents nil.
}

extern "C" void ffi_qvariant_delete(QVariant* obj) {
  delete obj;
}

extern "C" int ffi_qvariant_type(const QVariant* obj) {
  return obj->userType();
}

extern "C" bool ffi_qvariant_get_bool(const QVariant* obj) {
  Q_ASSERT(obj && obj->userType() == QMetaType::Bool);
  return obj->toBool();
}

extern "C" int64_t ffi_qvariant_get_i64(const QVariant* obj) {
  return obj->toLongLong();
}

extern "C" uint64_t ffi_qvariant_get_u64(const QVariant* obj) {
  return obj->toULongLong();
}

extern "C" double ffi_qvariant_get_f64(const QVariant* obj) {
  return obj->toDouble();
}

extern "C" void ffi_qvariant_get_str(const QVariant* obj, QString* out) {
  *out = obj->toString();
}

extern "C" std::size_t ffi_qvariant_get_bytearray_len(const QVariant* obj) {
  Q_ASSERT(obj && obj->userType() == QMetaType::QByteArray);
  if (const auto* data = byteArrayData(obj)) {
    return static_cast<std::size_t>(data->size());
  } else {
    return 0;
  }
}

extern "C" void ffi_qvariant_get_bytearray_data(const QVariant* obj,
                                                uint8_t* out) {
  Q_ASSERT(obj && obj->userType() == QMetaType::QByteArray);
  if (const auto* data = byteArrayData(obj)) {
    std::memcpy(out, data->constData(), static_cast<std::size_t>(data->size()));
  }
}

extern "C" std::size_t ffi_qvariant_list_len(const QVariant* obj) {
  Q_ASSERT(obj && obj->userType() == QMetaType::QVariantList);
  if (const auto* list = listData(obj)) {
    return static_cast<std::size_t>(list->size());
  } else {
    return 0;
  }
}

extern "C" void ffi_qvariant_list_at(const QVariant* obj, std::size_t index,
                                     QVariant* out) {
  Q_ASSERT(obj && obj->userType() == QMetaType::QVariantList);
  if (const auto* list = listData(obj)) {
    *out = list->value(index);
  }
}

extern "C" std::size_t ffi_qvariant_map_len(const QVariant* obj) {
  Q_ASSERT(obj && obj->userType() == QMetaType::QVariantMap);
  if (const auto* map = mapData(obj)) {
    return static_cast<std::size_t>(map->size());
  } else {
    return 0;
  }
}

extern "C" void ffi_qvariant_map_at(const QVariant* obj, std::size_t index,
                                    QString* key, QVariant* out) {
  Q_ASSERT(obj && obj->userType() == QMetaType::QVariantMap);
  if (const auto* map = mapData(obj)) {
    Q_ASSERT(index < static_cast<std::size_t>(map->count()));
    if (index < static_cast<std::size_t>(map->count())) {
      auto it = map->constBegin();
      std::advance(it, static_cast<qsizetype>(index));
      *key = it.key();
      *out = it.value();
    }
  }
}

extern "C" void ffi_qvariant_set_nil(QVariant* obj) {
  *obj = QVariant();
}

extern "C" void ffi_qvariant_set_bool(QVariant* obj, bool value) {
  *obj = QVariant(value);
}

extern "C" void ffi_qvariant_set_i64(QVariant* obj, int64_t value) {
  *obj = QVariant(static_cast<qlonglong>(value));
}

extern "C" void ffi_qvariant_set_u64(QVariant* obj, uint64_t value) {
  *obj = QVariant::fromValue(static_cast<qulonglong>(value));
}

extern "C" void ffi_qvariant_set_f64(QVariant* obj, double value) {
  *obj = QVariant(value);
}

extern "C" void ffi_qvariant_set_str(QVariant* obj, const char* s,
                                     std::size_t len) {
  *obj = QVariant(QString::fromUtf8(s, static_cast<qsizetype>(len)));
}

extern "C" void ffi_qvariant_set_bytearray(QVariant* obj, const uint8_t* data,
                                           std::size_t len) {
  *obj = QVariant(QByteArray(reinterpret_cast<const char*>(data),
                             static_cast<qsizetype>(len)));
}

extern "C" void ffi_qvariant_set_empty_list(QVariant* obj) {
  *obj = QVariant(QVariantList());
}

extern "C" void ffi_qvariant_set_empty_map(QVariant* obj) {
  *obj = QVariant(QVariantMap());
}

extern "C" void ffi_qvariant_list_append(QVariant* obj, const QVariant* value) {
  Q_ASSERT(obj && value && (obj->userType() == QMetaType::QVariantList));
  if (auto* list = listData(obj)) {
    list->append(*value);
  }
}

extern "C" void ffi_qvariant_map_insert(QVariant* obj, const char* key,
                                        std::size_t key_len,
                                        const QVariant* value) {
  Q_ASSERT(obj && value && (obj->userType() == QMetaType::QVariantMap));
  if (auto* map = mapData(obj)) {
    map->insert(QString::fromUtf8(key, static_cast<qsizetype>(key_len)),
                *value);
  }
}

extern "C" std::size_t ffi_qstringlist_len(const QStringList* obj) {
  return static_cast<std::size_t>(obj->size());
}

extern "C" const QString* ffi_qstringlist_at(const QStringList* obj,
                                             std::size_t index) {
  Q_ASSERT(index < static_cast<std::size_t>(obj->size()));
  return &obj->at(index);
}

extern "C" void ffi_qstringlist_append(QStringList* obj, const char* s,
                                       std::size_t len) {
  obj->append(QString::fromUtf8(s, len));
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace rs
}  // namespace librepcb
