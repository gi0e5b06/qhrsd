// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef OSANGE_QJSONOBJECT_H
#define OSANGE_QJSONOBJECT_H

#include "qjsonglobal.h"
#include "qjsonvalue.h"

#include <QtCore/qstringlist.h>
#include <QtCore/qvariant.h>

#include <initializer_list>
#include <memory>
#include <utility>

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

// A JSON object, mirroring Qt's QJsonObject (whose container layout
// this class shares: alternating key/value elements), with one
// deliberate divergence: entries keep INSERTION ORDER — Qt sorts keys.
class Q_JSON_EXPORT QJsonObject
{
  public:
    QJsonObject();
    QJsonObject(std::initializer_list<std::pair<QString, QJsonValue>> args);
    ~QJsonObject();

    QJsonObject(const QJsonObject& other) noexcept;
    QJsonObject& operator=(const QJsonObject& other) noexcept;

    static QJsonObject fromVariantMap(const QVariantMap& map);
    static QJsonObject fromVariantHash(const QVariantHash& map);
    QVariantMap        toVariantMap() const;
    QVariantHash       toVariantHash() const;

    QStringList keys() const;
    qsizetype   size() const;
    qsizetype   count() const
    {
        return size();
    }
    qsizetype length() const
    {
        return size();
    }
    bool isEmpty() const;

    QJsonValue value(const QString& key) const;
    QJsonValue value(QStringView key) const;
    QJsonValue operator[](const QString& key) const;
    QJsonValue operator[](QStringView key) const
    {
        return value(key);
    }
    QJsonValueRef operator[](const QString& key);
    QJsonValueRef operator[](QStringView key);

    void       remove(const QString& key);
    void       remove(QStringView key);
    QJsonValue take(const QString& key);
    QJsonValue take(QStringView key);
    bool       contains(const QString& key) const;
    bool       contains(QStringView key) const;

    // Positional access to the pairs (insertion order).
    QString    keyAt(qsizetype i) const;
    QJsonValue valueAt(qsizetype i) const;
    void       setValueAt(qsizetype i, const QJsonValue& value);

    void swap(QJsonObject& other) noexcept
    {
        qSwap(d, other.d);
    }

    class const_iterator;

    // The index of an iterator is a PAIR index; the value slot of pair
    // i is element 2i+1.
    class iterator
    {
      public:
        using iterator_category = std::random_access_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = QJsonValue;
        using reference         = QJsonValueRef;
        using pointer           = QJsonValueRef*;

        iterator() : m_object(nullptr), m_index(0)
        {
        }
        iterator(QJsonObject* object, qsizetype index) :
              m_object(object), m_index(index)
        {
        }

