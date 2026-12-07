// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef OSANGE_QJSONARRAY_H
#define OSANGE_QJSONARRAY_H

#include "qjsonglobal.h"
#include "qjsonvalue.h"

#include <QtCore/qstringlist.h>
#include <QtCore/qvariant.h>

#include <initializer_list>

namespace osange
{
namespace hrsd
{
class QHrsdContainer;
}
}  // namespace osange

namespace osange
{
namespace json
{

// A JSON array, mirroring Qt's QJsonArray (whose container layout this
// class shares: the elements of the container are the items).
class Q_JSON_EXPORT QJsonArray
{
  public:
    QJsonArray();
    QJsonArray(std::initializer_list<QJsonValue> args);
    ~QJsonArray();

    QJsonArray(const QJsonArray& other) noexcept;
    QJsonArray& operator=(const QJsonArray& other) noexcept;

    static QJsonArray fromStringList(const QStringList& list);
    static QJsonArray fromVariantList(const QVariantList& list);
    QVariantList      toVariantList() const;

    qsizetype size() const;
    qsizetype count() const
    {
        return size();
    }
    bool isEmpty() const;

    QJsonValue at(qsizetype i) const;
    QJsonValue first() const;
    QJsonValue last() const;
    QJsonValue value(qsizetype i) const;

    void prepend(const QJsonValue& value);
    void append(const QJsonValue& value);
    void insert(qsizetype i, const QJsonValue& value);
    void replace(qsizetype i, const QJsonValue& value);
    void removeAt(qsizetype i);
    void removeFirst()
    {
        removeAt(0);
    }
    void removeLast()
    {
        removeAt(size() - 1);
    }
    QJsonValue takeAt(qsizetype i);
    bool       contains(const QJsonValue& element) const;

    QJsonValue    operator[](qsizetype i) const;
    QJsonValueRef operator[](qsizetype i);

    void swap(QJsonArray& other) noexcept
    {
        qSwap(d, other.d);
    }

    class const_iterator;

    class iterator
    {
      public:
        using iterator_category = std::random_access_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = QJsonValue;
        using reference         = QJsonValueRef;
        using pointer           = QJsonValueRef*;

        iterator() : m_array(nullptr), m_index(0)
        {
        }
        iterator(QJsonArray* array, qsizetype index) :
              m_array(array), m_index(index)
        {
        }

        QJsonValueRef operator*() const
        {
            return QJsonValueRef(m_array->d.data(), m_index);
        }
        iterator& operator++()
        {
            ++m_index;
            return *this;
        }
        iterator operator++(int)
        {
            iterator n = *this;
            ++m_index;
            return n;
        }
        iterator& operator--()
        {
            --m_index;
            return *this;
        }
        iterator operator--(int)
        {
            iterator n = *this;
            --m_index;
            return n;
        }
        iterator& operator+=(qsizetype j)
        {
            m_index += j;
            return *this;
        }
        iterator& operator-=(qsizetype j)
        {
            m_index -= j;
            return *this;
        }
        iterator operator+(qsizetype j) const
        {
            return iterator(m_array, m_index + j);
        }
        iterator operator-(qsizetype j) const
        {
            return iterator(m_array, m_index - j);
        }
        qsizetype operator-(iterator j) const
        {
            return m_index - j.m_index;
        }
        QJsonValueRef operator[](qsizetype j) const
        {
            return *(*this + j);
        }
        bool operator==(const iterator& o) const
        {
            return m_index == o.m_index;
        }
        bool operator!=(const iterator& o) const
        {
            return !(*this == o);
        }
        bool operator<(const iterator& o) const
        {
            return m_index < o.m_index;
        }
        bool operator<=(const iterator& o) const
        {
            return m_index <= o.m_index;
        }
        bool operator>(const iterator& o) const
        {
            return m_index > o.m_index;
        }
        bool operator>=(const iterator& o) const
        {
            return m_index >= o.m_index;
        }

      private:
        friend class QJsonArray;
        QJsonArray* m_array;
        qsizetype   m_index;
    };
    friend class iterator;

    class const_iterator
    {
      public:
        using iterator_category = std::random_access_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = QJsonValue;
        using reference         = const QJsonValue;
        using pointer           = const QJsonValue*;

        const_iterator() : m_array(nullptr), m_index(0)
        {
        }
        explicit const_iterator(const QJsonArray* array, qsizetype index) :
              m_array(array), m_index(index)
        {
        }
        const_iterator(const iterator& o) :
              m_array(o.m_array), m_index(o.m_index)
        {
        }

