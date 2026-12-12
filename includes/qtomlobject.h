// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLOBJECT_H
#define QTOMLOBJECT_H

#include "qtomlglobal.h"
#include "qtomlvalue.h"

#include <QtCore/qanystringview.h>
#include <QtCore/qcomparehelpers.h>
#include <QtCore/qhash.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qvariant.h>

#include <iterator>
#include <memory>

namespace osange
{
namespace hrsd
{
class QHrsdContainer;
}
namespace toml
{

//! An insertion-ordered TOML table, mirroring the API style of QJsonObject.
//!
//! Backed by a shared QHrsdContainer whose elements alternate key
//! (String) and value (copies are reference-counted and detach on write,
//! like QJsonObject).
class Q_TOML_EXPORT QTomlObject
{
  public:
    // Proxy iterator over the members (position i = member index; the
    // container slots are 2i for the key and 2i+1 for the value).
    class iterator
    {
      public:
        using difference_type = qsizetype;
        using value_type      = QTomlValueRef;

        iterator() = default;
        // The key is read-only: renaming a key through the iterator would
        // corrupt the table's index (QJsonObject gives the same guarantee
        // through QJsonValueRef).
        QString        key() const;
        QTomlValueRef  value() const;
        QTomlValueRef  operator*() const;
        QTomlValueRef* operator->() const;
        iterator(const iterator& other) = default;
        iterator& operator=(const iterator& other);
        iterator& operator++();
        iterator  operator++(int);
        bool      operator==(const iterator& other) const;
        bool      operator!=(const iterator& other) const;

      private:
        friend class QTomlObject;
        iterator(class QTomlObject* object, qsizetype member);
        QTomlObject*          m_object = nullptr;
        qsizetype             m_member = 0;
        mutable QTomlValueRef m_ref
                = QTomlValueRef(m_object, 2 * m_member + 1);
    };

    class const_iterator
    {
      public:
        using difference_type = qsizetype;
        using value_type      = QTomlValue;
        using reference       = QTomlValue;  // by value: no dangling cache

        const_iterator() = default;
        const_iterator(const iterator& it);
        QString           key() const;
        QTomlValue        value() const;
        QTomlValue        operator*() const;
        const QTomlValue* operator->() const;
        const_iterator&   operator++();
        const_iterator    operator++(int);
        bool              operator==(const const_iterator& other) const;
        bool              operator!=(const const_iterator& other) const;

      private:
        friend class QTomlObject;
        const_iterator(const class QTomlObject* object, qsizetype member);
        const QTomlObject* m_object = nullptr;
        qsizetype          m_member = 0;
        mutable QTomlValue m_value;
    };

    // Mirrors QJsonObject::keyValueBegin / asKeyValueRange: iterating over
    // the members as key/value pairs. Structured bindings work:
    //   for (auto [key, value] : object.asKeyValueRange()) ...
    // (the key is a QString copy; the value a writable proxy.)
    struct KeyValueRef
    {
        QString       key;
        QTomlValueRef value;
    };
    struct ConstKeyValueRef
    {
        QString    key;
        QTomlValue value;
    };

    class key_value_iterator
    {
      public:
        using iterator_category = std::forward_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = KeyValueRef;

        key_value_iterator() = default;
        KeyValueRef         operator*() const;
        key_value_iterator& operator++();
        key_value_iterator  operator++(int);
        bool                operator==(const key_value_iterator& other) const;
        bool                operator!=(const key_value_iterator& other) const;

      private:
        friend class QTomlObject;
        key_value_iterator(class QTomlObject* object, qsizetype member);
        QTomlObject* m_object = nullptr;
        qsizetype    m_member = 0;
    };

    class const_key_value_iterator
    {
      public:
        using iterator_category = std::forward_iterator_tag;
        using difference_type   = qsizetype;
        using value_type        = ConstKeyValueRef;

        const_key_value_iterator() = default;
        ConstKeyValueRef          operator*() const;
        const_key_value_iterator& operator++();
        const_key_value_iterator  operator++(int);
        bool operator==(const const_key_value_iterator& other) const;
        bool operator!=(const const_key_value_iterator& other) const;

        const_key_value_iterator(const key_value_iterator& it);

      private:
        friend class QTomlObject;
        const_key_value_iterator(const class QTomlObject* object,
                                 qsizetype                member);
        const QTomlObject* m_object = nullptr;
        qsizetype          m_member = 0;
    };

    class KeyValueRange
    {
      public:
        explicit KeyValueRange(class QTomlObject* object, qsizetype count) :
              m_object(object), m_count(count)
        {
        }
        key_value_iterator begin() const
        {
            return key_value_iterator{m_object, 0};
        }
        key_value_iterator end() const
        {
            return key_value_iterator{m_object, m_count};
        }

      private:
        QTomlObject* m_object;
        qsizetype    m_count;
    };

    class ConstKeyValueRange
    {
      public:
        explicit ConstKeyValueRange(const QTomlObject* object,
                                    qsizetype          count) :
              m_object(object), m_count(count)
        {
        }
        // Range over a temporary: it owns the object (as in Qt 6.10).
        explicit ConstKeyValueRange(std::shared_ptr<const QTomlObject> owner,
                                    qsizetype count) :
              m_owner(std::move(owner)), m_object(m_owner.get()),
              m_count(count)
        {
        }
        const_key_value_iterator begin() const
        {
            return const_key_value_iterator{m_object, 0};
        }
        const_key_value_iterator end() const
        {
            return const_key_value_iterator{m_object, m_count};
        }

