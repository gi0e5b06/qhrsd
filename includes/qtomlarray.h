// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLARRAY_H
#define QTOMLARRAY_H

#include "qtomlglobal.h"
#include "qtomlvalue.h"

#include <QtCore/qcomparehelpers.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qvariant.h>

#include <iterator>

namespace osange
{
namespace hrsd
{
class QHrsdContainer;
}
namespace toml
{

//! An ordered list of TOML values, mirroring the API style of QJsonArray.
//!
//! Backed by a shared QHrsdContainer (copies are reference-counted and
//! detach on write, like QJsonArray).
class Q_TOML_EXPORT QTomlArray
{
  public:
    // Proxy iterators over the container slots (deref gives a
    // QTomlValueRef / QTomlValue, like QJsonArray's iterators).
    class iterator
    {
      public:
        using iterator_category = std::random_access_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = QTomlValueRef;
        using reference         = QTomlValueRef;
        using pointer           = QTomlValueRef*;

        iterator() = default;
        QTomlValueRef  operator*() const;
        QTomlValueRef* operator->() const;
        QTomlValueRef  operator[](qsizetype j) const;
        iterator(const iterator& other) = default;
        iterator& operator=(const iterator& other);
        iterator& operator++();
        iterator  operator++(int);
        iterator& operator--();
        iterator  operator--(int);
        iterator& operator+=(qsizetype j);
        iterator& operator-=(qsizetype j);
        iterator  operator+(qsizetype j) const;
        iterator  operator-(qsizetype j) const;
        qsizetype operator-(const iterator& other) const;
        bool      operator==(const iterator& other) const;
        bool      operator!=(const iterator& other) const;
        bool      operator<(const iterator& other) const;
        bool      operator>(const iterator& other) const
        {
            return other < *this;
        }
        bool operator<=(const iterator& other) const
        {
            return !(other < *this);
        }
        bool operator>=(const iterator& other) const
        {
            return !(*this < other);
        }
        friend iterator operator+(qsizetype j, const iterator& it)
        {
            return it + j;
        }

      private:
        friend class QTomlArray;  // erase() needs the members
        iterator(class QTomlArray* array, qsizetype index);
        QTomlArray*           m_array = nullptr;
        qsizetype             m_index = 0;
        mutable QTomlValueRef m_ref   = QTomlValueRef(m_array, m_index);
    };

    class const_iterator
    {
      public:
        using iterator_category = std::random_access_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = QTomlValue;
        // By value: a reference into the iterator would dangle (copies
        // made by std::reverse_iterator, for instance).
        using reference = QTomlValue;
        using pointer   = const QTomlValue*;

        const_iterator() = default;
        const_iterator(const iterator& it);
        QTomlValue        operator*() const;
        const QTomlValue* operator->() const;
        QTomlValue        operator[](qsizetype j) const;
        const_iterator&   operator++();
        const_iterator    operator++(int);
        const_iterator&   operator--();
        const_iterator    operator--(int);
        const_iterator&   operator+=(qsizetype j);
        const_iterator&   operator-=(qsizetype j);
        const_iterator    operator+(qsizetype j) const;
        const_iterator    operator-(qsizetype j) const;
        qsizetype         operator-(const const_iterator& other) const;
        bool              operator==(const const_iterator& other) const;
        bool              operator!=(const const_iterator& other) const;
        bool              operator<(const const_iterator& other) const;
        bool              operator>(const const_iterator& other) const
        {
            return other < *this;
        }
        bool operator<=(const const_iterator& other) const
        {
            return !(other < *this);
        }
        bool operator>=(const const_iterator& other) const
        {
            return !(*this < other);
        }
        friend const_iterator operator+(qsizetype j, const const_iterator& it)
        {
            return it + j;
        }