        QJsonValue operator*() const
        {
            return m_array->at(m_index);
        }
        const_iterator& operator++()
        {
            ++m_index;
            return *this;
        }
        const_iterator operator++(int)
        {
            const_iterator n = *this;
            ++m_index;
            return n;
        }
        const_iterator& operator--()
        {
            --m_index;
            return *this;
        }
        const_iterator operator--(int)
        {
            const_iterator n = *this;
            --m_index;
            return n;
        }
        const_iterator& operator+=(qsizetype j)
        {
            m_index += j;
            return *this;
        }
        const_iterator& operator-=(qsizetype j)
        {
            m_index -= j;
            return *this;
        }
        const_iterator operator+(qsizetype j) const
        {
            return const_iterator(m_array, m_index + j);
        }
        const_iterator operator-(qsizetype j) const
        {
            return const_iterator(m_array, m_index - j);
        }
        qsizetype operator-(const_iterator j) const
        {
            return m_index - j.m_index;
        }
        QJsonValue operator[](qsizetype j) const
        {
            return *(*this + j);
        }
        bool operator==(const const_iterator& o) const
        {
            return m_index == o.m_index;
        }
        bool operator!=(const const_iterator& o) const
        {
            return !(*this == o);
        }
        bool operator<(const const_iterator& o) const
        {
            return m_index < o.m_index;
        }
        bool operator<=(const const_iterator& o) const
        {
            return m_index <= o.m_index;
        }
        bool operator>(const const_iterator& o) const
        {
            return m_index > o.m_index;
        }
        bool operator>=(const const_iterator& o) const
        {
            return m_index >= o.m_index;
        }

      private:
        friend class QJsonArray;
        const QJsonArray* m_array;
        qsizetype         m_index;
    };
    friend class const_iterator;

    iterator begin()
    {
        detach();
        return iterator(this, 0);
    }
    const_iterator begin() const
    {
        return const_iterator(this, 0);
    }
    const_iterator constBegin() const
    {
        return const_iterator(this, 0);
    }
    const_iterator cbegin() const
    {
        return const_iterator(this, 0);
    }
    iterator end()
    {
        detach();
        return iterator(this, size());
    }
    const_iterator end() const
    {
        return const_iterator(this, size());
    }
    const_iterator constEnd() const
    {
        return const_iterator(this, size());
    }
    const_iterator cend() const
    {
        return const_iterator(this, size());
    }
    iterator insert(iterator before, const QJsonValue& value)
    {
        insert(before.m_index, value);
        return before;
    }
    iterator erase(iterator it)
    {
        removeAt(it.m_index);
        return it;
    }

    using Iterator      = iterator;
    using ConstIterator = const_iterator;

    QJsonArray  operator+(const QJsonValue& v) const;
    QJsonArray& operator+=(const QJsonValue& v)
    {
        append(v);
        return *this;
    }
    QJsonArray& operator<<(const QJsonValue& v)
    {
        append(v);
        return *this;
    }

    // STL compatibility
    void push_back(const QJsonValue& t)
    {
        append(t);
    }
    void push_front(const QJsonValue& t)
    {
        prepend(t);
    }
    void pop_front()
    {
        removeFirst();
    }
    void pop_back()
    {
        removeLast();
    }
    bool empty() const
    {
        return isEmpty();
    }
    using size_type  = qsizetype;
    using value_type = QJsonValue;

    bool operator==(const QJsonArray& other) const;
    bool operator!=(const QJsonArray& other) const
    {
        return !(*this == other);
    }

    // Defaults reproduce QJsonDocument::toJson (sorted keys impossible
    // here — an array has none — but the signature stays symmetric).
    QByteArray        toJson(QJsonDocument::JsonFormat format
                             = QJsonDocument::Indented,
                             int  indentWidth = 4,
                             bool sortKeys    = true) const;
    static QJsonArray fromJson(QByteArrayView   json,
                               QJsonParseError* error = nullptr);

    // Origin of the data (0 = hand-built/unknown, 2 = JSON parse): the
    // shared container's origin, read without detaching.
    quint8 origin() const;

  private:
    friend class QJsonValue;
    friend class QJsonValueRef;
    friend class QJsonDocument;

    // Takes over an existing container (the value/child layout).
    explicit QJsonArray(const osange::hrsd::QHrsdContainer* container);
    void detach();

    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> d;
};

}  // namespace json
}  // namespace osange

#endif  // OSANGE_QJSONARRAY_H
