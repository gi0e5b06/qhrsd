// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlarray.h"

#include "qhrsdcontainer_p.h"

#include <algorithm>

namespace osange
{
namespace toml
{

namespace hrsd = osange::hrsd;

using namespace Qt::StringLiterals;

QTomlArray::QTomlArray() : m_container(new hrsd::QHrsdContainer)
{
}

QTomlArray::QTomlArray(const QTomlArray& other) = default;

QTomlArray& QTomlArray::operator=(const QTomlArray& other) = default;

QTomlArray::~QTomlArray() = default;

QTomlArray::QTomlArray(QExplicitlySharedDataPointer<hrsd::QHrsdContainer> c) :
      m_container(std::move(c))
{
}

const hrsd::QHrsdContainer* QTomlArray::container() const
{
    return m_container.constData();
}

hrsd::QHrsdContainer& QTomlArray::writableContainer()
{
    m_container.detach();
    return *m_container;
}

// ---- element access --------------------------------------------------

QTomlValue QTomlArray::at(qsizetype index) const
{
    if(index < 0 || index >= size())  // Undefined, like QJsonArray::at
        return QTomlValue();
    return container()->tomlValueFromElement(index);
}

QTomlValue QTomlArray::first() const
{
    return at(0);
}

QTomlValue QTomlArray::last() const
{
    return at(size() - 1);
}

QTomlValueRef QTomlArray::first()
{
    return QTomlValueRef(this, 0);
}

QTomlValueRef QTomlArray::last()
{
    return QTomlValueRef(this, size() - 1);
}

QTomlValue QTomlArray::operator[](qsizetype index) const
{
    return at(index);
}

QTomlValueRef QTomlArray::operator[](qsizetype index)
{
    return QTomlValueRef(this, index);
}

qsizetype QTomlArray::size() const
{
    return container()->size();
}

qsizetype QTomlArray::count() const
{
    return size();
}

bool QTomlArray::isEmpty() const
{
    return size() == 0;
}

bool QTomlArray::empty() const
{
    return isEmpty();
}

bool QTomlArray::contains(const QTomlValue& value) const
{
    return std::any_of(constBegin(), constEnd(), [&](const QTomlValue& other)
                       { return comparesEqual(value, other); });
}

// ---- mutation ---------------------------------------------------------

void QTomlArray::append(const QTomlValue& value)
{
    QTomlValueAppendElement(writableContainer(), value);
}

void QTomlArray::prepend(const QTomlValue& value)
{
    insert(0, value);
}

void QTomlArray::insert(qsizetype index, const QTomlValue& value)
{
    Q_ASSERT(index >= 0 && index <= size());
    hrsd::QHrsdContainer& c = writableContainer();
    c.insertElementAt(index, c.tomlElementForValue(value));
}

void QTomlArray::replace(qsizetype index, const QTomlValue& value)
{
    Q_ASSERT(index >= 0 && index < size());
    hrsd::QHrsdContainer& c = writableContainer();
    c.setElementAt(index, c.tomlElementForValue(value));
}

QTomlValue QTomlArray::takeAt(qsizetype index)
{
    Q_ASSERT(index >= 0 && index < size());
    const QTomlValue value = at(index);
    writableContainer().removeElementsAt(index, 1);
    return value;
}

void QTomlArray::removeAt(qsizetype index)
{
    Q_ASSERT(index >= 0 && index < size());
    writableContainer().removeElementsAt(index, 1);
}

void QTomlArray::removeFirst()
{
    removeAt(0);
}

void QTomlArray::removeLast()
{
    removeAt(size() - 1);
}

QTomlArray& QTomlArray::operator+=(const QTomlArray& other)
{
    // Size read once: other may be this very array (a += a).
    const qsizetype count = other.size();
    for(qsizetype i = 0; i < count; ++i)
        append(other.at(i));
    return *this;
}

// ---- variant ----------------------------------------------------------

QVariantList QTomlArray::toVariantList() const
{
    QVariantList list;
    for(const QTomlValue& value: *this)
        list.append(value.toVariant());
    return list;
}

QTomlArray QTomlArray::fromVariantList(const QVariantList& list)
{
    QTomlArray array;
    for(const QVariant& item: list)
        array.append(QTomlValue::fromVariant(item));
    return array;
}

QTomlArray QTomlArray::fromStringList(const QStringList& strings)
{
    QTomlArray array;
    for(const QString& string: strings)
        array.append(QTomlValue(string));
    return array;
}

// ---- iterators ---------------------------------------------------------

QTomlArray::iterator::iterator(QTomlArray* array, qsizetype index) :
      m_array(array), m_index(index), m_ref(array, index)
{
}

QTomlArray::iterator& QTomlArray::iterator::operator=(const iterator& other)
{
    m_array = other.m_array;
    m_index = other.m_index;
    m_ref.rebind(other.m_ref);
    return *this;
}

// A fresh ref, never an assignment through m_ref: QTomlValueRef's
// operator= writes the value into the container.
QTomlValueRef QTomlArray::iterator::operator*() const
{
    return QTomlValueRef(m_array, m_index);
}

QTomlValueRef* QTomlArray::iterator::operator->() const
{
    m_ref.rebind(QTomlValueRef(m_array, m_index));
    return &m_ref;
}

QTomlValueRef QTomlArray::iterator::operator[](qsizetype j) const
{
    return QTomlValueRef(m_array, m_index + j);
}

QTomlArray::iterator& QTomlArray::iterator::operator++()
{
    ++m_index;
    m_ref.rebindPosition(m_index);
    return *this;
}

QTomlArray::iterator QTomlArray::iterator::operator++(int)
{
    const iterator it = *this;
    ++m_index;
    m_ref.rebindPosition(m_index);
    return it;
}

QTomlArray::iterator& QTomlArray::iterator::operator--()
{
    --m_index;
    m_ref.rebindPosition(m_index);
    return *this;
}

QTomlArray::iterator QTomlArray::iterator::operator--(int)
{
    const iterator it = *this;
    --m_index;
    m_ref.rebindPosition(m_index);
    return it;
}

QTomlArray::iterator& QTomlArray::iterator::operator+=(qsizetype j)
{
    m_index += j;
    m_ref.rebindPosition(m_index);
    return *this;
}

QTomlArray::iterator& QTomlArray::iterator::operator-=(qsizetype j)
{
    m_index -= j;
    m_ref.rebindPosition(m_index);
    return *this;
}

QTomlArray::iterator QTomlArray::iterator::operator+(qsizetype j) const
{
    return iterator(m_array, m_index + j);
}

QTomlArray::iterator QTomlArray::iterator::operator-(qsizetype j) const
{
    return iterator(m_array, m_index - j);
}

qsizetype QTomlArray::iterator::operator-(const iterator& other) const
{
    return m_index - other.m_index;
}

bool QTomlArray::iterator::operator==(const iterator& other) const
{
    return m_array == other.m_array && m_index == other.m_index;
}

bool QTomlArray::iterator::operator!=(const iterator& other) const
{
    return !(*this == other);
}

bool QTomlArray::iterator::operator<(const iterator& other) const
{
    return m_index < other.m_index;
}

QTomlArray::const_iterator::const_iterator(const QTomlArray* array,
                                           qsizetype         index) :
      m_array(array), m_index(index)
{
}

QTomlArray::const_iterator::const_iterator(const iterator& it) :
      m_array(it.m_array), m_index(it.m_index)
{
}

QTomlValue QTomlArray::const_iterator::operator*() const
{
    return m_array->at(m_index);
}

const QTomlValue* QTomlArray::const_iterator::operator->() const
{
    m_value = m_array->at(m_index);  // valid until the next operator->
    return &m_value;
}

QTomlValue QTomlArray::const_iterator::operator[](qsizetype j) const
{
    return m_array->at(m_index + j);
}

QTomlArray::const_iterator& QTomlArray::const_iterator::operator++()
{
    ++m_index;
    return *this;
}

QTomlArray::const_iterator QTomlArray::const_iterator::operator++(int)
{
    const const_iterator it = *this;
    ++m_index;
    return it;
}

QTomlArray::const_iterator& QTomlArray::const_iterator::operator--()
{
    --m_index;
    return *this;
}

QTomlArray::const_iterator QTomlArray::const_iterator::operator--(int)
{
    const const_iterator it = *this;
    --m_index;
    return it;
}

QTomlArray::const_iterator&
        QTomlArray::const_iterator::operator+=(qsizetype j)
{
    m_index += j;
    return *this;
}

QTomlArray::const_iterator&
        QTomlArray::const_iterator::operator-=(qsizetype j)
{
    m_index -= j;
    return *this;
}

QTomlArray::const_iterator
        QTomlArray::const_iterator::operator+(qsizetype j) const
{
    return const_iterator(m_array, m_index + j);
}

QTomlArray::const_iterator
        QTomlArray::const_iterator::operator-(qsizetype j) const
{
    return const_iterator(m_array, m_index - j);
}

qsizetype QTomlArray::const_iterator::operator-(
        const const_iterator& other) const
{
    return m_index - other.m_index;
}

bool QTomlArray::const_iterator::operator==(const const_iterator& other) const
{
    return m_array == other.m_array && m_index == other.m_index;
}

bool QTomlArray::const_iterator::operator!=(const const_iterator& other) const
{
    return !(*this == other);
}

bool QTomlArray::const_iterator::operator<(const const_iterator& other) const
{
    return m_index < other.m_index;
}

QTomlArray::iterator QTomlArray::begin()
{
    return iterator(this, 0);
}

QTomlArray::iterator QTomlArray::end()
{
    return iterator(this, size());
}

QTomlArray::const_iterator QTomlArray::begin() const
{
    return const_iterator(this, 0);
}

QTomlArray::const_iterator QTomlArray::end() const
{
    return const_iterator(this, size());
}

QTomlArray::const_iterator QTomlArray::cbegin() const
{
    return begin();
}

QTomlArray::const_iterator QTomlArray::cend() const
{
    return end();
}

QTomlArray::const_iterator QTomlArray::constBegin() const
{
    return begin();
}

QTomlArray::const_iterator QTomlArray::constEnd() const
{
    return end();
}

QTomlArray::iterator QTomlArray::erase(iterator it)
{
    Q_ASSERT(it.m_array == this && it.m_index >= 0 && it.m_index < size());
    writableContainer().removeElementsAt(it.m_index, 1);
    return it;
}

quint8 QTomlArray::origin() const
{
    return m_container ? m_container->origin() : quint8(hrsd::OriginUnknown);
}

// ---- equality -----------------------------------------------------------

bool comparesEqual(const QTomlArray& lhs, const QTomlArray& rhs)
{
    if(lhs.size() != rhs.size())
        return false;
    for(qsizetype i = 0; i < lhs.size(); ++i)
        if(!comparesEqual(lhs.at(i), rhs.at(i)))
            return false;
    return true;
}

}  // namespace toml
}  // namespace osange