// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qhrsdcontainer_p.h"
#include "qjsonreader_p.h"

#include <charconv>
#include <cstring>
#include <memory>

namespace osange
{
namespace json
{

namespace hrsd = osange::hrsd;
namespace QJsonReaderPrivate
{

namespace
{

// Mirrors Qt's nesting limit (QJsonParseError::DeepNesting).
constexpr int MaxNesting = 1024;

bool isDigit(char ch)
{
    return ch >= '0' && ch <= '9';
}

// Strict UTF-8 decode (rejects overlongs, surrogates, > U+10FFFF).
// Returns the byte length of the sequence, or -1 if invalid.
qsizetype decodeUtf8(const char* data, qsizetype avail, char32_t& cp)
{
    const auto uch = [&]() -> quint8 { return quint8(*data); }();
    if(uch < 0x80)
    {
        cp = uch;
        return 1;
    }
    quint8    b2  = 0;
    quint8    b3  = 0;
    quint8    b4  = 0;
    qsizetype len = 0;
    if(uch >= 0xC2 && uch <= 0xDF)
    {
        len = 2;
        if(avail < 2)
            return -1;
        b2 = quint8(data[1]);
        if(b2 < 0x80 || b2 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x1F) << 6) | char32_t(b2 & 0x3F);
    }
    else if(uch == 0xE0)
    {
        len = 3;
        if(avail < 3)
            return -1;
        b2 = quint8(data[1]);
        b3 = quint8(data[2]);
        if(b2 < 0xA0 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x0F) << 12) | char32_t((b2 & 0x3F) << 6)
             | char32_t(b3 & 0x3F);
    }
    else if((uch >= 0xE1 && uch <= 0xEC) || (uch >= 0xEE && uch <= 0xEF))
    {
        len = 3;
        if(avail < 3)
            return -1;
        b2 = quint8(data[1]);
        b3 = quint8(data[2]);
        if(b2 < 0x80 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x0F) << 12) | char32_t((b2 & 0x3F) << 6)
             | char32_t(b3 & 0x3F);
    }
    else if(uch == 0xED)
    {
        len = 3;
        if(avail < 3)
            return -1;
        b2 = quint8(data[1]);
        b3 = quint8(data[2]);
        // Exclude the surrogate range U+D800..U+DFFF.
        if(b2 < 0x80 || b2 > 0x9F || b3 < 0x80 || b3 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x0F) << 12) | char32_t((b2 & 0x3F) << 6)
             | char32_t(b3 & 0x3F);
    }
    else if(uch == 0xF0)
    {
        len = 4;
        if(avail < 4)
            return -1;
        b2 = quint8(data[1]);
        b3 = quint8(data[2]);
        b4 = quint8(data[3]);
        if(b2 < 0x90 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF || b4 < 0x80
           || b4 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x07) << 18) | char32_t((b2 & 0x3F) << 12)
             | char32_t((b3 & 0x3F) << 6) | char32_t(b4 & 0x3F);
    }
    else if(uch >= 0xF1 && uch <= 0xF3)
    {
        len = 4;
        if(avail < 4)
            return -1;
        b2 = quint8(data[1]);
        b3 = quint8(data[2]);
        b4 = quint8(data[3]);
        if(b2 < 0x80 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF || b4 < 0x80
           || b4 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x07) << 18) | char32_t((b2 & 0x3F) << 12)
             | char32_t((b3 & 0x3F) << 6) | char32_t(b4 & 0x3F);
    }
    else if(uch == 0xF4)
    {
        len = 4;
        if(avail < 4)
            return -1;
        b2 = quint8(data[1]);
        b3 = quint8(data[2]);
        b4 = quint8(data[3]);
        if(b2 < 0x80 || b2 > 0x8F || b3 < 0x80 || b3 > 0xBF || b4 < 0x80
           || b4 > 0xBF)
            return -1;
        cp = char32_t((uch & 0x07) << 18) | char32_t((b2 & 0x3F) << 12)
             | char32_t((b3 & 0x3F) << 6) | char32_t(b4 & 0x3F);
    }
    else
    {
        return -1;
    }
    return len;
}