      private:
        friend class QTomlArray;  // erase()/ctors need the members
        const_iterator(const class QTomlArray* array, qsizetype index);
        const QTomlArray*  m_array = nullptr;
        qsizetype          m_index = 0;
        mutable QTomlValue m_value;
    };

    QTomlArray();
    QTomlArray(const QTomlArray& other);
    QTomlArray& operator=(const QTomlArray& other);
    ~QTomlArray();

    void       append(const QTomlValue& value);
    void       prepend(const QTomlValue& value);
    void       insert(qsizetype index, const QTomlValue& value);
    void       replace(qsizetype index, const QTomlValue& value);
    QTomlValue takeAt(qsizetype index);
    void       removeAt(qsizetype index);
    void       removeFirst();
    void       removeLast();

    // Mirrors QJsonArray::push_back / push_front / pop_back / pop_front.
    void push_back(const QTomlValue& value)
    {
        append(value);
    }
    void push_front(const QTomlValue& value)
    {
        prepend(value);
    }
    void pop_back()
    {
        removeLast();
    }
    void pop_front()
    {
        removeFirst();
    }

    // Mirrors QJsonArray::operator+= / operator<< / operator+.
    QTomlArray& operator+=(const QTomlArray& other);
    QTomlArray& operator<<(const QTomlValue& value)
    {
        append(value);
        return *this;
    }
    friend QTomlArray operator+(const QTomlArray& a, const QTomlArray& b)
    {
        QTomlArray result = a;
        result += b;
        return result;
    }

    QTomlValue at(qsizetype index) const;
    QTomlValue first() const;
    QTomlValue last() const;
    // Non-const overloads mirroring QJsonArray::first/last/operator[]
    // (which return QJsonValueRef).
    QTomlValueRef first();
    QTomlValueRef last();
    QTomlValue    operator[](qsizetype index) const;
    QTomlValueRef operator[](qsizetype index);

    qsizetype size() const;
    qsizetype count() const;
    bool      isEmpty() const;
    bool      empty() const;
    bool      contains(const QTomlValue& value) const;

    // Mirrors QJsonArray::toVariantList / fromVariantList / fromStringList.
    QVariantList      toVariantList() const;
    static QTomlArray fromVariantList(const QVariantList& list);
    static QTomlArray fromStringList(const QStringList& strings);

    void swap(QTomlArray& other) noexcept
    {
        m_container.swap(other.m_container);
    }

    iterator       begin();
    iterator       end();
    const_iterator begin() const;
    const_iterator end() const;
    const_iterator cbegin() const;
    const_iterator cend() const;
    const_iterator constBegin() const;
    const_iterator constEnd() const;

    // Mirrors QJsonArray::erase: removes the element at it and returns an
    // iterator to the next element.
    iterator erase(iterator it);

    // Origin of the data (0 = hand-built/unknown, 1 = TOML parse): the
    // shared container's origin, read without detaching.
    quint8 origin() const;

  private:
    // Mirrors QJsonArray: equality through hidden friends and the Qt
    // compare helpers, including the cross-type Array == Value comparison.
    friend Q_TOML_EXPORT bool comparesEqual(const QTomlArray& lhs,
                                            const QTomlArray& rhs);
    friend bool comparesEqual(const QTomlArray& lhs, const QTomlValue& rhs)
    {
        return comparesEqual(lhs, rhs.toArray());
    }
    Q_DECLARE_EQUALITY_COMPARABLE_NON_NOEXCEPT(QTomlArray)
    Q_DECLARE_EQUALITY_COMPARABLE_NON_NOEXCEPT(QTomlArray, QTomlValue)
    friend class QTomlValue;
    friend class QTomlValueRef;
    friend class QTomlWriter;  // writes the container bytes directly

    // Wraps (shares) an existing container, without detaching.
    explicit QTomlArray(
            QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> c);

    const osange::hrsd::QHrsdContainer* container() const;
    osange::hrsd::QHrsdContainer&       writableContainer();

    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> m_container;
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLARRAY_H