        QString key() const
        {
            return m_object->keyAt(m_index);
        }
        QJsonValueRef value() const
        {
            return QJsonValueRef(m_object, 2 * m_index + 1);
        }
        QJsonValueRef operator*() const
        {
            return value();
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
            return iterator(m_object, m_index + j);
        }
        iterator operator-(qsizetype j) const
        {
            return iterator(m_object, m_index - j);
        }
        qsizetype operator-(iterator j) const
        {
            return m_index - j.m_index;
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
        friend class QJsonObject;
        friend class const_iterator;
        QJsonObject* m_object;
        qsizetype    m_index;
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

        const_iterator() : m_object(nullptr), m_index(0)
        {
        }
        explicit const_iterator(const QJsonObject* object, qsizetype index) :
              m_object(object), m_index(index)
        {
        }
        const_iterator(const iterator& o) :
              m_object(o.m_object), m_index(o.m_index)
        {
        }

        QString key() const
        {
            return m_object->keyAt(m_index);
        }
        QJsonValue value() const
        {
            return m_object->valueAt(m_index);
        }
        QJsonValue operator*() const
        {
            return value();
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
            return const_iterator(m_object, m_index + j);
        }
        const_iterator operator-(qsizetype j) const
        {
            return const_iterator(m_object, m_index - j);
        }
        qsizetype operator-(const_iterator j) const
        {
            return m_index - j.m_index;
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
        friend class QJsonObject;
        const QJsonObject* m_object;
        qsizetype          m_index;
    };
    friend class const_iterator;

    // Iterates over the key/value pairs, yielding QPair<QString,
    // QJsonValue> (mirrors Qt's key_value_iterator).
    class key_value_iterator
    {
      public:
        explicit key_value_iterator(iterator it) : m_it(it)
        {
        }

        QPair<QString, QJsonValue> operator*() const
        {
            return {m_it.key(), m_it.value()};
        }
        key_value_iterator& operator++()
        {
            ++m_it;
            return *this;
        }
        key_value_iterator operator++(int)
        {
            key_value_iterator n = *this;
            ++m_it;
            return n;
        }
        bool operator==(const key_value_iterator& o) const
        {
            return m_it == o.m_it;
        }
        bool operator!=(const key_value_iterator& o) const
        {
            return m_it != o.m_it;
        }

      private:
        iterator m_it;
    };

    class KeyValueRange
    {
      public:
        explicit KeyValueRange(QJsonObject& object) : m_object(object)
        {
        }

        key_value_iterator begin()
        {
            return key_value_iterator(m_object.begin());
        }
        key_value_iterator end()
        {
            return key_value_iterator(m_object.end());
        }

      private:
        QJsonObject& m_object;
    };

    class ConstKeyValueRange
    {
      public:
        explicit ConstKeyValueRange(const QJsonObject& object) :
              m_object(&object)
        {
        }
        // Range over a temporary: it owns the object (as in Qt 6.10).
        explicit ConstKeyValueRange(
                std::shared_ptr<const QJsonObject> owner) :
              m_owner(std::move(owner)), m_object(m_owner.get())
        {
        }

        const_iterator begin() const
        {
            return m_object->begin();
        }
        const_iterator end() const
        {
            return m_object->end();
        }

      private:
        std::shared_ptr<const QJsonObject> m_owner;
        const QJsonObject*                 m_object;
    };

    key_value_iterator keyValueBegin()
    {
        return key_value_iterator(begin());
    }
    key_value_iterator keyValueEnd()
    {
        return key_value_iterator(end());
    }

    KeyValueRange asKeyValueRange() &
    {
        return KeyValueRange(*this);
    }
    ConstKeyValueRange asKeyValueRange() const&
    {
        return ConstKeyValueRange(*this);
    }
    // A temporary is captured by the range: the loop never reads a
    // destroyed object.
    ConstKeyValueRange asKeyValueRange() &&
    {
        return ConstKeyValueRange(
                std::make_shared<const QJsonObject>(std::move(*this)));
    }
    ConstKeyValueRange asKeyValueRange() const&&
    {
        return ConstKeyValueRange(std::make_shared<const QJsonObject>(*this));
    }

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
    iterator erase(iterator it);

    using Iterator      = iterator;
    using ConstIterator = const_iterator;

    iterator find(const QString& key)
    {
        return find(QStringView(key));
    }
    iterator       find(QStringView key);
    const_iterator find(const QString& key) const
    {
        return constFind(QStringView(key));
    }
    const_iterator find(QStringView key) const
    {
        return constFind(key);
    }
    const_iterator constFind(const QString& key) const
    {
        return constFind(QStringView(key));
    }
    const_iterator constFind(QStringView key) const;

    // Inserts or replaces; returns an iterator to the pair.
    iterator insert(const QString& key, const QJsonValue& value)
    {
        return insert(QStringView(key), value);
    }
    iterator insert(QStringView key, const QJsonValue& value);

    using key_type    = QString;
    using mapped_type = QJsonValue;
    using size_type   = qsizetype;

    bool empty() const
    {
        return isEmpty();
    }

    bool operator==(const QJsonObject& other) const;
    bool operator!=(const QJsonObject& other) const
    {
        return !(*this == other);
    }

    // Defaults reproduce QJsonDocument::toJson byte for byte (sorted
    // keys, 4-space indent). sortKeys = false keeps the insertion order.
    QByteArray         toJson(QJsonDocument::JsonFormat format
                              = QJsonDocument::Indented,
                              int  indentWidth = 4,
                              bool sortKeys    = true) const;
    static QJsonObject fromJson(QByteArrayView   json,
                                QJsonParseError* error = nullptr);

    // Origin of the data (0 = hand-built/unknown, 2 = JSON parse): the
    // shared container's origin, read without detaching.
    quint8 origin() const;

  private:
    friend class QJsonValue;
    friend class QJsonValueRef;
    friend class QJsonDocument;

    // Takes over an existing container (the value/child layout).
    explicit QJsonObject(const osange::hrsd::QHrsdContainer* container);
    void detach();

    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> d;
};

}  // namespace json
}  // namespace osange

#endif  // OSANGE_QJSONOBJECT_H
