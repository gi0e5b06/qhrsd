// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlobject.h"

#include "qhrsdcontainer_p.h"

#include <algorithm>

namespace osange
{
namespace toml
{

namespace hrsd = osange::hrsd;

using namespace Qt::StringLiterals;

QTomlObject::QTomlObject() : m_container(new hrsd::QHrsdContainer)
{
}

QTomlObject::QTomlObject(const QTomlObject& other) = default;

QTomlObject& QTomlObject::operator=(const QTomlObject& other) = default;

QTomlObject::~QTomlObject() = default;

QTomlObject::QTomlObject(
        QExplicitlySharedDataPointer<hrsd::QHrsdContainer> c) :
      m_container(std::move(c))
{
}

const hrsd::QHrsdContainer* QTomlObject::container() const
{
    return m_container.constData();
}

hrsd::QHrsdContainer& QTomlObject::writableContainer()
{
    m_container.detach();
    return *m_container;
}

// ---- member access -----------------------------------------------------

void QTomlObject::insert(QStringView key, const QTomlValue& value)
{
    hrsd::QHrsdContainer& c   = writableContainer();
    const qsizetype       pos = c.findKey(key);
    if(pos >= 0)
    {
        c.setElementAt(pos + 1, c.tomlElementForValue(value));
        return;
    }
    const QByteArray utf8 = key.toUtf8();
    // Key then value, in insertion order.
    c.appendRaw(QTomlValue::String, utf8.constData(), quint32(utf8.size()));
    QTomlValueAppendElement(c, value);
}

void QTomlObject::remove(QStringView key)
{
    hrsd::QHrsdContainer& c   = writableContainer();
    const qsizetype       pos = c.findKey(key);
    if(pos >= 0)
        c.removeElementsAt(pos, 2);
}

QTomlValue QTomlObject::take(QStringView key)
{
    hrsd::QHrsdContainer& c   = writableContainer();
    const qsizetype       pos = c.findKey(key);
    if(pos < 0)
        return QTomlValue();
    const QTomlValue value = c.tomlValueFromElement(pos + 1);
    c.removeElementsAt(pos, 2);
    return value;
}

QTomlValue QTomlObject::value(QStringView key) const
{
    const qsizetype pos = container()->findKey(key);
    return pos >= 0 ? container()->tomlValueFromElement(pos + 1)
                    : QTomlValue();
}

QTomlValue QTomlObject::operator[](QStringView key) const
{
    return value(key);
}

QTomlValueRef QTomlObject::operator[](QStringView key)
{
    hrsd::QHrsdContainer& c   = writableContainer();
    qsizetype             pos = c.findKey(key);
    if(pos < 0)
    {
        const QByteArray utf8 = key.toUtf8();
        c.appendRaw(QTomlValue::String, utf8.constData(),
                    quint32(utf8.size()));
        // appendValue returns the appended value's own element position.
        pos = QTomlValueAppendElement(c, QTomlValue());
        return QTomlValueRef(this, pos);
    }
    return QTomlValueRef(this, pos + 1);
}

bool QTomlObject::contains(QStringView key) const
{
    return container()->findKey(key) >= 0;
}

void QTomlObject::clear()
{
    hrsd::QHrsdContainer& c = writableContainer();
    c.removeElementsAt(0, c.size());
}

qsizetype QTomlObject::size() const
{
    return container()->size() / 2;
}

qsizetype QTomlObject::count() const
{
    return size();
}

qsizetype QTomlObject::length() const
{
    return size();
}

bool QTomlObject::isEmpty() const
{
    return size() == 0;
}

bool QTomlObject::empty() const
{
    return isEmpty();
}

QStringList QTomlObject::keys() const
{
    const hrsd::QHrsdContainer* c = container();
    QStringList                 list;
    const qsizetype             count = c->size() / 2;
    for(qsizetype i = 0; i < count; ++i)
        list.append(QString::fromUtf8(c->rawView(c->elementAt(2 * i))));
    return list;
}

// ---- iterators -----------------------------------------------------------

QString QTomlObject::iterator::key() const
{
    return QString::fromUtf8(m_object->container()->rawView(
            m_object->container()->elementAt(2 * m_member)));
}

QTomlValueRef QTomlObject::iterator::value() const
{
    return QTomlValueRef(m_object, 2 * m_member + 1);
}

// A fresh ref, never an assignment through m_ref: QTomlValueRef's
// operator= writes the value into the container.
QTomlValueRef QTomlObject::iterator::operator*() const
{
    return value();
}

QTomlValueRef* QTomlObject::iterator::operator->() const
{
    m_ref.rebind(value());
    return &m_ref;
}

QTomlObject::iterator& QTomlObject::iterator::operator++()
{
    ++m_member;
    m_ref.rebindPosition(2 * m_member + 1);
    return *this;
}

QTomlObject::iterator QTomlObject::iterator::operator++(int)
{
    const iterator it = *this;
    ++m_member;
    m_ref.rebindPosition(2 * m_member + 1);
    return it;
}

bool QTomlObject::iterator::operator==(const iterator& other) const
{
    return m_object == other.m_object && m_member == other.m_member;
}

bool QTomlObject::iterator::operator!=(const iterator& other) const
{
    return !(*this == other);
}

QTomlObject::iterator::iterator(QTomlObject* object, qsizetype member) :
      m_object(object), m_member(member), m_ref(object, 2 * member + 1)
{
}

QTomlObject::iterator& QTomlObject::iterator::operator=(const iterator& other)
{
    m_object = other.m_object;
    m_member = other.m_member;
    m_ref.rebind(other.m_ref);
    return *this;
}

QTomlObject::const_iterator::const_iterator(const QTomlObject* object,
                                            qsizetype          member) :
      m_object(object), m_member(member)
{
}

QTomlObject::const_iterator::const_iterator(const iterator& it) :
      m_object(it.m_object), m_member(it.m_member)
{
}

QString QTomlObject::const_iterator::key() const
{
    return QString::fromUtf8(m_object->container()->rawView(
            m_object->container()->elementAt(2 * m_member)));
}

QTomlValue QTomlObject::const_iterator::value() const
{
    return m_object->container()->tomlValueFromElement(2 * m_member + 1);
}

QTomlValue QTomlObject::const_iterator::operator*() const
{
    return value();
}

const QTomlValue* QTomlObject::const_iterator::operator->() const
{
    m_value = value();  // valid until the next operator->
    return &m_value;
}

QTomlObject::const_iterator& QTomlObject::const_iterator::operator++()
{
    ++m_member;
    return *this;
}

QTomlObject::const_iterator QTomlObject::const_iterator::operator++(int)
{
    const const_iterator it = *this;
    ++m_member;
    return it;
}

bool QTomlObject::const_iterator::operator==(
        const const_iterator& other) const
{
    return m_object == other.m_object && m_member == other.m_member;
}

bool QTomlObject::const_iterator::operator!=(
        const const_iterator& other) const
{
    return !(*this == other);
}

QTomlObject::iterator QTomlObject::begin()
{
    return iterator(this, 0);
}

QTomlObject::iterator QTomlObject::end()
{
    return iterator(this, size());
}

QTomlObject::const_iterator QTomlObject::begin() const
{
    return const_iterator(this, 0);
}

QTomlObject::const_iterator QTomlObject::end() const
{
    return const_iterator(this, size());
}

QTomlObject::const_iterator QTomlObject::cbegin() const
{
    return begin();
}

QTomlObject::const_iterator QTomlObject::cend() const
{
    return end();
}

QTomlObject::const_iterator QTomlObject::constBegin() const
{
    return begin();
}

QTomlObject::const_iterator QTomlObject::constEnd() const
{
    return end();
}

QTomlObject::iterator QTomlObject::find(QStringView key)
{
    const qsizetype pos = container()->findKey(key);
    return pos >= 0 ? iterator(this, pos / 2) : end();
}

QTomlObject::const_iterator QTomlObject::constFind(QStringView key) const
{
    const qsizetype pos = container()->findKey(key);
    return pos >= 0 ? const_iterator(this, pos / 2) : end();
}

QTomlObject::iterator QTomlObject::erase(iterator it)
{
    Q_ASSERT(it.m_object == this && it.m_member >= 0 && it.m_member < size());
    writableContainer().removeElementsAt(2 * it.m_member, 2);
    return it;
}

// ---- positional access
// -----------------------------------------------------

QString QTomlObject::keyAt(qsizetype i) const
{
    Q_ASSERT(i >= 0 && i < size());
    return QString::fromUtf8(
            container()->rawView(container()->elementAt(2 * i)));
}

QAnyStringView QTomlObject::keyView(qsizetype i) const
{
    Q_ASSERT(i >= 0 && i < size());
    // The view points into the shared byteData: valid until the table is
    // modified (QTomlValue::toStringView gives the same guarantee).
    const QByteArrayView raw
            = container()->rawView(container()->elementAt(2 * i));
    return QAnyStringView(QUtf8StringView(raw.data(), raw.size()));
}

QTomlValue QTomlObject::valueAt(qsizetype i) const
{
    Q_ASSERT(i >= 0 && i < size());
    return container()->tomlValueFromElement(2 * i + 1);
}

void QTomlObject::setValueAt(qsizetype i, const QTomlValue& value)
{
    Q_ASSERT(i >= 0 && i < size());
    hrsd::QHrsdContainer& c = writableContainer();
    c.setElementAt(2 * i + 1, c.tomlElementForValue(value));
}

void QTomlObject::removeAt(qsizetype i)
{
    Q_ASSERT(i >= 0 && i < size());
    writableContainer().removeElementsAt(2 * i, 2);
}

// ---- key/value iteration
// -----------------------------------------------------

QTomlObject::key_value_iterator::key_value_iterator(QTomlObject* object,
                                                    qsizetype    member) :
      m_object(object), m_member(member)
{
}

QTomlObject::KeyValueRef QTomlObject::key_value_iterator::operator*() const
{
    return KeyValueRef{
            QString::fromUtf8(m_object->container()->rawView(
                    m_object->container()->elementAt(2 * m_member))),
            QTomlValueRef(m_object, 2 * m_member + 1)};
}

QTomlObject::key_value_iterator& QTomlObject::key_value_iterator::operator++()
{
    ++m_member;
    return *this;
}

QTomlObject::key_value_iterator
        QTomlObject::key_value_iterator::operator++(int)
{
    const key_value_iterator it = *this;
    ++m_member;
    return it;
}

bool QTomlObject::key_value_iterator::operator==(
        const key_value_iterator& other) const
{
    return m_object == other.m_object && m_member == other.m_member;
}

bool QTomlObject::key_value_iterator::operator!=(
        const key_value_iterator& other) const
{
    return !(*this == other);
}

QTomlObject::const_key_value_iterator::const_key_value_iterator(
        const QTomlObject* object, qsizetype member) :
      m_object(object), m_member(member)
{
}

QTomlObject::const_key_value_iterator::const_key_value_iterator(
        const key_value_iterator& it) :
      m_object(it.m_object), m_member(it.m_member)
{
}

QTomlObject::ConstKeyValueRef
        QTomlObject::const_key_value_iterator::operator*() const
{
    return ConstKeyValueRef{
            QString::fromUtf8(m_object->container()->rawView(
                    m_object->container()->elementAt(2 * m_member))),
            m_object->container()->tomlValueFromElement(2 * m_member + 1)};
}

QTomlObject::const_key_value_iterator&
        QTomlObject::const_key_value_iterator::operator++()
{
    ++m_member;
    return *this;
}

QTomlObject::const_key_value_iterator
        QTomlObject::const_key_value_iterator::operator++(int)
{
    const const_key_value_iterator it = *this;
    ++m_member;
    return it;
}

bool QTomlObject::const_key_value_iterator::operator==(
        const const_key_value_iterator& other) const
{
    return m_object == other.m_object && m_member == other.m_member;
}

bool QTomlObject::const_key_value_iterator::operator!=(
        const const_key_value_iterator& other) const
{
    return !(*this == other);
}

QTomlObject::key_value_iterator QTomlObject::keyValueBegin()
{
    return key_value_iterator(this, 0);
}

QTomlObject::key_value_iterator QTomlObject::keyValueEnd()
{
    return key_value_iterator(this, size());
}

QTomlObject::const_key_value_iterator QTomlObject::keyValueBegin() const
{
    return const_key_value_iterator(this, 0);
}

QTomlObject::const_key_value_iterator QTomlObject::keyValueEnd() const
{
    return const_key_value_iterator(this, size());
}

QTomlObject::const_key_value_iterator QTomlObject::constKeyValueBegin() const
{
    return keyValueBegin();
}

QTomlObject::const_key_value_iterator QTomlObject::constKeyValueEnd() const
{
    return keyValueEnd();
}

QTomlObject::KeyValueRange QTomlObject::asKeyValueRange() &
{
    return KeyValueRange(this, size());
}

QTomlObject::ConstKeyValueRange QTomlObject::asKeyValueRange() const&
{
    return ConstKeyValueRange(this, size());
}

// A temporary is captured by the range: the loop never reads a
// destroyed object.
QTomlObject::ConstKeyValueRange QTomlObject::asKeyValueRange() &&
{
    const qsizetype count = size();
    return ConstKeyValueRange(
            std::make_shared<const QTomlObject>(std::move(*this)), count);
}

QTomlObject::ConstKeyValueRange QTomlObject::asKeyValueRange() const&&
{
    return ConstKeyValueRange(std::make_shared<const QTomlObject>(*this),
                              size());
}

// ---- variant -----------------------------------------------------------

QVariant QTomlObject::toVariant() const
{
    QVariantMap map;
    for(auto it = begin(); it != end(); ++it)
        map.insert(it.key(), it.value().toVariant());
    return map;
}

QVariantMap QTomlObject::toVariantMap() const
{
    return toVariant().toMap();
}

QVariantHash QTomlObject::toVariantHash() const
{
    QVariantHash hash;
    for(auto it = begin(); it != end(); ++it)
        hash.insert(it.key(), it.value().toVariant());
    return hash;
}

QTomlObject QTomlObject::fromVariant(const QVariant& variant)
{
    if(variant.userType() == QMetaType::QVariantHash)
        return fromVariantHash(variant.toHash());
    return fromVariantMap(variant.toMap());
}

QTomlObject QTomlObject::fromVariantMap(const QVariantMap& map)
{
    QTomlObject table;
    for(auto it = map.begin(); it != map.end(); ++it)
        table.insert(it.key(), QTomlValue::fromVariant(it.value()));
    return table;
}

QTomlObject QTomlObject::fromVariantHash(const QVariantHash& hash)
{
    QTomlObject table;
    for(auto it = hash.begin(); it != hash.end(); ++it)
        table.insert(it.key(), QTomlValue::fromVariant(it.value()));
    return table;
}

quint8 QTomlObject::origin() const
{
    return m_container ? m_container->origin() : quint8(hrsd::OriginUnknown);
}

// ---- equality -----------------------------------------------------------

bool comparesEqual(const QTomlObject& lhs, const QTomlObject& rhs)
{
    // Order-insensitive, like the QJsonObject semantics: two tables are
    // equal on their key/value pairs.
    if(lhs.size() != rhs.size())
        return false;
    for(auto it = lhs.begin(); it != lhs.end(); ++it)
    {
        const qsizetype pos = rhs.container()->findKey(it.key());
        if(pos < 0
           || !comparesEqual(it.value(),
                             rhs.container()->tomlValueFromElement(pos + 1)))
            return false;
    }
    return true;
}

}  // namespace toml
}  // namespace osange