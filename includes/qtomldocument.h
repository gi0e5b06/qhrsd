// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLDOCUMENT_H
#define QTOMLDOCUMENT_H

#include "qtomlglobal.h"
#include "qtomlobject.h"
#include "qtomlparseerror.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qcomparehelpers.h>
#include <QtCore/qstring.h>
#include <QtCore/qvariant.h>

#include <utility>

namespace osange
{
namespace toml
{

//! A TOML document, mirroring the API style of QJsonDocument.
class Q_TOML_EXPORT QTomlDocument
{
  public:
    // Mirrors QJsonDocument::JsonFormat. The parameter is currently
    // IGNORED: TOML has a single canonical output form (kept for API
    // parity; a compact form would need quoting every key).
    enum TomlFormat
    {
        Indented,
        Compact
    };

    QTomlDocument();
    explicit QTomlDocument(const QTomlObject& table);

    static QTomlDocument fromToml(QStringView      toml,
                                  QTomlParseError* error = nullptr);

    // Strictly decodes UTF-8 bytes (any invalid byte, including a truncated
    // sequence at the end of the data, is an error) then parses. A leading
    // BOM is ignored; a BOM elsewhere is a syntax error. The decoded text
    // can be retrieved via *decoded for line/column reporting. A decoding
    // failure is reported as QTomlParseError::InvalidUtf8.
    static QTomlDocument fromUtf8(const QByteArray& data,
                                  QTomlParseError*  error   = nullptr,
                                  QString*          decoded = nullptr);

    // Root table as a QVariant (QVariantMap, sorted keys); a null document
    // gives an invalid QVariant.
    QVariant toVariant() const;

    // Builds a document from a QVariantMap/QVariantHash (recursive);
    // anything but a table gives a null document.
    static QTomlDocument fromVariant(const QVariant& variant);

    QTomlArray array() const = delete;

    bool isArray() const;
    bool isNull() const;
    bool isEmpty() const;
    bool isObject() const;

    QTomlObject object() const;
    void        setObject(const QTomlObject& table);

    // Mirrors QJsonDocument::setArray: the TOML root is always a table.
    void setArray(const QTomlArray& array) = delete;

    // Mirrors QJsonDocument::operator[] (since 6.9): the value at the
    // root table's key (Undefined if absent or on a null document).
    QTomlValue operator[](QStringView key) const;
    // The TOML root is always a table: positional indexing is meaningless
    // (mirrors array() = delete).
    QTomlValue operator[](qsizetype index) const = delete;

    // format is currently IGNORED: TOML has a single canonical output
    // form (kept for API parity; a compact form would need quoting every
    // key). sortKeys sorts the entries of every table, sub-table headers
    // keeping the document order; the default keeps the insertion order.
    QString toToml(TomlFormat format = Indented, bool sortKeys = false) const;
    QByteArray toUtf8(TomlFormat format   = Indented,
                      bool       sortKeys = false) const;

    // Mirrors QJsonDocument::swap.
    void swap(QTomlDocument& other) noexcept
    {
        m_table.swap(other.m_table);
        std::swap(m_null, other.m_null);
    }

  private:
    // Mirrors QJsonDocument: equality through hidden friends and the Qt
    // compare helpers.
    friend Q_TOML_EXPORT bool
            comparesEqual(const QTomlDocument& lhs,
                          const QTomlDocument& rhs) noexcept;
    Q_DECLARE_EQUALITY_COMPARABLE(QTomlDocument)

    QTomlObject m_table;
    bool        m_null;
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLDOCUMENT_H
