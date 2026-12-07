// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomldocument.h"

#include "qtomlparser_p.h"
#include "qtomlwriter_p.h"

#include <QtCore/qstringconverter.h>

namespace osange
{
namespace toml
{

namespace hrsd = osange::hrsd;

using namespace Qt::StringLiterals;

QTomlDocument::QTomlDocument() : m_null(true)
{
}

QTomlDocument::QTomlDocument(const QTomlObject& table) :
      m_table(table), m_null(false)
{
}

QTomlDocument QTomlDocument::fromToml(QStringView      toml,
                                      QTomlParseError* error)
{
    QTomlParseError  localError;
    QTomlParseError* target = error ? error : &localError;
    target->error           = QTomlParseError::NoError;
    target->offset          = -1;
    const QTomlObject table = QTomlParser::parse(toml, target);
    QTomlDocument     document;
    if(target->error == QTomlParseError::NoError)
    {
        document.m_table = table;
        document.m_null  = false;
    }
    return document;
}

QTomlDocument QTomlDocument::fromUtf8(const QByteArray& data,
                                      QTomlParseError*  error,
                                      QString*          decoded)
{
    QTomlParseError  localError;
    QTomlParseError* target = error ? error : &localError;
    target->error           = QTomlParseError::NoError;
    target->offset          = -1;
    if(decoded)
        decoded->clear();
    // A single leading BOM is stripped before parsing (a following BOM
    // is an error); U+FEFF elsewhere is invalid content that the parser
    // rejects. The parser validates UTF-8 strictly itself (an invalid
    // byte is InvalidUtf8, not a replacement) and reads the bytes
    // directly: no QString decode on this path. Error offsets are byte
    // offsets in the BOM-stripped view.
    QByteArrayView view(data);
    if(view.startsWith(QByteArrayView("\xEF\xBB\xBF", 3)))
    {
        view = view.sliced(3);
        if(view.startsWith(QByteArrayView("\xEF\xBB\xBF", 3)))
        {
            target->error  = QTomlParseError::InvalidUtf8;
            target->offset = 3;
            return QTomlDocument();
        }
    }
    if(decoded)
    {
        // The decoded text is only produced when the caller asks for it
        // (the tools use it for error line/column only); the parse
        // itself never needs it.
        QStringDecoder decoder(QStringConverter::Utf8,
                               QStringConverter::Flag::Stateless);
        *decoded = decoder.decode(view);
        if(decoder.hasError())
        {
            target->error  = QTomlParseError::InvalidUtf8;
            target->offset = 0;
            return QTomlDocument();
        }
    }
    const QTomlObject table = QTomlParser::parseBytes(view, target);
    QTomlDocument     document;
    if(target->error == QTomlParseError::NoError)
    {
        document.m_table = table;
        document.m_null  = false;
    }
    return document;
}

bool QTomlDocument::isArray() const
{
    return false;
}

bool QTomlDocument::isNull() const
{
    return m_null;
}

bool QTomlDocument::isEmpty() const
{
    return m_null || m_table.isEmpty();
}

bool QTomlDocument::isObject() const
{
    return !m_null;
}

QTomlObject QTomlDocument::object() const
{
    return m_table;
}

void QTomlDocument::setObject(const QTomlObject& table)
{
    m_table = table;
    m_null  = false;
}

QTomlValue QTomlDocument::operator[](QStringView key) const
{
    return m_table.value(key);
}

QString QTomlDocument::toToml(TomlFormat format, bool sortKeys) const
{
    // format is ignored: single canonical TOML output form (API parity).
    Q_UNUSED(format);
    if(m_null)
        return QString();
    return QTomlWriter::write(m_table, sortKeys);
}

QByteArray QTomlDocument::toUtf8(TomlFormat format, bool sortKeys) const
{
    Q_UNUSED(format);  // the canonical writer has a single layout
    return QTomlWriter::writeBytes(m_table, sortKeys);
}

QVariant QTomlDocument::toVariant() const
{
    if(m_null)
        return QVariant();
    return m_table.toVariant();
}

QTomlDocument QTomlDocument::fromVariant(const QVariant& variant)
{
    const QTomlObject table = QTomlObject::fromVariant(variant);
    if(table.isEmpty() && variant.userType() != QMetaType::QVariantMap
       && variant.userType() != QMetaType::QVariantHash)
        return QTomlDocument();
    QTomlDocument document;
    document.m_table = table;
    document.m_null  = false;
    return document;
}

bool comparesEqual(const QTomlDocument& lhs,
                   const QTomlDocument& rhs) noexcept
{
    if(lhs.m_null != rhs.m_null)
        return false;
    return lhs.m_null || lhs.m_table == rhs.m_table;
}

}  // namespace toml
}  // namespace osange