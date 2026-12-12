// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qhrsdcontainer_p.h"
#include "qtomlparser_p.h"
#include "qtomlvalue.h"

#include <QtCore/qbytearray.h>

#include <charconv>
#include <cstdio>
#include <cstring>
#include <deque>

namespace osange
{
namespace toml
{

namespace hrsd = osange::hrsd;

using namespace Qt::StringLiterals;

// Hidden friend of QTomlValue, declared here so the parser can convert a
// finished container element without going through the public handles.
Q_TOML_EXPORT QTomlValue QTomlValueFromElement(
        const hrsd::QHrsdContainer& container, qsizetype index);

namespace
{

// Parsed leaf value. Scalars carry their binary payload straight away (no
// QTomlValue allocation); strings either point into the source buffer
// (zero-copy slice) or own their rebuilt bytes (escapes / CRLF); dates
// keep their canonical text; inline tables are converted to their own
// container as soon as they are parsed.
struct ParsedValue
{
    enum class Kind
    {
        None,
        Scalar,       // Boolean / Integer / Float: payload in bits
        Text,         // String / date-time / date / time
        InlineTable,  // table already built into its own container
        Array
    };

    Kind             kind = Kind::None;
    QTomlValue::Type type = QTomlValue::Undefined;
    quint64          bits = 0;            // Scalar payload
    QString          text;                // dates/times
    const char*      slice    = nullptr;  // source
    qsizetype        sliceLen = 0;
    QByteArray       utf8;  // rebuilt strings
    QExplicitlySharedDataPointer<hrsd::QHrsdContainer> table;  // InlineTable
    QList<ParsedValue>                                 items;  // Array
};

static quint64 doubleBits(double real)
{
    static_assert(sizeof(real) == sizeof(quint64));
    quint64 bits = 0;
    std::memcpy(&bits, &real, sizeof(bits));
    return bits;
}

static double bitsDouble(quint64 bits)
{
    double real = 0.0;
    std::memcpy(&real, &bits, sizeof(real));
    return real;
}

// Parse-time kind of one entry of a table under construction. The
// metadata lives in the parser (not in the container): it drives the TOML
// definition rules (duplicate keys, table redefinition, inline-table
// closure, array-of-tables descent) and is dropped with the parser.
namespace EntryKind
{
constexpr quint8 Value         = 0;  // plain value (scalar/text/array/inline)
constexpr quint8 TableImplicit = 1;  // created by a header path ([a.b] → a)
constexpr quint8 TableDotted   = 2;  // created by a dotted key (a.b = …)
constexpr quint8 TableExplicit = 3;  // defined by [header]
constexpr quint8 TableInline   = 4;  // inline table: closed for extension
constexpr quint8 ArrayTables   = 5;  // array of tables ([[header]])
}  // namespace EntryKind

// Per-table parse metadata, parallel to the container's key/value pairs
// (one kind per entry). Wide tables (>= BigTable entries) lazily build one
// QHash — the container's own key index cannot be used while parsing,
// since every append drops it.
struct TableMeta
{
    QVector<quint8>              kinds;
    QHash<QByteArray, qsizetype> lookup;
    static constexpr qsizetype   BigTable = 32;
};

bool isHSpace(uchar c)
{
    return c == ' ' || c == '\t';
}

bool isDigit(uchar c)
{
    return c >= '0' && c <= '9';
}

bool isHexDigit(uchar c)
{
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool isBareKeyChar(uchar c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || isDigit(c)
           || c == '_' || c == '-';
}

bool isOctDigit(uchar c)
{
    return c >= '0' && c <= '7';
}

bool isBinDigit(uchar c)
{
    return c == '0' || c == '1';
}

bool isTokenBoundary(uchar c)
{
    return c == 0 || isHSpace(c) || c == '\n' || c == '\r' || c == ','
           || c == ']' || c == '}' || c == '#';
}

// UTF-8 encoding of one scalar value (never a surrogate: the escapes
// reject them).
void appendCodePointUtf8(QByteArray& out, char32_t cp)
{
    if(cp < 0x80)
    {
        out += char(cp);
    }
    else if(cp < 0x800)
    {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    }
    else if(cp < 0x10000)
    {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
    else
    {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

// Key interning on UTF-8 bytes: canonical keys live in a deque (stable
// addresses), the hash maps content to index. Qt 6.10 QHash supports
// lookup by QByteArrayView, so a hit costs no allocation; a miss builds
// the canonical QByteArray once. The cap bounds the worst case (all keys
// distinct); past it, keys get their own instance (content comparisons
// still detect duplicates).
class KeyPool
{
  public:
    const QByteArray* intern(const char* p, qsizetype len)
    {
        const auto it = m_pool.constFind(QByteArrayView(p, len));
        if(it != m_pool.constEnd())
        {
            ++QTomlParseStats::keyHits;
            return &m_canonical[it.value()];
        }
        ++QTomlParseStats::keyMisses;
        QByteArray bytes(p, len);
        m_canonical.emplace_back(std::move(bytes));
        const quint32 index = quint32(m_canonical.size() - 1);
        if(m_canonical.size() <= MaxInternedKeys)
            m_pool.insert(m_canonical.back(), index);
        return &m_canonical.back();
    }

    static constexpr qsizetype MaxInternedKeys = 65536;

  private:
    QHash<QByteArray, quint32> m_pool;
    std::deque<QByteArray>     m_canonical;
};

// A parsed string: either a zero-copy slice of the source buffer or the
// rebuilt bytes (escapes, CRLF normalization, quote tricks).
struct StringResult
{
    bool       sliced = false;
    qsizetype  begin  = 0;
    qsizetype  len    = 0;
    QByteArray bytes;
};

class Parser
{
  public:
    Parser(const char* data, qsizetype size) : m_data(data), m_size(size)
    {
    }

    QTomlObject run(QTomlParseError* error)
    {
        if(!validateUtf8())
        {
            if(error)
            {
                error->error  = m_code;
                error->offset = int(m_errorOffset);
            }
            return {};
        }
        // The root table is built directly in its container; the parser
        // holds one reference so a failed parse releases the whole tree.
        auto* root = new hrsd::QHrsdContainer;
        root->setOrigin(hrsd::OriginToml);
        m_root                        = root;
        hrsd::QHrsdContainer* current = root;
        while(!m_failed)
        {
            skipWsCommentsNewlines();
            if(atEnd())
                break;
            if(peek() == '[')
                parseTableHeader(&current);
            else
                parseKeyValueInto(current, true, 0);
        }
        QTomlObject result;
        if(!m_failed)
        {
            // One Object element wrapping the root container; toObject()
            // shares it as the object's own container.
            hrsd::QHrsdContainer wrapper;
            wrapper.appendChild(QTomlValue::Object, m_root.constData());
            result = QTomlValueFromElement(wrapper, 0).toObject();
        }
        // On success the tree is shared with the result; on failure this
        // releases every container built so far.
        m_root = nullptr;
        if(qEnvironmentVariableIsSet("QHRSD_STATS"))
        {
            std::fprintf(
                    stderr,
                    "[qhrsd-stats] chars=%lld containers=%llu elements=%llu "
                    "children=%llu bytes=%llu hashInserts=%llu "
                    "keyHits=%llu keyMisses=%llu\n",
                    static_cast<long long>(m_size),
                    static_cast<unsigned long long>(
                            QTomlParseStats::containers),
                    static_cast<unsigned long long>(
                            QTomlParseStats::elements),
                    static_cast<unsigned long long>(
                            QTomlParseStats::children),
                    static_cast<unsigned long long>(QTomlParseStats::bytes),
                    static_cast<unsigned long long>(
                            QTomlParseStats::hashInserts),
                    static_cast<unsigned long long>(QTomlParseStats::keyHits),
                    static_cast<unsigned long long>(
                            QTomlParseStats::keyMisses));
        }
        if(error)
        {
            error->error  = m_code;
            error->offset = int(m_errorOffset);
        }
        return result;
    }

    QTomlValue runValue(QTomlParseError* error)
    {
        if(!validateUtf8())
        {
            if(error)
            {
                error->error  = m_code;
                error->offset = int(m_errorOffset);
            }
            return {};
        }
        skipHSpaces();
        ParsedValue value;
        if(!parseValue(value, 0))
        {
            if(error)
            {
                error->error  = m_code;
                error->offset = int(m_errorOffset);
            }
            return {};
        }
        skipHSpaces();
        if(!atEnd())
            fail(QTomlParseError::TrailingGarbage);
        QTomlValue result;
        if(!m_failed)
        {
            hrsd::QHrsdContainer holder;
            appendValueElement(holder, value);
            result = QTomlValueFromElement(holder, 0);
        }
        if(error)
        {
            error->error  = m_code;
            error->offset = int(m_errorOffset);
        }
        return m_failed ? QTomlValue() : result;
    }

  private:
    // Nesting cap for values and for the parts of one key path: every
    // later tree walk (writer, equality, conversions) stays shallow.
    static constexpr qsizetype MaxDepth = 128;

    uchar peek(qsizetype ahead = 0) const
    {
        const qsizetype i = m_pos + ahead;
        return i < m_size ? uchar(m_data[i]) : uchar(0);
    }

    bool atEnd() const
    {
        return m_pos >= m_size;
    }

    bool fail(QTomlParseError::ParseError code)
    {
        if(m_failed)
            return false;
        m_failed      = true;
        m_code        = code;
        m_errorOffset = int(m_pos);
        return false;
    }

    bool failCode(QTomlParseError::ParseError code, qsizetype offset)
    {
        if(m_failed)
            return false;
        m_failed      = true;
        m_code        = code;
        m_errorOffset = int(offset);
        return false;
    }

    // Pre-scan: strict UTF-8 validation plus the TOML control-character
    // rule (no control except tab, newline and CRLF; DEL included). The
    // parser can then treat any byte >= 0x80 as plain content.
    bool validateUtf8()
    {
        qsizetype i = 0;
        while(i < m_size)
        {
            const uchar c = uchar(m_data[i]);
            if(c < 0x80)
            {
                if(c == '\r')
                {
                    if(i + 1 >= m_size || m_data[i + 1] != '\n')
                        return failCode(QTomlParseError::InvalidCharacter, i);
                    ++i;  // skip the LF of the CRLF
                    continue;
                }
                if((c < 0x20 && c != '\t' && c != '\n') || c == 0x7F)
                    return failCode(QTomlParseError::InvalidCharacter, i);
                ++i;
                continue;
            }
            qsizetype len = 0;
            uchar     lo  = 0x80;
            uchar     hi  = 0xBF;
            bool      bad = false;
            if(c >= 0xC2 && c <= 0xDF)
                len = 2;
            else if(c == 0xE0)
            {
                len = 3;
                lo  = 0xA0;
            }
            else if((c >= 0xE1 && c <= 0xEC) || c == 0xEE || c == 0xEF)
                len = 3;
            else if(c == 0xED)
            {
                len = 3;
                hi  = 0x9F;
            }
            else if(c == 0xF0)
            {
                len = 4;
                lo  = 0x90;
            }
            else if(c >= 0xF1 && c <= 0xF3)
                len = 4;
            else if(c == 0xF4)
            {
                len = 4;
                hi  = 0x8F;
            }
            else
                bad = true;  // 0x80-0xC1, 0xF5-0xFF
            if(!bad && i + len > m_size)
                bad = true;  // truncated sequence
            if(!bad
               && (uchar(m_data[i + 1]) < lo || uchar(m_data[i + 1]) > hi))
                bad = true;
            for(qsizetype j = 2; !bad && j < len; ++j)
            {
                const uchar cc = uchar(m_data[i + j]);
                if(cc < 0x80 || cc > 0xBF)
                    bad = true;
            }
            if(bad)
                return failCode(QTomlParseError::InvalidUtf8, i);
            i += len;
        }
        return true;
    }

    void skipHSpaces()
    {
        while(isHSpace(peek()))
            ++m_pos;
    }

    void skipComment()
    {
        while(!atEnd() && peek() != '\n' && peek() != '\r')
            ++m_pos;
    }

    bool matchNewline()
    {
        if(peek() == '\r')
        {
            m_pos += peek(1) == '\n' ? 2 : 1;
            return true;
        }
        if(peek() == '\n')
        {
            ++m_pos;
            return true;
        }
        return false;
    }

    void skipWsCommentsNewlines()
    {
        while(!m_failed)
        {
            skipHSpaces();
            if(peek() == '#')
                skipComment();
            else if(!matchNewline())
                break;
        }
    }

    void expectLineEnd()
    {
        skipHSpaces();
        if(peek() == '#')
            skipComment();
        if(m_failed || atEnd() || matchNewline())
            return;
        fail(QTomlParseError::TrailingGarbage);
    }

    // ---- keys ----

    // Key deduplication: real documents repeat the same keys massively.
    // A hit shares the canonical QByteArray (no allocation); only the
    // first occurrence of each distinct key builds one.
    KeyPool m_keys;

    // Interns a parsed key (slice or rebuilt bytes) to its canonical
    // instance.
    const QByteArray* internKey(const StringResult& raw)
    {
        if(raw.sliced)
            return m_keys.intern(m_data + raw.begin, raw.len);
        return m_keys.intern(raw.bytes.constData(), raw.bytes.size());
    }

    bool parseKeyPart(const QByteArray*& out)
    {
        const uchar c = peek();
        if(c == '"' || c == '\'')
        {
            StringResult raw;
            if(!parseString(raw, c == '"', false))
                return false;
            out = internKey(raw);
            return true;
        }
        if(!isBareKeyChar(c))
            return fail(QTomlParseError::MissingKey);
        const qsizetype start = m_pos;
        while(isBareKeyChar(peek()))
            ++m_pos;
        out = m_keys.intern(m_data + start, m_pos - start);
        return true;
    }

    bool parseKeyPath(QList<const QByteArray*>& parts)
    {
        const QByteArray* part = nullptr;
        if(!parseKeyPart(part))
            return false;
        parts.append(part);
        while(true)
        {
            // TOML: a dotted key path allows spaces around each dot
            // ("a . b").
            skipHSpaces();
            if(peek() != '.')
                break;
            ++m_pos;
            skipHSpaces();
            if(parts.size() >= MaxDepth)
                return fail(QTomlParseError::DeepNesting);
            if(!parseKeyPart(part))
                return false;
            parts.append(part);
        }
        return true;
    }

    // ---- strings ----

    bool parseEscape(QByteArray& out)
    {
        ++m_pos;  // consume backslash
        const uchar e = peek();
        switch(e)
        {
            case 'b':
                out += '\b';
                ++m_pos;
                return true;
            case 't':
                out += '\t';
                ++m_pos;
                return true;
            case 'n':
                out += '\n';
                ++m_pos;
                return true;
            case 'f':
                out += '\f';
                ++m_pos;
                return true;
            case 'r':
                out += '\r';
                ++m_pos;
                return true;
            case 'e':
                out += char(0x1B);
                ++m_pos;
                return true;
            case '"':
                out += '"';
                ++m_pos;
                return true;
            case '\\':
                out += '\\';
                ++m_pos;
                return true;
            case 'x':
            case 'u':
            case 'U':
                return parseUnicodeEscape(out, e);
            default:
                return fail(QTomlParseError::InvalidEscapeSequence);
        }
    }

    bool hexNumber(int digits, char32_t& out)
    {
        char32_t value = 0;
        for(int i = 0; i < digits; ++i)
        {
            const uchar c = peek(i);
            char32_t    d;
            if(c >= '0' && c <= '9')
                d = c - '0';
            else if(c >= 'a' && c <= 'f')
                d = c - 'a' + 10;
            else if(c >= 'A' && c <= 'F')
                d = c - 'A' + 10;
            else
                return fail(QTomlParseError::InvalidEscapeSequence);
            value = value * 16 + d;
        }
        m_pos += digits;
        out = value;
        return true;
    }

    bool parseUnicodeEscape(QByteArray& out, uchar kind)
    {
        ++m_pos;  // consume the escape letter
        const int digits = kind == 'x' ? 2 : kind == 'u' ? 4 : 8;
        char32_t  cp     = 0;
        if(!hexNumber(digits, cp))
            return false;
        if(cp >= 0xD800 && cp <= 0xDFFF)
            return fail(QTomlParseError::InvalidUnicodeScalar);
        if(cp > 0x10FFFF)
            return fail(QTomlParseError::InvalidUnicodeScalar);
        appendCodePointUtf8(out, cp);
        return true;
    }

    bool trimLeadingNewline()
    {
        if(peek() == '\r' && peek(1) == '\n')
        {
            m_pos += 2;
        }
        else if(peek() == '\n')
        {
            ++m_pos;
        }
        return true;
    }

    // Parses a basic ("...") or literal ('...') string. The source is
    // already strict UTF-8 (validated), so plain runs are copied with
    // plain memcpy; when the string holds no escape and no CRLF, the
    // result is a zero-copy slice into the source buffer.
    bool parseString(StringResult& out, bool basic, bool multiline)
    {
        m_pos += multiline ? 3 : 1;
        if(multiline)
            trimLeadingNewline();
        const qsizetype contentStart = m_pos;
        qsizetype       flushed      = m_pos;  // run not yet copied
        QByteArray      owned;  // active once rebuilding started
        bool            pure  = true;
        const uchar     quote = basic ? '"' : '\'';
        while(true)
        {
            if(atEnd())
                return fail(
                        multiline
                                ? QTomlParseError::UnterminatedMultilineString
                                : QTomlParseError::UnterminatedString);
            // Fast path: a whole run of plain characters (no quote, no
            // backslash in basic strings, no CR; newline only in
            // multi-line strings). Everything else was validated.
            qsizetype run = 0;
            while(m_pos + run < m_size)
            {
                const uchar u = uchar(m_data[m_pos + run]);
                if(u == quote || u == '\r' || (basic && u == '\\')
                   || (!multiline && u == '\n'))
                    break;
                ++run;
            }
            m_pos += run;
            const uchar c = peek();
            if(c == quote)
            {
                if(!multiline)
                {
                    finishString(out, pure, owned, flushed, contentStart, 0,
                                 quote);
                    ++m_pos;
                    return true;
                }
                qsizetype quotes = 0;
                while(peek(quotes) == quote)
                    ++quotes;
                if(quotes >= 6)
                    return fail(QTomlParseError::UnterminatedMultilineString);
                if(quotes >= 3)
                {
                    finishString(out, pure, owned, flushed, contentStart,
                                 quotes - 3, quote);
                    m_pos += quotes;
                    return true;
                }
                m_pos += quotes;  // 1-2 quotes are content
                continue;
            }
            if(c == '\r')
            {
                // In a multi-line string a CR is only legal as CRLF; it
                // is normalized to LF by the branch at the end of the
                // loop. Anywhere else (and in single-line strings) it is
                // a control character.
                if(!(multiline && peek(1) == '\n'))
                {
                    if(!basic)
                        return fail(QTomlParseError::UnterminatedString);
                    return fail(QTomlParseError::ControlCharacterInString);
                }
            }
            else if(!multiline && c == '\n')
            {
                return fail(QTomlParseError::ControlCharacterInString);
            }
            if(c == '\\')
            {
                // Only basic strings reach this (literal strings keep
                // backslashes inside their runs).
                if(!multiline)
                {
                    pure = false;
                    flushRun(owned, flushed);
                    if(!parseEscape(owned))
                        return false;
                    flushed = m_pos;
                    continue;
                }
                qsizetype j = 1;
                while(isHSpace(peek(j)))
                    ++j;
                if(peek(j) == '\n' || peek(j) == '\r')
                {
                    // Line-ending backslash: trim whitespace up to next
                    // non-space.
                    pure = false;
                    flushRun(owned, flushed);
                    m_pos += j;
                    while(matchNewline())
                    {
                        while(isHSpace(peek()))
                            ++m_pos;
                    }
                    flushed = m_pos;
                    continue;
                }
                pure = false;
                flushRun(owned, flushed);
                if(!parseEscape(owned))
                    return false;
                flushed = m_pos;
                continue;
            }
            // The only remaining byte is CRLF in a multi-line string
            // (validation rules out everything else).
            pure = false;
            flushRun(owned, flushed);
            owned += '\n';  // normalize CRLF
            m_pos += 2;
            flushed = m_pos;
        }
    }

    // Copies the pending run [flushed, m_pos) plus extra quote bytes
    // (multi-line quote tricks) into the result; a string that stayed
    // pure becomes a zero-copy source slice instead.
    void finishString(StringResult&     out,
                      bool              pure,
                      const QByteArray& owned,
                      qsizetype         flushed,
                      qsizetype         contentStart,
                      qsizetype         extraQuotes,
                      uchar             quote)
    {
        if(pure)
        {
            out.sliced = true;
            out.begin  = contentStart;
            out.len    = m_pos + extraQuotes - contentStart;
            return;
        }
        QByteArray bytes = owned;
        bytes.append(m_data + flushed, m_pos - flushed);
        bytes.append(extraQuotes, char(quote));  // the string's own quote
        out.bytes = std::move(bytes);
    }

    void flushRun(QByteArray& owned, qsizetype& flushed)
    {
        if(m_pos > flushed)
        {
            if(owned.isEmpty())
                owned.reserve(m_pos - flushed + 16);
            owned.append(m_data + flushed, m_pos - flushed);
        }
        flushed = m_pos;
    }

    // ---- numbers, dates and times ----

    // A "_" is only allowed between two digits of the same radix.
    bool checkUnderscores(QByteArrayView raw,
                          bool (*isRadixDigit)(uchar)) const
    {
        for(qsizetype i = 0; i < raw.size(); ++i)
        {
            if(raw[i] != '_')
                continue;
            if(i == 0 || i + 1 >= raw.size())
                return false;
            if(!isRadixDigit(uchar(raw[i - 1]))
               || !isRadixDigit(uchar(raw[i + 1])))
                return false;
        }
        return true;
    }

    // Removes underscores into a stack buffer; a valid integer is at
    // most 20 characters (sign + 19 digits), anything longer is an
    // overflow error anyway.
    qsizetype cleanInteger(QByteArrayView raw, char (&buffer)[32]) const
    {
        qsizetype n = 0;
        for(const char c: raw)
        {
            if(c == '_')
                continue;
            if(n >= qsizetype(sizeof(buffer)) - 1)
                return -1;
            buffer[n++] = c;
        }
        buffer[n] = '\0';
        return n;
    }

    bool parseDecimalInteger(QByteArrayView raw, qint64& out)
    {
        if(!checkUnderscores(raw, isDigit))
            return fail(QTomlParseError::InvalidNumber);
        char            buffer[32];
        const qsizetype n = cleanInteger(raw, buffer);
        if(n < 0)
            return fail(QTomlParseError::InvalidNumber);
        const char* first = buffer;
        const char* last  = buffer + n;
        // std::from_chars rejects a '+'; it handles '-' itself.
        if(first != last && *first == '+')
            ++first;
        if(first == last)
            return fail(QTomlParseError::InvalidNumber);
        const char* magnitude = (buffer[0] == '+' || buffer[0] == '-')
                                        ? buffer + 1
                                        : buffer;
        if(last - magnitude > 1 && *magnitude == '0')
            return fail(QTomlParseError::InvalidNumber);  // leading zero
        qint64     value  = 0;
        const auto result = std::from_chars(first, last, value, 10);
        if(result.ec != std::errc() || result.ptr != last)
            return fail(QTomlParseError::InvalidNumber);
        out = value;  // -0 and +0 normalize to 0
        return true;
    }

    bool parsePrefixedInteger(QByteArrayView raw, qint64& out)
    {
        const uchar prefix = raw.size() > 1 ? uchar(raw[1]) : uchar(0);
        bool (*isRadixDigit)(uchar) = nullptr;
        int radix                   = 0;
        if(prefix == 'x')
        {
            isRadixDigit = isHexDigit;
            radix        = 16;
        }
        else if(prefix == 'o')
        {
            isRadixDigit = isOctDigit;
            radix        = 8;
        }
        else if(prefix == 'b')
        {
            isRadixDigit = isBinDigit;
            radix        = 2;
        }
        else
        {
            return fail(QTomlParseError::InvalidNumber);
        }
        if(!checkUnderscores(raw, isRadixDigit))
            return fail(QTomlParseError::InvalidNumber);
        // Leading zeros are allowed after the prefix and carry no value;
        // the significant digits fit 64 bits (63 binary digits at most).
        char      buffer[72];
        qsizetype n      = 0;
        bool      digits = false;
        for(qsizetype i = 2; i < raw.size(); ++i)
        {
            if(raw[i] == '_')
                continue;
            if(!isRadixDigit(uchar(raw[i])))
                return fail(QTomlParseError::InvalidNumber);
            digits = true;
            if(n == 0 && raw[i] == '0')
                continue;
            if(n >= qsizetype(sizeof(buffer)) - 1)
                return fail(QTomlParseError::InvalidNumber);  // overflows
            buffer[n++] = raw[i];
        }
        if(!digits)
            return fail(QTomlParseError::InvalidNumber);
        if(n == 0)
        {
            out = 0;
            return true;
        }
        qint64     value  = 0;
        const auto result = std::from_chars(buffer, buffer + n, value, radix);
        if(result.ec != std::errc() || result.ptr != buffer + n)
            return fail(QTomlParseError::InvalidNumber);
        out = value;
        return true;
    }

    // Structural check of a plain float: [+-]? digits+ ( '.' digits+ )?
    // ( [eE] [+-]? digits+ )?, with the fraction or the exponent
    // required. Reports where the digits start (after the sign) and
    // where they end (before the fraction).
    bool checkFloatShape(QByteArrayView cleaned,
                         qsizetype&     digitStart,
                         qsizetype&     intEnd,
                         bool&          hasFrac,
                         bool&          hasExp) const
    {
        qsizetype i = 0;
        if(i < cleaned.size() && (cleaned[i] == '+' || cleaned[i] == '-'))
            ++i;
        digitStart = i;
        while(i < cleaned.size() && isDigit(uchar(cleaned[i])))
            ++i;
        intEnd = i;
        if(intEnd == digitStart)
            return false;
        hasFrac = false;
        if(i < cleaned.size() && cleaned[i] == '.')
        {
            ++i;
            const qsizetype fracStart = i;
            while(i < cleaned.size() && isDigit(uchar(cleaned[i])))
                ++i;
            if(i == fracStart)
                return false;
            hasFrac = true;
        }
        hasExp = false;
        if(i < cleaned.size() && (cleaned[i] == 'e' || cleaned[i] == 'E'))
        {
            ++i;
            if(i < cleaned.size() && (cleaned[i] == '+' || cleaned[i] == '-'))
                ++i;
            const qsizetype expStart = i;
            while(i < cleaned.size() && isDigit(uchar(cleaned[i])))
                ++i;
            if(i == expStart)
                return false;
            hasExp = true;
        }
        return i == cleaned.size() && (hasFrac || hasExp);
    }

    bool parsePlainFloat(QByteArrayView raw, double& out)
    {
        if(!checkUnderscores(raw, isDigit))
            return fail(QTomlParseError::InvalidNumber);
        QByteArray cleaned;
        cleaned.reserve(raw.size());
        for(const char c: raw)
            if(c != '_')
                cleaned += c;
        qsizetype digitStart = 0;
        qsizetype intEnd     = 0;
        bool      hasFrac    = false;
        bool      hasExp     = false;
        if(!checkFloatShape(cleaned, digitStart, intEnd, hasFrac, hasExp))
            return fail(QTomlParseError::InvalidNumber);
        if(intEnd - digitStart > 1 && cleaned[digitStart] == '0')
            return fail(QTomlParseError::InvalidNumber);  // leading zero
        double value = 0.0;
        // std::from_chars rejects a leading '+'; it handles '-' itself.
        const char* first = cleaned.constData();
        if(*first == '+')
            ++first;
        const char* last   = cleaned.constData() + cleaned.size();
        const auto  result = std::from_chars(first, last, value);
        if(result.ec == std::errc::result_out_of_range)
        {
            // Range extremes: Qt's toDouble accepts overflow as +/-inf
            // and underflow as 0; keep that behavior.
            bool ok = false;
            value   = cleaned.toDouble(&ok);
            if(!ok)
                return fail(QTomlParseError::InvalidNumber);
        }
        else if(result.ec != std::errc() || result.ptr != last)
        {
            return fail(QTomlParseError::InvalidNumber);
        }
        out = value;
        return true;
    }

    // Parses HH:MM[:SS[.frac]]; returns false (without error) if the shape
    // differs.
    bool scanTimeShape(QByteArrayView raw,
                       int&           hour,
                       int&           minute,
                       int&           second,
                       QString&       fraction)
    {
        if(raw.size() < 5)
            return false;
        for(int i = 0; i < 5; ++i)
        {
            if(i == 2)
                continue;  // the colon slot
            if(!isDigit(uchar(raw[i])))
                return false;
        }
        if(raw[2] != ':')
            return false;
        hour           = (raw[0] - '0') * 10 + (raw[1] - '0');
        minute         = (raw[3] - '0') * 10 + (raw[4] - '0');
        qsizetype rest = 5;
        if(rest == raw.size())
            return true;  // HH:MM
        if(raw[rest] != ':')
            return false;
        if(raw.size() < rest + 3 || !isDigit(uchar(raw[rest + 1]))
           || !isDigit(uchar(raw[rest + 2])))
            return false;
        second = (raw[rest + 1] - '0') * 10 + (raw[rest + 2] - '0');
        rest += 3;
        if(rest == raw.size())
            return true;  // HH:MM:SS
        if(raw[rest] != '.' || rest + 1 == raw.size())
            return false;
        for(qsizetype i = rest + 1; i < raw.size(); ++i)
        {
            if(!isDigit(uchar(raw[i])))
                return false;
        }
        fraction = QString::fromLatin1(raw.data() + rest + 1,
                                       raw.size() - rest - 1);
        return true;  // HH:MM:SS.frac
    }

    QString canonicalTime(int            hour,
                          int            minute,
                          int            second,
                          const QString& fraction)
    {
        QString frac = fraction.left(
                3);  // millisecond precision, truncated per spec
        while(frac.size() < 3)
            frac += u'0';
        return u"%1:%2:%3.%4"_s.arg(hour, 2, 10, u'0')
                .arg(minute, 2, 10, u'0')
                .arg(second, 2, 10, u'0')
                .arg(frac);
    }

    bool tryParseTimeToken(QByteArrayView raw, ParsedValue& out)
    {
        int     hour = 0, minute = 0, second = 0;
        QString fraction;
        if(!scanTimeShape(raw, hour, minute, second, fraction))
            return false;
        if(hour > 23 || minute > 59 || second > 60)
            return fail(QTomlParseError::InvalidDate);
        out.kind = ParsedValue::Kind::Text;
        out.type = QTomlValue::LocalTime;
        out.text = canonicalTime(hour, minute, second, fraction);
        return true;
    }

    // Validates a "yyyy-mm-dd" date (month 01-12, day within month, leap
    // years included).
    bool validateDateText(const QString& dateText)
    {
        const int year  = dateText.mid(0, 4).toInt();
        const int month = dateText.mid(5, 2).toInt();
        const int day   = dateText.mid(8, 2).toInt();
        if(!QDate(year, month, day).isValid())
            return fail(QTomlParseError::InvalidDate);
        return true;
    }

    bool tryScanDateOrTime(ParsedValue& out)
    {
        if(!isDigit(peek(0)) || !isDigit(peek(1)) || !isDigit(peek(2))
           || !isDigit(peek(3)))
            return false;
        if(peek(4) != '-' || !isDigit(peek(5)) || !isDigit(peek(6))
           || peek(7) != '-' || !isDigit(peek(8)) || !isDigit(peek(9)))
            return false;
        const QString dateText = QString::fromLatin1(m_data + m_pos, 10);
        m_pos += 10;
        // Date-time with a 'T' delimiter
        if(peek() == 'T' || peek() == 't')
            return scanDateTime(dateText, out);
        // Date-time with a space delimiter (RFC 3339 section 5.6)
        if(peek() == ' ' && isDigit(peek(1)) && isDigit(peek(2))
           && peek(3) == ':')
            return scanDateTime(dateText, out);
        // Local date only
        if(!validateDateText(dateText))
            return false;
        out.kind = ParsedValue::Kind::Text;
        out.type = QTomlValue::LocalDate;
        out.text = dateText;
        return true;
    }

    bool scanDateTime(const QString& dateText, ParsedValue& out)
    {
        if(!validateDateText(dateText))
            return false;
        ++m_pos;  // consume 'T'/'t' or space delimiter
        const qsizetype timeStart = m_pos;
        int             hour = 0, minute = 0, second = 0;
        QString         fraction;
        while(isDigit(peek()) || peek() == ':' || peek() == '.')
            ++m_pos;
        if(!scanTimeShape(
                   QByteArrayView(m_data + timeStart, m_pos - timeStart),
                   hour, minute, second, fraction))
            return fail(QTomlParseError::InvalidDate);
        if(hour > 23 || minute > 59 || second > 60)
            return fail(QTomlParseError::InvalidDate);
        QString canonical = dateText + u'T'
                            + canonicalTime(hour, minute, second, fraction);
        bool hasOffset = false;
        if(peek() == 'Z' || peek() == 'z')
        {
            canonical += u'Z';
            ++m_pos;
            hasOffset = true;
        }
        else if(peek() == '+' || peek() == '-')
        {
            auto twoDigits = [this](qsizetype at)
            {
                return isDigit(peek(at)) && isDigit(peek(at + 1))
                               ? (peek(at) - '0') * 10 + (peek(at + 1) - '0')
                               : -1;
            };
            const int offsetHours   = twoDigits(1);
            const int offsetMinutes = (peek(3) == ':') ? twoDigits(4) : -1;
            if(offsetHours < 0 || offsetHours > 23 || offsetMinutes < 0
               || offsetMinutes > 59)
                return fail(QTomlParseError::InvalidDate);
            canonical += QString::fromLatin1(m_data + m_pos, 6);
            m_pos += 6;
            hasOffset = true;
        }
        out.kind = ParsedValue::Kind::Text;
        out.type = hasOffset ? QTomlValue::OffsetDateTime
                             : QTomlValue::LocalDateTime;
        out.text = canonical;
        return true;
    }

    bool parseNumberOrDate(ParsedValue& out)
    {
        const qsizetype start   = m_pos;
        const bool      hadSign = peek() == '+' || peek() == '-';
        if(hadSign)
            ++m_pos;
        if(!hadSign && isDigit(peek()))
        {
            const qsizetype save = m_pos;
            if(tryScanDateOrTime(out))
                return true;
            if(m_failed)
                return false;
            m_pos = save;
        }
        while(!isTokenBoundary(peek()))
            ++m_pos;
        const QByteArrayView raw(m_data + start, m_pos - start);
        if(raw.isEmpty())
            return fail(QTomlParseError::MissingValue);
        if(!hadSign)
        {
            ParsedValue timeValue;
            if(tryParseTimeToken(raw, timeValue))
            {
                out = timeValue;
                return true;
            }
            if(m_failed)
                return false;
        }
        // Special float values
        const QByteArrayView magnitude = hadSign ? raw.sliced(1) : raw;
        if(magnitude == "inf")
        {
            out.kind = ParsedValue::Kind::Scalar;
            out.type = QTomlValue::Float;
            out.bits
                    = doubleBits(hadSign && raw[0] == '-' ? -qInf() : qInf());
            return true;
        }
        if(magnitude == "nan")
        {
            out.kind = ParsedValue::Kind::Scalar;
            out.type = QTomlValue::Float;
            out.bits = doubleBits(qQNaN());
            return true;
        }
        // Prefixed integers (no sign allowed)
        if(!hadSign && raw.size() > 2 && raw[0] == '0'
           && (raw[1] == 'x' || raw[1] == 'o' || raw[1] == 'b'))
        {
            qint64 value = 0;
            if(!parsePrefixedInteger(raw, value))
                return false;
            out.kind = ParsedValue::Kind::Scalar;
            out.type = QTomlValue::Integer;
            out.bits = quint64(value);
            return true;
        }
        bool isFloat = false;
        bool isAlpha = false;
        for(const char c: raw)
        {
            const uchar u = uchar(c);
            if(u == '.' || u == 'e' || u == 'E')
                isFloat = true;
            else if((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')
                    || u >= 0x80)
                isAlpha = true;
        }
        if(isFloat)
        {
            double value = 0.0;
            if(!parsePlainFloat(raw, value))
                return false;
            out.kind = ParsedValue::Kind::Scalar;
            out.type = QTomlValue::Float;
            out.bits = doubleBits(value);
            return true;
        }
        if(isAlpha)
            return fail(QTomlParseError::InvalidNumber);
        qint64 value = 0;
        if(!parseDecimalInteger(raw, value))
            return false;
        out.kind = ParsedValue::Kind::Scalar;
        out.type = QTomlValue::Integer;
        out.bits = quint64(value);
        return true;
    }

    bool parseBoolean(ParsedValue& out)
    {
        const bool     truthy = peek() == 't';
        QByteArrayView token(truthy ? "true" : "false", truthy ? 4 : 5);
        for(qsizetype i = 0; i < token.size(); ++i)
        {
            if(peek(i) != token[i])
                return fail(QTomlParseError::InvalidValue);
        }
        if(!isTokenBoundary(peek(token.size())))
            return fail(QTomlParseError::InvalidValue);
        m_pos += token.size();
        out.kind = ParsedValue::Kind::Scalar;
        out.type = QTomlValue::Boolean;
        out.bits = quint64(truthy);
        return true;
    }

    bool parseInfNan(ParsedValue& out)
    {
        const bool     infinity = peek() == 'i';
        QByteArrayView token(infinity ? "inf" : "nan", 3);
        for(qsizetype i = 0; i < token.size(); ++i)
        {
            if(peek(i) != token[i])
                return fail(QTomlParseError::InvalidValue);
        }
        if(!isTokenBoundary(peek(token.size())))
            return fail(QTomlParseError::InvalidValue);
        m_pos += token.size();
        out.kind = ParsedValue::Kind::Scalar;
        out.type = QTomlValue::Float;
        out.bits = doubleBits(infinity ? qInf() : qQNaN());
        return true;
    }

    // ---- composite values ----

    bool parseArray(QList<ParsedValue>& out, qsizetype depth)
    {
        ++m_pos;  // consume '['
        while(true)
        {
            skipWsCommentsNewlines();
            if(atEnd())
                return fail(QTomlParseError::UnterminatedArray);
            if(m_failed)
                return false;
            if(peek() == ']')
            {
                ++m_pos;
                return true;
            }
            out.append(ParsedValue());
            if(!parseValue(out.last(), depth + 1))
                return false;
            skipWsCommentsNewlines();
            if(peek() == ',')
            {
                ++m_pos;
                continue;
            }
            if(peek() == ']')
            {
                ++m_pos;
                return true;
            }
            return fail(QTomlParseError::UnterminatedArray);
        }
    }

    bool parseInlineTable(ParsedValue& out, qsizetype depth)
    {
        ++m_pos;  // consume '{'
        auto* table = new hrsd::QHrsdContainer;
        table->setOrigin(hrsd::OriginToml);
        out.kind  = ParsedValue::Kind::InlineTable;
        out.type  = QTomlValue::Object;
        out.table = table;
        skipWsCommentsNewlines();
        if(peek() == '}')
        {
            ++m_pos;
            return true;
        }
        while(true)
        {
            if(atEnd())
                return fail(QTomlParseError::UnterminatedInlineTable);
            if(!parseKeyValueInto(table, false, depth))
                return false;
            skipWsCommentsNewlines();
            if(peek() == ',')
            {
                ++m_pos;
                skipWsCommentsNewlines();
                if(peek() == '}')
                {
                    ++m_pos;  // trailing comma
                    return true;
                }
                continue;
            }
            if(peek() == '}')
            {
                ++m_pos;
                return true;
            }
            return fail(QTomlParseError::UnterminatedInlineTable);
        }
    }

    bool parseValue(ParsedValue& out, qsizetype depth)
    {
        if(depth > MaxDepth)
            return fail(QTomlParseError::DeepNesting);
        const uchar c = peek();
        if(c == '"' || c == '\'')
        {
            const bool   basic     = c == '"';
            const bool   multiline = peek(1) == c && peek(2) == c;
            StringResult raw;
            if(!parseString(raw, basic, multiline))
                return false;
            out.kind = ParsedValue::Kind::Text;
            out.type = QTomlValue::String;
            if(raw.sliced)
            {
                out.slice    = m_data + raw.begin;
                out.sliceLen = raw.len;
            }
            else
            {
                out.utf8 = std::move(raw.bytes);
            }
            return true;
        }
        if(c == '[')
        {
            out.kind = ParsedValue::Kind::Array;
            out.type = QTomlValue::Array;
            if(!parseArray(out.items, depth))
                return false;
            return true;
        }
        if(c == '{')
        {
            // Built directly into its own container: it is closed as
            // soon as the closing brace is consumed. The depth carries
            // through: inline tables nest without arrays to count it.
            return parseInlineTable(out, depth);
        }
        if(c == 't' || c == 'f')
            return parseBoolean(out);
        if(c == 'i' || c == 'n')
            return parseInfNan(out);
        if(isDigit(c) || c == '+' || c == '-')
            return parseNumberOrDate(out);
        return fail(QTomlParseError::InvalidValue);
    }

    // ---- document structure ----

    // Entry lookup during parsing: byte scan for small tables (measured
    // average: 3.1 entries — no allocation, no hashing), one lazily built
    // and incrementally maintained QHash for wide tables.
    static QByteArray keyBytes(const hrsd::QHrsdContainer* table,
                               qsizetype                   entry)
    {
        const QByteArrayView v = table->rawView(table->elementAt(2 * entry));
        return QByteArray(v.constData(), v.size());
    }

    qsizetype findEntry(const hrsd::QHrsdContainer* table,
                        TableMeta&                  meta,
                        const QByteArray*           key) const
    {
        const qsizetype n = meta.kinds.size();
        if(Q_UNLIKELY(n >= TableMeta::BigTable))
        {
            if(meta.lookup.isEmpty())
            {
                meta.lookup.reserve(n * 2);
                for(qsizetype i = 0; i < n; ++i)
                    meta.lookup.insert(keyBytes(table, i), i);
                ++QTomlParseStats::hashInserts;
            }
            const auto it = meta.lookup.constFind(*key);
            return it == meta.lookup.constEnd() ? -1 : it.value();
        }
        for(qsizetype i = 0; i < n; ++i)
        {
            const QByteArrayView kv(key->constData(), key->size());
            if(table->rawView(table->elementAt(2 * i)) == kv)
                return i;
        }
        return -1;
    }

    // Registers a freshly appended entry (the key bytes were already
    // raw-copied by the caller); wide tables keep their lookup in sync.
    static void
            appendEntry(TableMeta& meta, const QByteArray* key, quint8 kind)
    {
        const qsizetype entry = meta.kinds.size();
        meta.kinds.append(kind);
        if(Q_UNLIKELY(!meta.lookup.isEmpty()))
            meta.lookup.insert(*key, entry);
    }

    // Creates a child-table entry: key + Object element in the parent.
    hrsd::QHrsdContainer* appendChildTable(hrsd::QHrsdContainer* parent,
                                           TableMeta&            meta,
                                           const QByteArray*     key,
                                           quint8                kind)
    {
        auto* table = new hrsd::QHrsdContainer;
        table->setOrigin(hrsd::OriginToml);
        parent->appendRaw(QTomlValue::String, key->constData(),
                          quint32(key->size()));
        parent->appendChild(QTomlValue::Object, table);
        appendEntry(meta, key, kind);
        return table;
    }

    // Non-const handle on the container of entry `entry` (Object or
    // Array child of a table). The parser owns the whole tree until the
    // document is complete; the const accessors are reader-facing.
    static hrsd::QHrsdContainer* childContainer(hrsd::QHrsdContainer* table,
                                                qsizetype             entry)
    {
        const auto& element = table->elementAt(2 * entry + 1);
        return const_cast<hrsd::QHrsdContainer*>(table->childAt(element));
    }

    static hrsd::QHrsdContainer* lastArrayElement(hrsd::QHrsdContainer* array)
    {
        const auto& element = array->elementAt(array->size() - 1);
        return const_cast<hrsd::QHrsdContainer*>(array->childAt(element));
    }

    bool parseKeyValueInto(hrsd::QHrsdContainer* table,
                           bool                  requireLineEnd,
                           qsizetype             depth)
    {
        const qsizetype          keyStart = m_pos;
        QList<const QByteArray*> parts;
        if(!parseKeyPath(parts))
            return false;
        skipHSpaces();
        if(!m_failed && peek() != '=')
            return fail(QTomlParseError::MissingKeyValueSeparator);
        ++m_pos;
        skipHSpaces();
        ParsedValue value;
        // One nesting level per key/value pair: inline tables recurse
        // through here without ever entering parseArray.
        if(!parseValue(value, depth + 1))
            return false;
        if(requireLineEnd)
        {
            expectLineEnd();
            if(m_failed)
                return false;
        }
        if(!assignPath(table, parts, value))
        {
            // A redefinition points at its key, not past the line end.
            m_errorOffset = int(keyStart);
            return false;
        }
        return true;
    }

    bool assignPath(hrsd::QHrsdContainer*           table,
                    const QList<const QByteArray*>& parts,
                    const ParsedValue&              value)
    {
        hrsd::QHrsdContainer* node = table;
        TableMeta*            meta = &m_meta[node];
        for(qsizetype i = 0; i < parts.size() - 1; ++i)
        {
            const QByteArray* part = parts.at(i);
            const qsizetype   e    = findEntry(node, *meta, part);
            if(e < 0)
            {
                node = appendChildTable(node, *meta, part,
                                        EntryKind::TableDotted);
            }
            else
            {
                const quint8 kind = meta->kinds.at(e);
                if(kind == EntryKind::TableInline)
                    return fail(QTomlParseError::InlineTableExtension);
                // Extending by dotted keys a table already defined by a
                // header is forbidden ([a.b.c] then a.b.t = ...).
                if(kind == EntryKind::TableExplicit)
                    return fail(QTomlParseError::TableRedefined);
                if(kind != EntryKind::TableImplicit
                   && kind != EntryKind::TableDotted)
                    return fail(QTomlParseError::DuplicateKey);
                node = childContainer(node, e);
            }
            meta = &m_meta[node];
        }
        const QByteArray* last = parts.last();
        if(findEntry(node, *meta, last) >= 0)
            return fail(QTomlParseError::DuplicateKey);
        node->appendRaw(QTomlValue::String, last->constData(),
                        quint32(last->size()));
        appendValueElement(*node, value);
        appendEntry(*meta, last, EntryKind::Value);
        return true;
    }

    hrsd::QHrsdContainer*
            navigateHeader(const QList<const QByteArray*>& parts,
                           bool                            isArray)
    {
        hrsd::QHrsdContainer* node = m_root.data();
        TableMeta*            meta = &m_meta[node];
        for(qsizetype i = 0; i < parts.size() - 1; ++i)
        {
            const QByteArray*     part = parts.at(i);
            const qsizetype       e    = findEntry(node, *meta, part);
            hrsd::QHrsdContainer* next = nullptr;
            if(e < 0)
            {
                next = appendChildTable(node, *meta, part,
                                        EntryKind::TableImplicit);
            }
            else
            {
                const quint8 kind = meta->kinds.at(e);
                if(kind == EntryKind::ArrayTables)
                    next = lastArrayElement(childContainer(node, e));
                else if(kind == EntryKind::TableInline)
                {
                    fail(QTomlParseError::InlineTableExtension);
                    return nullptr;
                }
                else if(kind != EntryKind::TableImplicit
                        && kind != EntryKind::TableExplicit
                        && kind != EntryKind::TableDotted)
                {
                    fail(kind == EntryKind::Value
                                 ? QTomlParseError::TableRedefined
                                 : QTomlParseError::InlineTableExtension);
                    return nullptr;
                }
                else
                    next = childContainer(node, e);
            }
            node = next;
            meta = &m_meta[node];
        }
        const QByteArray* last = parts.last();
        const qsizetype   e    = findEntry(node, *meta, last);
        if(isArray)
        {
            hrsd::QHrsdContainer* array = nullptr;
            if(e < 0)
            {
                array = new hrsd::QHrsdContainer;
                array->setOrigin(hrsd::OriginToml);
                // Statistical reserve ×1.3 of the measured average
                // (elements per array-of-tables ≈ 3.2).
                array->reserveParse(4, 4, 0);
                node->appendRaw(QTomlValue::String, last->constData(),
                                quint32(last->size()));
                node->appendChild(QTomlValue::Array, array);
                appendEntry(*meta, last, EntryKind::ArrayTables);
            }
            else
            {
                if(meta->kinds.at(e) != EntryKind::ArrayTables)
                {
                    fail(QTomlParseError::ArrayTableConflict);
                    return nullptr;
                }
                array = childContainer(node, e);
            }
            auto* element = new hrsd::QHrsdContainer;
            element->setOrigin(hrsd::OriginToml);
            array->appendChild(QTomlValue::Object, element);
            return element;
        }
        if(e < 0)
            return appendChildTable(node, *meta, last,
                                    EntryKind::TableExplicit);
        const quint8 kind = meta->kinds.at(e);
        if(kind != EntryKind::TableImplicit)
        {
            fail(kind == EntryKind::ArrayTables
                         ? QTomlParseError::ArrayTableConflict
                         : QTomlParseError::TableRedefined);
            return nullptr;
        }
        meta->kinds[e] = EntryKind::TableExplicit;
        return childContainer(node, e);
    }

    bool parseTableHeader(hrsd::QHrsdContainer** current)
    {
        const qsizetype headerStart = m_pos;
        ++m_pos;  // consume '['
        bool isArray = false;
        if(peek() == '[')
        {
            isArray = true;
            ++m_pos;
        }
        skipHSpaces();
        QList<const QByteArray*> parts;
        if(!parseKeyPath(parts))
            return false;
        skipHSpaces();
        if(!m_failed && peek() != ']')
            return fail(QTomlParseError::UnterminatedTableHeader);
        ++m_pos;
        if(isArray)
        {
            if(peek() != ']')
                return fail(QTomlParseError::UnterminatedTableHeader);
            ++m_pos;
        }
        hrsd::QHrsdContainer* node = navigateHeader(parts, isArray);
        if(!node)
        {
            m_errorOffset = int(headerStart);  // the offending header
            return false;
        }
        *current = node;
        expectLineEnd();
        return !m_failed;
    }

    // Values are appended to the target container as soon as they are
    // parsed (direct-container engine, like the JSON reader): keys are
    // raw-copied into byteData by the caller, raw text values are sliced
    // or copied by appendRaw, scalars go through tomlAppendValue, and
    // composite values adopt their own (already built) containers.

    static qsizetype textBytes(const ParsedValue& value)
    {
        if(value.type == QTomlValue::String)
            return value.slice ? value.sliceLen : value.utf8.size();
        return value.text.size();
    }

    void appendValueElement(hrsd::QHrsdContainer& container,
                            const ParsedValue&    value) const
    {
        switch(value.kind)
        {
            case ParsedValue::Kind::None:
            case ParsedValue::Kind::Scalar:
            {
                // Binary payload inline in the slot (elementForValue flags
                // it cached); no allocation for scalars.
                QTomlValue scalar;
                switch(value.type)
                {
                    case QTomlValue::Boolean:
                        scalar = QTomlValue(value.bits != 0);
                        break;
                    case QTomlValue::Integer:
                        scalar = QTomlValue(qint64(value.bits));
                        break;
                    default:  // Float
                        scalar = QTomlValue(bitsDouble(value.bits));
                        break;
                }
                container.tomlAppendValue(scalar);
                return;
            }
            case ParsedValue::Kind::Text:
            {
                if(value.type == QTomlValue::String)
                {
                    const char*   bytes = value.slice ? value.slice
                                                      : value.utf8.constData();
                    const quint32 len   = quint32(
                            value.slice ? value.sliceLen : value.utf8.size());
                    container.appendRaw(value.type, bytes, len);
                }
                else
                {
                    const QByteArray utf8 = value.text.toUtf8();
                    container.appendRaw(value.type, utf8.constData(),
                                        quint32(utf8.size()));
                }
                return;
            }
            case ParsedValue::Kind::InlineTable:
                container.appendChild(QTomlValue::Object,
                                      value.table.constData());
                return;
            case ParsedValue::Kind::Array:
            {
                auto* array = new hrsd::QHrsdContainer;
                array->setOrigin(osange::hrsd::OriginToml);
                qsizetype children   = 0;
                qsizetype byteBudget = 0;
                for(const ParsedValue& item: value.items)
                {
                    if(item.kind == ParsedValue::Kind::Text)
                        byteBudget += textBytes(item);
                    else if(item.kind == ParsedValue::Kind::InlineTable
                            || item.kind == ParsedValue::Kind::Array)
                        ++children;
                }
                array->reserveParse(value.items.size(), children,
                                    byteBudget + byteBudget / 3);
                for(const ParsedValue& item: value.items)
                    appendValueElement(*array, item);
                container.appendChild(QTomlValue::Array, array);
                return;
            }
        }
        Q_UNREACHABLE();
    }

    QExplicitlySharedDataPointer<hrsd::QHrsdContainer> m_root;
    QHash<const hrsd::QHrsdContainer*, TableMeta>      m_meta;
    const char*                                        m_data   = nullptr;
    qsizetype                                          m_size   = 0;
    qsizetype                                          m_pos    = 0;
    bool                                               m_failed = false;
    QTomlParseError::ParseError m_code        = QTomlParseError::NoError;
    int                         m_errorOffset = -1;
};

}  // namespace

QTomlObject QTomlParser::parse(QStringView toml, QTomlParseError* error)
{
    // The public QStringView entry point re-encodes to UTF-8 once; the
    // byte parser does the real work. Error offsets are byte offsets in
    // the encoded form.
    const QByteArray utf8 = toml.toUtf8();
    return parseBytes(utf8, error);
}

QTomlValue QTomlParser::parseValueText(QStringView      toml,
                                       QTomlParseError* error)
{
    const QByteArray utf8 = toml.toUtf8();
    return parseValueBytes(utf8, error);
}

QTomlObject QTomlParser::parseBytes(QByteArrayView   toml,
                                    QTomlParseError* error)
{
    Parser parser(toml.constData(), toml.size());
    return parser.run(error);
}

QTomlValue QTomlParser::parseValueBytes(QByteArrayView   toml,
                                        QTomlParseError* error)
{
    Parser parser(toml.constData(), toml.size());
    return parser.runValue(error);
}

}  // namespace toml
}  // namespace osange