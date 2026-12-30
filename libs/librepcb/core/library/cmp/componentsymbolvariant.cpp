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
#include "componentsymbolvariant.h"

#include "component.h"

#include <QtCore>

/*******************************************************************************
 *  Namespace
 ******************************************************************************/
namespace librepcb {

/*******************************************************************************
 *  Constructors / Destructor
 ******************************************************************************/

ComponentSymbolVariant::ComponentSymbolVariant(
    const ComponentSymbolVariant& other) noexcept
  : onEdited(*this),
    mUuid(other.mUuid),
    mNorm(other.mNorm),
    mNames(other.mNames),
    mDescriptions(other.mDescriptions),
    mSymbolItems(other.mSymbolItems),
    mOnItemsEditedSlot(*this, &ComponentSymbolVariant::itemsEdited) {
  mSymbolItems.onEdited.attach(mOnItemsEditedSlot);
}

ComponentSymbolVariant::ComponentSymbolVariant(
    const Uuid& uuid, const QString& norm, const ElementName& name_en_US,
    const QString& desc_en_US) noexcept
  : onEdited(*this),
    mUuid(uuid),
    mNorm(norm),
    mNames(name_en_US),
    mDescriptions(desc_en_US),
    mSymbolItems(),
    mOnItemsEditedSlot(*this, &ComponentSymbolVariant::itemsEdited) {
  mSymbolItems.onEdited.attach(mOnItemsEditedSlot);
}

ComponentSymbolVariant::ComponentSymbolVariant(const SExpression& node)
  : onEdited(*this),
    mUuid(deserialize<Uuid>(node.getChild("@0"))),
    mNorm(node.getChild("norm/@0").getValue()),
    mNames(node),
    mDescriptions(node),
    mSymbolItems(node),
    mOnItemsEditedSlot(*this, &ComponentSymbolVariant::itemsEdited) {
  mSymbolItems.onEdited.attach(mOnItemsEditedSlot);
}

ComponentSymbolVariant::~ComponentSymbolVariant() noexcept {
}

/*******************************************************************************
 *  Setters
 ******************************************************************************/

bool ComponentSymbolVariant::setNorm(const QString& norm) noexcept {
  if (norm == mNorm) {
    return false;
  }

  mNorm = norm;
  onEdited.notify(Event::NormChanged);
  return true;
}

bool ComponentSymbolVariant::setName(const QString& locale,
                                     const ElementName& name) noexcept {
  if (mNames.tryGet(locale) == name) {
    return false;
  }

  mNames.insert(locale, name);
  onEdited.notify(Event::NamesChanged);
  return true;
}

bool ComponentSymbolVariant::setDescription(const QString& locale,
                                            const QString& desc) noexcept {
  if (mDescriptions.tryGet(locale) == desc) {
    return false;
  }

  mDescriptions.insert(locale, desc);
  onEdited.notify(Event::DescriptionsChanged);
  return true;
}

bool ComponentSymbolVariant::setNames(const LocalizedNameMap& names) noexcept {
  if (names == mNames) {
    return false;
  }

  mNames = names;
  onEdited.notify(Event::NamesChanged);
  return true;
}

bool ComponentSymbolVariant::setDescriptions(
    const LocalizedDescriptionMap& descriptions) noexcept {
  if (descriptions == mDescriptions) {
    return false;
  }

  mDescriptions = descriptions;
  onEdited.notify(Event::DescriptionsChanged);
  return true;
}

/*******************************************************************************
 *  General Methods
 ******************************************************************************/

void ComponentSymbolVariant::serialize(SExpression& root) const {
  root.appendChild(mUuid);
  root.appendChild("norm", mNorm);
  root.ensureLineBreak();
  mNames.serialize(root);
  root.ensureLineBreak();
  mDescriptions.serialize(root);
  root.ensureLineBreak();
  mSymbolItems.serialize(root);
  root.ensureLineBreak();
}

/*******************************************************************************
 *  Operator Overloadings
 ******************************************************************************/

bool ComponentSymbolVariant::operator==(
    const ComponentSymbolVariant& rhs) const noexcept {
  if (mUuid != rhs.mUuid) return false;
  if (mNorm != rhs.mNorm) return false;
  if (mNames != rhs.mNames) return false;
  if (mDescriptions != rhs.mDescriptions) return false;
  if (mSymbolItems != rhs.mSymbolItems) return false;
  return true;
}

ComponentSymbolVariant& ComponentSymbolVariant::operator=(
    const ComponentSymbolVariant& rhs) noexcept {
  if (mUuid != rhs.mUuid) {
    mUuid = rhs.mUuid;
    onEdited.notify(Event::UuidChanged);
  }
  setNorm(rhs.mNorm);
  setNames(rhs.mNames);
  setDescriptions(rhs.mDescriptions);
  mSymbolItems = rhs.mSymbolItems;
  return *this;
}

/*******************************************************************************
 *  Private Methods
 ******************************************************************************/

void ComponentSymbolVariant::itemsEdited(
    const ComponentSymbolVariantItemList& list, int index,
    const std::shared_ptr<const ComponentSymbolVariantItem>& item,
    ComponentSymbolVariantItemList::Event event) noexcept {
  Q_UNUSED(list);
  Q_UNUSED(index);
  Q_UNUSED(item);
  Q_UNUSED(event);
  onEdited.notify(Event::SymbolItemsEdited);
}

/*******************************************************************************
 *  Class ComponentSymbolVariantListHelpers
 ******************************************************************************/

std::shared_ptr<const ComponentSymbolVariant>
    ComponentSymbolVariantListHelpers::determineDefault(
        const ComponentSymbolVariantList& list, const QSet<Uuid>& usedUuids,
        const std::optional<Uuid>& lastUsedUuid,
        QStringList normOrder) noexcept {
  // Norms are compared case insensitive and ignoring special characters.
  auto cleanNorm = [](const QString& norm) {
    static const QRegularExpression sRe("[^0-9A-Z]");
    return norm.toUpper().remove(sRe);
  };
  for (QString& norm : normOrder) {
    norm = cleanNorm(norm);
  }
  auto getNormIndex = [&](const QString& norm) {
    const qsizetype index = normOrder.indexOf(cleanNorm(norm));
    return (index >= 0) ? index : normOrder.count();
  };

  auto compareVariants = [&](const auto& a, const auto& b) {
    // Priority 1: Use the variant already present in the project.
    const bool aUsed = usedUuids.contains(a->getUuid());
    const bool bUsed = usedUuids.contains(b->getUuid());
    if (aUsed != bUsed) return aUsed;
    // Priority 2: Use the variant which has been used the last time.
    const bool aLastUsed = a->getUuid() == lastUsedUuid;
    const bool bLastUsed = b->getUuid() == lastUsedUuid;
    if (aLastUsed != bLastUsed) return aLastUsed;
    // Priority 3 & 4: Use the variant which matches the project norm, or the
    // workspace norm (both concatenated in normOrder).
    const qsizetype aNormIndex = getNormIndex(a->getNorm());
    const qsizetype bNormIndex = getNormIndex(b->getNorm());
    if (aNormIndex != bNormIndex) return aNormIndex < bNormIndex;
    // Priority 5: Keep the order defined in the component (stable sort).
    return false;
  };

  auto variants = list.values();
  std::stable_sort(variants.begin(), variants.end(), compareVariants);
  return variants.value(0, nullptr);
}

/*******************************************************************************
 *  End of File
 ******************************************************************************/

}  // namespace librepcb