      private:
        std::shared_ptr<const QTomlObject> m_owner;
        const QTomlObject*                 m_object;
        qsizetype                          m_count;
    };

    QTomlObject();
    QTomlObject(const QTomlObject& other);
    QTomlObject& operator=(const QTomlObject& other);
    ~QTomlObject();

    // Container type aliases, mirroring QJsonObject.
    using key_type    = QString;
    using mapped_type = QTomlValue;
    using size_type   = qsizetype;

    void insert(QStringView key, const QTomlValue& value);
    void remove(QStringView key);
    // Mirrors QJsonObject::take: removes the key and returns its value
    // (Undefined if the key is absent).
    QTomlValue take(QStringView key);
    QTomlValue value(QStringView key) const;
    QTomlValue operator[](QStringView key) const;
    // Mirrors QJsonObject::operator[] (non-const): returns a proxy to the
    // value, inserting Undefined if the key is absent.
    QTomlValueRef operator[](QStringView key);

    bool contains(QStringView key) const;
    void clear();

    qsizetype   size() const;
    qsizetype   count() const;
    qsizetype   length() const;
    bool        isEmpty() const;
    bool        empty() const;
    QStringList keys() const;

    // Mirrors QJsonObject::find / constFind: end() if the key is absent.
    iterator       find(QStringView key);
    const_iterator constFind(QStringView key) const;

    // Mirrors QJsonObject::erase: removes the member at it and returns an
    // iterator to the next member.
    iterator erase(iterator it);

    // Mirrors QJsonObject::keyAt / valueAt / setValueAt / removeAt:
    // access the members by position in insertion order (the Qt 6
    // compatibility API, kept for parity; positions are 0-based and must
    // be valid, like in Qt).
    QString keyAt(qsizetype i) const;
    // No-allocation twin of keyAt (like QTomlValue::toStringView): the
    // view points into the shared byteData and stays valid until the
    // table is modified.
    QAnyStringView keyView(qsizetype i) const;
    QTomlValue     valueAt(qsizetype i) const;
    void           setValueAt(qsizetype i, const QTomlValue& value);
    void           removeAt(qsizetype i);

    iterator       begin();
    iterator       end();
    const_iterator begin() const;
    const_iterator end() const;
    const_iterator cbegin() const;
    const_iterator cend() const;
    const_iterator constBegin() const;
    const_iterator constEnd() const;

    key_value_iterator       keyValueBegin();
    key_value_iterator       keyValueEnd();
    const_key_value_iterator keyValueBegin() const;
    const_key_value_iterator keyValueEnd() const;
    const_key_value_iterator constKeyValueBegin() const;
    const_key_value_iterator constKeyValueEnd() const;
    KeyValueRange            asKeyValueRange() &;
    ConstKeyValueRange       asKeyValueRange() const&;
    ConstKeyValueRange       asKeyValueRange() &&;
    ConstKeyValueRange       asKeyValueRange() const&&;

    // Values converted to a QVariant (QVariantMap, sorted keys).
    QVariant toVariant() const;

    // Mirrors QJsonObject::toVariantMap / toVariantHash /
    // fromVariantMap / fromVariantHash. Like toVariant(), the keys of the
    // resulting map are sorted alphabetically (the insertion order is not
    // representable in a QVariant); fromVariantMap keeps the iteration
    // order of the map/hash.
    QVariantMap  toVariantMap() const;
    QVariantHash toVariantHash() const;

    // Builds a table from a QVariantMap/QVariantHash (recursive).
    static QTomlObject fromVariant(const QVariant& variant);
    static QTomlObject fromVariantMap(const QVariantMap& map);
    static QTomlObject fromVariantHash(const QVariantHash& hash);

    // Origin of the data (0 = hand-built/unknown, 1 = TOML parse): the
    // shared container's origin, read without detaching.
    quint8 origin() const;

    void swap(QTomlObject& other) noexcept
    {
        m_container.swap(other.m_container);
    }

  private:
    // Mirrors QJsonObject: equality through hidden friends and the Qt
    // compare helpers, including the cross-type Object == Value comparison.
    friend Q_TOML_EXPORT bool comparesEqual(const QTomlObject& lhs,
                                            const QTomlObject& rhs);
    friend bool comparesEqual(const QTomlObject& lhs, const QTomlValue& rhs)
    {
        return comparesEqual(lhs, rhs.toObject());
    }
    Q_DECLARE_EQUALITY_COMPARABLE_NON_NOEXCEPT(QTomlObject)
    Q_DECLARE_EQUALITY_COMPARABLE_NON_NOEXCEPT(QTomlObject, QTomlValue)
    friend class QTomlValue;
    friend class QTomlValueRef;
    friend class QTomlWriter;  // writes the container bytes directly

    // Wraps (shares) an existing container, without detaching.
    explicit QTomlObject(
            QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> c);

    const osange::hrsd::QHrsdContainer* container() const;
    osange::hrsd::QHrsdContainer&       writableContainer();

    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> m_container;
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLOBJECT_H