void appendCodePoint(QByteArray& out, char32_t cp)
{
    if(cp < 0x80)
    {
        out.append(char(cp));
    }
    else if(cp < 0x800)
    {
        out.append(char(0xC0 | (cp >> 6)));
        out.append(char(0x80 | (cp & 0x3F)));
    }
    else if(cp < 0x10000)
    {
        out.append(char(0xE0 | (cp >> 12)));
        out.append(char(0x80 | ((cp >> 6) & 0x3F)));
        out.append(char(0x80 | (cp & 0x3F)));
    }
    else
    {
        out.append(char(0xF0 | (cp >> 18)));
        out.append(char(0x80 | ((cp >> 12) & 0x3F)));
        out.append(char(0x80 | ((cp >> 6) & 0x3F)));
        out.append(char(0x80 | (cp & 0x3F)));
    }
}

int hexValue(char ch)
{
    if(ch >= '0' && ch <= '9')
        return ch - '0';
    if(ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if(ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

class Parser
{
  public:
    Parser(const char* data, qsizetype size, QJsonParseError* error) :
          m_data(data), m_size(size), m_error(error)
    {
    }

    // Whole document: one value, optional trailing whitespace, nothing
    // else.
    QJsonValue run()
    {
        // jsonValueFromElement never adopts the root itself (it returns
        // a copy for strings, the child container for arrays/objects),
        // so the root must be freed here on success as well as failure;
        // the children it accumulated are freed with it on error paths.
        std::unique_ptr<hrsd::QHrsdContainer> root(new hrsd::QHrsdContainer);
        root->setOrigin(osange::hrsd::OriginJson);
        if(!parseValue(root.get(), 0))
            return QJsonValue(QJsonValue::Undefined);
        skipWhitespace();
        if(!m_failed && !atEnd())
            fail(QJsonParseError::GarbageAtEnd, m_pos);
        if(m_failed)
            return QJsonValue(QJsonValue::Undefined);
        if(qEnvironmentVariableIsSet("QHRSD_STATS"))
        {
            std::fprintf(
                    stderr,
                    "[qjson-stats] containers=%llu elements=%llu "
                    "children=%llu bytes=%llu\n",
                    static_cast<unsigned long long>(
                            QTomlParseStats::containers),
                    static_cast<unsigned long long>(
                            QTomlParseStats::elements),
                    static_cast<unsigned long long>(
                            QTomlParseStats::children),
                    static_cast<unsigned long long>(QTomlParseStats::bytes));
        }
        return root->jsonValueFromElement(0);
    }

  private:
    bool atEnd() const
    {
        return m_pos >= m_size;
    }
    char peek() const
    {
        Q_ASSERT(!atEnd());
        return m_data[m_pos];
    }

    void skipWhitespace()
    {
        while(!atEnd())
        {
            const char ch = peek();
            if(ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
                ++m_pos;
            else
                break;
        }
    }

    void fail(QJsonParseError::ParseError code, qsizetype offset)
    {
        m_failed        = true;
        m_error->error  = code;
        m_error->offset = offset;
    }

    bool parseValue(hrsd::QHrsdContainer* target, int depth)
    {
        if(m_failed)
            return false;
        skipWhitespace();
        if(atEnd())
        {
            fail(QJsonParseError::IllegalValue, m_pos);
            return false;
        }
        switch(peek())
        {
            case '{':
                return parseObject(target, depth);
            case '[':
                return parseArray(target, depth);
            case '"':
                return parseString(target);
            case 't':
                return parseLiteral(target, "true", QJsonValue::Bool);
            case 'f':
                return parseLiteral(target, "false", QJsonValue::Bool);
            case 'n':
                return parseLiteral(target, "null", QJsonValue::Null);
            default:
                if(peek() == '-' || isDigit(peek()))
                    return parseNumber(target);
                fail(QJsonParseError::IllegalValue, m_pos);
                return false;
        }
    }

    bool parseLiteral(hrsd::QHrsdContainer* target,
                      const char*           literal,
                      QJsonValue::Type      type)
    {
        const qsizetype start = m_pos;
        const qsizetype len   = qsizetype(qstrlen(literal));
        if(m_size - m_pos < len
           || memcmp(m_data + m_pos, literal, size_t(len)) != 0)
        {
            fail(QJsonParseError::IllegalValue, start);
            return false;
        }
        m_pos += len;
        target->appendRaw(type, literal, quint32(len));
        return true;
    }

    bool parseNull(hrsd::QHrsdContainer* target)
    {
        return parseLiteral(target, "null", QJsonValue::Null);
    }

    bool parseObject(hrsd::QHrsdContainer* target, int depth)
    {
        if(depth >= MaxNesting)
        {
            fail(QJsonParseError::DeepNesting, m_pos);
            return false;
        }
        // Owned until adopted by target (appendChild) — freed here
        // otherwise, together with the descendants parsed into it.
        std::unique_ptr<hrsd::QHrsdContainer> child(new hrsd::QHrsdContainer);
        child->setOrigin(osange::hrsd::OriginJson);
        ++m_pos;  // consume '{'
        skipWhitespace();
        if(atEnd())
        {
            fail(QJsonParseError::UnterminatedObject, m_pos);
            return false;
        }
        if(peek() == '}')
        {
            ++m_pos;
            target->appendChild(QJsonValue::Object, child.get());
            (void)child.release();
            return true;
        }
        while(true)
        {
            skipWhitespace();
            if(atEnd())
            {
                fail(QJsonParseError::UnterminatedObject, m_pos);
                return false;
            }
            if(peek() != '"')
            {
                fail(QJsonParseError::IllegalValue, m_pos);
                return false;
            }
            if(!parseString(child.get()))
                return false;
            const qsizetype keyPos = child->size() - 1;
            skipWhitespace();
            if(atEnd())
            {
                fail(QJsonParseError::UnterminatedObject, m_pos);
                return false;
            }
            if(peek() != ':')
            {
                fail(QJsonParseError::MissingNameSeparator, m_pos);
                return false;
            }
            ++m_pos;
            if(!parseValue(child.get(), depth + 1))
                return false;
            // Duplicate keys: the last value wins (mirrors Qt). Byte-only
            // lookup: no allocation, no decoding (the byte-keyed index is
            // looked up heterogeneously).
            const QByteArrayView keyView
                    = child->rawView(child->elementAt(keyPos));
            if(child->findKeyBytes(keyView) != keyPos)
            {
                // An earlier pair carries the same key: drop ours and
                // replace the earlier value.
                Element valueElement = child->elementAt(child->size() - 1);
                child->removeElementsAt(child->size() - 2, 2);
                child->setElementAt(child->findKeyBytes(keyView) + 1,
                                    valueElement);
            }
            skipWhitespace();
            if(atEnd())
            {
                fail(QJsonParseError::UnterminatedObject, m_pos);
                return false;
            }
            if(peek() == ',')
            {
                ++m_pos;
                continue;
            }
            if(peek() == '}')
            {
                ++m_pos;
                target->appendChild(QJsonValue::Object, child.get());
                (void)child.release();
                return true;
            }
            fail(QJsonParseError::MissingValueSeparator, m_pos);
            return false;
        }
    }

    bool parseArray(hrsd::QHrsdContainer* target, int depth)
    {
        if(depth >= MaxNesting)
        {
            fail(QJsonParseError::DeepNesting, m_pos);
            return false;
        }
        // Owned until adopted by target (appendChild) — freed here
        // otherwise, together with the descendants parsed into it.
        std::unique_ptr<hrsd::QHrsdContainer> child(new hrsd::QHrsdContainer);
        child->setOrigin(osange::hrsd::OriginJson);
        ++m_pos;  // consume '['
        skipWhitespace();
        if(atEnd())
        {
            fail(QJsonParseError::UnterminatedArray, m_pos);
            return false;
        }
        if(peek() == ']')
        {
            ++m_pos;
            target->appendChild(QJsonValue::Array, child.get());
            (void)child.release();
            return true;
        }
        while(true)
        {
            if(!parseValue(child.get(), depth + 1))
                return false;
            skipWhitespace();
            if(atEnd())
            {
                fail(QJsonParseError::UnterminatedArray, m_pos);
                return false;
            }
            if(peek() == ',')
            {
                ++m_pos;
                continue;
            }
            if(peek() == ']')
            {
                ++m_pos;
                target->appendChild(QJsonValue::Array, child.get());
                (void)child.release();
                return true;
            }
            fail(QJsonParseError::MissingValueSeparator, m_pos);
            return false;
        }
    }

    bool parseString(hrsd::QHrsdContainer* target)
    {
        const qsizetype start = m_pos;
        ++m_pos;  // consume '"'
        // Fast path: memchr finds the closing quote (SIMD-vectorized),
        // then a tight loop validates the span (no control characters,
        // no non-ASCII bytes). fastEnd lands on the first byte that is a
        // quote, an escape, a control or non-ASCII — the slow path takes
        // over from there, semantics unchanged.
        qsizetype fastEnd = m_pos;
        if(const void* quote
           = memchr(m_data + m_pos, '"', size_t(m_size - m_pos)))
        {
            const qsizetype len
                    = static_cast<const char*>(quote) - (m_data + m_pos);
            const char* p = m_data + m_pos;
            qsizetype   i = 0;
            for(; i < len; ++i)
            {
                const quint8 ch = quint8(p[i]);
                if(ch < 0x20 || ch >= 0x80 || ch == '\\')
                    break;
            }
            fastEnd = m_pos + i;
            if(i == len)
            {
                target->appendRaw(QJsonValue::String, p, quint32(len));
                m_pos = fastEnd + 1;
                return true;
            }
        }
        // Slow path: escapes, control characters or non-ASCII bytes.
        QByteArray decoded(m_data + m_pos, fastEnd - m_pos);
        m_pos = fastEnd;
        while(true)
        {
            if(atEnd())
            {
                fail(QJsonParseError::UnterminatedString, start);
                return false;
            }
            const char ch = peek();
            if(ch == '"')
            {
                ++m_pos;
                target->appendRaw(QJsonValue::String, decoded);
                return true;
            }
            if(ch == '\\')
            {
                const qsizetype escapeStart = m_pos;
                ++m_pos;
                if(!parseEscape(decoded, escapeStart))
                    return false;
                continue;
            }
            if(quint8(ch) < 0x20)
            {
                fail(QJsonParseError::UnterminatedString, m_pos);
                return false;
            }
            if(quint8(ch) < 0x80)
            {
                decoded.append(ch);
                ++m_pos;
                continue;
            }
            char32_t        cp = 0;
            const qsizetype len
                    = decodeUtf8(m_data + m_pos, m_size - m_pos, cp);
            if(len < 0)
            {
                fail(QJsonParseError::IllegalUTF8String, m_pos);
                return false;
            }
            decoded.append(m_data + m_pos, len);
            m_pos += len;
        }
    }

    // All escape errors point at the backslash that starts the escape.
    bool parseEscape(QByteArray& out, qsizetype escapeStart)
    {
        if(atEnd())
        {
            fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
            return false;
        }
        const char ch = peek();
        ++m_pos;
        switch(ch)
        {
            case '"':
                out.append('"');
                return true;
            case '\\':
                out.append('\\');
                return true;
            case '/':
                out.append('/');
                return true;
            case 'b':
                out.append('\b');
                return true;
            case 'f':
                out.append('\f');
                return true;
            case 'n':
                out.append('\n');
                return true;
            case 'r':
                out.append('\r');
                return true;
            case 't':
                out.append('\t');
                return true;
            case 'u':
                break;
            default:
                fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
                return false;
        }
        char32_t cp = 0;
        if(!parseHex4(cp, escapeStart))
            return false;
        if(cp >= 0xD800 && cp <= 0xDBFF)
        {
            // High surrogate: a low surrogate must follow.
            if(m_size - m_pos < 6 || m_data[m_pos] != '\\'
               || m_data[m_pos + 1] != 'u')
            {
                fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
                return false;
            }
            m_pos += 2;
            char32_t low = 0;
            if(!parseHex4(low, escapeStart))
                return false;
            if(low < 0xDC00 || low > 0xDFFF)
            {
                fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
                return false;
            }
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
        }
        else if(cp >= 0xDC00 && cp <= 0xDFFF)
        {
            // Unpaired low surrogate.
            fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
            return false;
        }
        appendCodePoint(out, cp);
        return true;
    }

    bool parseHex4(char32_t& value, qsizetype escapeStart)
    {
        if(m_size - m_pos < 4)
        {
            fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
            return false;
        }
        char32_t result = 0;
        for(int i = 0; i < 4; ++i)
        {
            const int digit = hexValue(m_data[m_pos]);
            if(digit < 0)
            {
                fail(QJsonParseError::IllegalEscapeSequence, escapeStart);
                return false;
            }
            result = (result << 4) | char32_t(digit);
            ++m_pos;
        }
        value = result;
        return true;
    }

    bool parseNumber(hrsd::QHrsdContainer* target)
    {
        const qsizetype start    = m_pos;
        bool            isDouble = false;
        if(peek() == '-')
            ++m_pos;
        if(atEnd())
        {
            fail(QJsonParseError::TerminationByNumber, start);
            return false;
        }
        if(peek() == '0')
        {
            ++m_pos;
            if(!atEnd() && isDigit(peek()))
            {
                fail(QJsonParseError::IllegalNumber, start);
                return false;
            }
        }
        else if(isDigit(peek()))
        {
            while(!atEnd() && isDigit(peek()))
                ++m_pos;
        }
        else
        {
            fail(atEnd() ? QJsonParseError::TerminationByNumber
                         : QJsonParseError::IllegalNumber,
                 start);
            return false;
        }
        if(!atEnd() && peek() == '.')
        {
            isDouble = true;
            ++m_pos;
            if(atEnd() || !isDigit(peek()))
            {
                fail(atEnd() ? QJsonParseError::TerminationByNumber
                             : QJsonParseError::IllegalNumber,
                     start);
                return false;
            }
            while(!atEnd() && isDigit(peek()))
                ++m_pos;
        }
        if(!atEnd() && (peek() == 'e' || peek() == 'E'))
        {
            isDouble = true;
            ++m_pos;
            if(!atEnd() && (peek() == '+' || peek() == '-'))
                ++m_pos;
            if(atEnd() || !isDigit(peek()))
            {
                fail(QJsonParseError::TerminationByNumber, start);
                return false;
            }
            while(!atEnd() && isDigit(peek()))
                ++m_pos;
        }
        const QByteArrayView token(m_data + start, m_pos - start);
        if(!isDouble)
        {
            qint64 integer = 0;
            const auto [ptr, ec]
                    = std::from_chars(token.begin(), token.end(), integer);
            if(ec == std::errc() && ptr == token.end())
            {
                target->appendRaw(QJsonValue::Integer, token.data(),
                                  quint32(token.size()));
                return true;
            }
            // Out of qint64 range: fall through to the double form.
        }
        double real = 0.0;
        const auto [ptr, ec]
                = std::from_chars(token.begin(), token.end(), real);
        if(ec != std::errc() || ptr != token.end())
        {
            fail(QJsonParseError::IllegalNumber, start);
            return false;
        }
        target->appendRaw(QJsonValue::Double, token.data(),
                          quint32(token.size()));
        return true;
    }

    using Element = hrsd::QHrsdContainer::Element;

    const char*      m_data;
    const qsizetype  m_size;
    qsizetype        m_pos    = 0;
    bool             m_failed = false;
    QJsonParseError* m_error;
};

}  // namespace

QJsonValue parse(QByteArrayView utf8, QJsonParseError* error)
{
    QJsonParseError  localError;
    QJsonParseError* err = error ? error : &localError;
    err->error           = QJsonParseError::NoError;
    err->offset          = 0;
    // A UTF-8 byte-order mark is skipped (mirrors Qt).
    QByteArrayView input = utf8;
    if(input.size() >= 3 && quint8(input[0]) == 0xEF
       && quint8(input[1]) == 0xBB && quint8(input[2]) == 0xBF)
    {
        input = input.sliced(3);
    }
    Parser parser(input.data(), input.size(), err);
    return parser.run();
}

}  // namespace QJsonReaderPrivate
}  // namespace json
}  // namespace osange
