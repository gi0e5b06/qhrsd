// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "tomlpp.h"

#include "qtomlarray.h"
#include "qtomldocument.h"
#include "qtomlobject.h"
#include "qtomlvalue.h"
#include "qtomlwriter_p.h"

#include <QtCore/qhash.h>
#include <QtCore/qregularexpression.h>

#include <algorithm>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

// Defined below the layout scanner; the tidy transforms need it earlier
QString joinPath(const QStringList& path);

// Defined after the tidy transforms, before the emitter
bool resolvePath(const QTomlObject&   root,
                 const QStringList&   path,
                 QHash<QString, int>& aotCounters,
                 QTomlValue*          result);

// 1-based line and column of a parse offset
void lineColumn(QStringView text, int offset, int* line, int* column)
{
    int l = 1;
    int c = 1;
    for(int i = 0; i < offset && i < text.size(); ++i)
    {
        if(text[i] == u'\n')
        {
            ++l;
            c = 1;
        }
        else
        {
            ++c;
        }
    }
    *line   = l;
    *column = c;
}

// ---------------------------------------------------------------------------
// Key helpers
// ---------------------------------------------------------------------------

bool isBareKeyChar(QChar c)
{
    const char16_t u = c.unicode();
    return (u >= u'a' && u <= u'z') || (u >= u'A' && u <= u'Z')
           || (u >= u'0' && u <= u'9') || u == u'_' || u == u'-';
}

// A key segment is emitted bare when possible, as a basic string otherwise
QString canonicalSegment(const QString& key)
{
    bool bare = !key.isEmpty();
    for(const QChar c: key)
    {
        if(!isBareKeyChar(c))
        {
            bare = false;
            break;
        }
    }
    if(bare)
        return key;
    return QTomlWriter::writeValue(QTomlValue(key));
}

QString canonicalPath(const QStringList& path)
{
    QStringList parts;
    parts.reserve(path.size());
    for(const QString& segment: path)
        parts.append(canonicalSegment(segment));
    return parts.join(u'.');
}

// Parses a dotted key path (bare, "basic" or 'literal' segments) starting at
// i, which must sit on the first character of the path. Advances i past the
// path. Returns false on malformed input.
bool parseKeyPath(const QString& text, qsizetype& i, QStringList* path)
{
    const qsizetype n = text.size();
    path->clear();
    for(;;)
    {
        while(i < n && text[i].isSpace() && text[i] != u'\n')
            ++i;
        if(i >= n)
            return false;
        const QChar c = text[i];
        if(c == u'"')
        {
            ++i;
            QString segment;
            bool    closed = false;
            while(i < n)
            {
                const QChar ch = text[i];
                if(ch == u'\\' && i + 1 < n)
                {
                    const QChar e = text[i + 1];
                    i += 2;
                    switch(e.unicode())
                    {
                        case u'"':
                            segment += u'"';
                            break;
                        case u'\\':
                            segment += u'\\';
                            break;
                        case u'b':
                            segment += u'\b';
                            break;
                        case u'f':
                            segment += u'\f';
                            break;
                        case u'n':
                            segment += u'\n';
                            break;
                        case u'r':
                            segment += u'\r';
                            break;
                        case u't':
                            segment += u'\t';
                            break;
                        case u'u':
                        {
                            if(i + 4 > n)
                                return false;
                            bool       ok = false;
                            const uint cp = text.mid(i, 4).toUInt(&ok, 16);
                            if(!ok)
                                return false;
                            segment += QChar(cp);
                            i += 4;
                            break;
                        }
                        default:
                            return false;
                    }
                    continue;
                }
                if(ch == u'"')
                {
                    ++i;
                    closed = true;
                    break;
                }
                segment += ch;
                ++i;
            }
            if(!closed)
                return false;
            path->append(segment);
        }
        else if(c == u'\'')
        {
            ++i;
            const qsizetype end = text.indexOf(u'\'', i);
            if(end < 0)
                return false;
            path->append(text.mid(i, end - i));
            i = end + 1;
        }
        else if(isBareKeyChar(c))
        {
            const qsizetype start = i;
            while(i < n && isBareKeyChar(text[i]))
                ++i;
            path->append(text.mid(start, i - start));
        }
        else
        {
            return false;
        }
        while(i < n && text[i].isSpace() && text[i] != u'\n')
            ++i;
        if(i < n && text[i] == u'.')
        {
            ++i;
            continue;
        }
        return true;
    }
}

// ---------------------------------------------------------------------------
// Layout scanning
// ---------------------------------------------------------------------------

struct ScanItem
{
    enum class Kind
    {
        Blank,
        Comment,
        Header,
        Entry
    };

    Kind kind = Kind::Blank;

    int         blanks = 0;  // Blank: number of collapsed blank lines
    QString     comment;     // standalone text; trailing for Header/Entry
    QStringList path;        // Header/Entry: full path from the root
    QStringList key;         // Entry: key as written, without table prefix
    bool        arrayOfTables = false;

    // Multi-line arrays: comments are preserved per element
    bool               multiLineArray = false;
    int                arrayCount     = 0;
    QList<QStringList> arrayPre;  // standalone comments before each element
    QStringList        arrayTrailing;  // trailing comment after each element
    QStringList        arrayEnd;       // standalone comments before ']'

    // Entry: raw value text as written (trimmed), to recover the source
    // form of a string (single-line or multi-line, basic or literal)
    QString rawValue;
};

QString lineAfter(const QString& text, qsizetype hashPos, qsizetype* eol)
{
    qsizetype end = hashPos;
    while(end < text.size() && text[end] != u'\n')
        ++end;
    if(eol)
        *eol = end;
    return text.mid(hashPos + 1, end - hashPos - 1).trimmed();
}

bool scanLayout(const QString& text, QList<ScanItem>* items, QString* error)
{
    const qsizetype n             = text.size();
    qsizetype       i             = 0;
    int             pendingBlanks = 0;
    QStringList     currentTable;  // header path of the enclosing table

    auto flushBlanks = [&]()
    {
        if(pendingBlanks > 0)
        {
            ScanItem item;
            item.kind   = ScanItem::Kind::Blank;
            item.blanks = pendingBlanks;
            items->append(item);
            pendingBlanks = 0;
        }
    };

    // Consumes the remainder of the current line, including its newline
    auto skipToLineEnd = [&]()
    {
        while(i < n && text[i] != u'\n')
            ++i;
        if(i < n)
            ++i;
    };

    while(i < n)
    {
        while(i < n
              && (text[i] == u' ' || text[i] == u'\t' || text[i] == u'\r'))
            ++i;
        if(i >= n)
            break;
        const QChar c = text[i];

        if(c == u'\n')
        {
            ++pendingBlanks;
            ++i;
            continue;
        }

        if(c == u'#')
        {
            flushBlanks();
            ScanItem item;
            item.kind    = ScanItem::Kind::Comment;
            item.comment = lineAfter(text, i, nullptr);
            items->append(item);
            skipToLineEnd();
            continue;
        }

        if(c == u'[')
        {
            ++i;
            bool aot = false;
            if(i < n && text[i] == u'[')
            {
                aot = true;
                ++i;
            }
            QStringList path;
            if(!parseKeyPath(text, i, &path) || path.isEmpty())
            {
                *error = u"toml-pp: malformed table header"_s;
                return false;
            }
            while(i < n && text[i].isSpace() && text[i] != u'\n')
                ++i;
            if(i >= n || text[i] != u']')
            {
                *error = u"toml-pp: malformed table header"_s;
                return false;
            }
            ++i;
            if(aot)
            {
                if(i < n && text[i] == u']')
                    ++i;
                else
                {
                    *error = u"toml-pp: malformed table header"_s;
                    return false;
                }
            }
            flushBlanks();
            ScanItem item;
            item.kind          = ScanItem::Kind::Header;
            item.path          = path;
            item.arrayOfTables = aot;
            currentTable       = path;
            while(i < n && (text[i] == u' ' || text[i] == u'\t'))
                ++i;
            if(i < n && text[i] == u'#')
                item.comment = lineAfter(text, i, nullptr);
            items->append(item);
            skipToLineEnd();
            continue;
        }

        // ---- key = value ----
        QStringList path;
        if(!parseKeyPath(text, i, &path) || path.isEmpty())
        {
            *error = u"toml-pp: malformed key"_s;
            return false;
        }
        while(i < n && text[i].isSpace() && text[i] != u'\n')
            ++i;
        if(i >= n || text[i] != u'=')
        {
            *error = u"toml-pp: expected '=' after key"_s;
            return false;
        }
        ++i;

        flushBlanks();
        ScanItem item;
        item.kind = ScanItem::Kind::Entry;
        item.path = currentTable + path;
        item.key  = path;

        // Raw value text, to recover the source form of a string (kept
        // verbatim when it does not fit the width)
        const qsizetype valueStart = i;
        qsizetype       valueEnd   = n;

        int                arrayDepth   = 0;
        int                tableDepth   = 0;
        int                completed    = 0;
        bool               sawContent   = false;
        int                line         = 0;   // current line in the value
        int                boundaryLine = -1;  // line of the last comma
        QStringList        pre;
        QList<QStringList> preC;
        QStringList        trailing;
        QStringList        endC;
        QString            trailingComment;

        auto markContent = [&]()
        {
            if(arrayDepth > 0)
                sawContent = true;
        };

        while(i < n)
        {
            const QChar ch = text[i];

            if(ch == u'"')
            {
                if(text.mid(i, 3) == u"\"\"\""_s)
                {
                    i += 3;
                    while(i < n)
                    {
                        if(text[i] == u'\\' && i + 1 < n)
                        {
                            i += 2;
                            continue;
                        }
                        if(text.mid(i, 3) == u"\"\"\""_s)
                        {
                            i += 3;
                            break;
                        }
                        ++i;
                    }
                }
                else
                {
                    ++i;
                    while(i < n && text[i] != u'"')
                    {
                        if(text[i] == u'\\')
                            ++i;
                        ++i;
                    }
                    if(i < n)
                        ++i;
                }
                markContent();
                continue;
            }

            if(ch == u'\'')
            {
                if(text.mid(i, 3) == u"'''"_s)
                {
                    i += 3;
                    const qsizetype end = text.indexOf(u"'''"_s, i);
                    i                   = (end < 0) ? n : end + 3;
                }
                else
                {
                    ++i;
                    while(i < n && text[i] != u'\'')
                        ++i;
                    if(i < n)
                        ++i;
                }
                markContent();
                continue;
            }

            if(ch == u'[')
            {
                ++arrayDepth;
                // The outer opening bracket is not element content
                if(arrayDepth > 1)
                    sawContent = true;
                ++i;
                continue;
            }

            if(ch == u'{')
            {
                ++tableDepth;
                markContent();
                ++i;
                continue;
            }

            if(ch == u']')
            {
                if(arrayDepth == 1 && tableDepth == 0)
                {
                    if(sawContent)
                    {
                        preC.append(pre);
                        pre.clear();
                        ++completed;
                    }
                    else
                    {
                        endC.append(pre);
                        pre.clear();
                    }
                    --arrayDepth;
                    ++i;
                    while(i < n && (text[i] == u' ' || text[i] == u'\t'))
                        ++i;
                    valueEnd = i;
                    if(i < n && text[i] == u'#')
                        trailingComment = lineAfter(text, i, nullptr);
                    break;
                }
                --arrayDepth;
                markContent();
                ++i;
                continue;
            }

            if(ch == u'}')
            {
                --tableDepth;
                markContent();
                ++i;
                continue;
            }

            if(ch == u',' && arrayDepth == 1 && tableDepth == 0)
            {
                preC.append(pre);
                pre.clear();
                ++completed;
                sawContent   = false;
                boundaryLine = line;
                ++i;
                continue;
            }

            if(ch == u'#')
            {
                qsizetype     eol = 0;
                const QString cm  = lineAfter(text, i, &eol);
                if(arrayDepth == 0 && tableDepth == 0)
                {
                    trailingComment = cm;
                    valueEnd        = i;
                    i               = eol;
                    break;
                }
                if(tableDepth == 0)
                {
                    // inside an array: keep it
                    if(sawContent)
                    {
                        while(trailing.size() <= completed)
                            trailing.append(QString());
                        trailing[completed] = cm;
                    }
                    else if(line == boundaryLine && completed > 0)
                    {
                        // comment after the comma: belongs to the previous
                        // element (spec: "2, # this is ok")
                        while(trailing.size() < completed)
                            trailing.append(QString());
                        trailing[completed - 1] = cm;
                    }
                    else
                    {
                        pre.append(cm);
                    }
                }
                // inside an inline table: dropped (documented limitation)
                i = eol;
                continue;
            }

            if(ch == u'\n')
            {
                ++line;
                if(arrayDepth > 0)
                {
                    item.multiLineArray = true;
                }
                else if(tableDepth == 0)
                {
                    valueEnd = i;  // entry done; the newline is consumed next
                                   // round
                    break;
                }
                ++i;
                continue;
            }

            if(ch != u'\r' && !ch.isSpace())
                markContent();
            ++i;
        }

        if(item.multiLineArray)
        {
            item.arrayCount    = completed;
            item.arrayPre      = preC;
            item.arrayTrailing = trailing;
            item.arrayEnd      = endC;
        }
        item.rawValue = text.mid(valueStart, valueEnd - valueStart).trimmed();
        item.comment  = trailingComment;
        items->append(item);
        skipToLineEnd();
    }

    return true;
}

// ---------------------------------------------------------------------------
// Emission, following the examples of the TOML specification
// ---------------------------------------------------------------------------

// Values directly assigned to a key get spaces inside the outermost brackets
// (spec: "integers = [ 1, 2, 3 ]"); nested containers stay compact
// (spec: "nested_arrays_of_ints = [ [ 1, 2 ], [3, 4, 5] ]"). Inline tables
// keep the "{ k = v }" form written by QTomlWriter::writeValue.
QString specValue(const QTomlValue& value)
{
    if(value.type() != QTomlValue::Array)
        return QTomlWriter::writeValue(value);
    const QTomlArray array = value.toArray();
    if(array.isEmpty())
        return u"[]"_s;
    QStringList parts;
    parts.reserve(array.size());
    for(const QTomlValue& element: array)
        parts.append(QTomlWriter::writeValue(element));
    return u"[ "_s + parts.join(u", "_s) + u" ]"_s;
}

// ---------------------------------------------------------------------------
// Tidy transformations (-d, --utc, -s, -U, -F): all idempotent, all strictly
// value preserving (or spelling-only).
// ---------------------------------------------------------------------------

// -d, text level only: 'T' and 'Z' uppercase, never a space separator.
// The parser already stores canonical date text (scanDateTime), so this is
// a no-op on parsed documents; fractions are preserved either way because
// no QDateTime round trip is involved (Qt truncates to milliseconds).
QString normalizeDateText(const QString& raw)
{
    QString out = raw;
    if(out.size() > 10 && (out[10] == u' ' || out[10] == u't'))
        out[10] = u'T';
    if(out.endsWith(u'z'))
        out[out.size() - 1] = u'Z';
    return out;
}

// --utc, text level: shifts an offset date-time to UTC, keeping the
// fraction digits exactly. 'Z' date-times and local ones (no offset) are
// untouched. The offset is bounded by ±23:59, so the shift never crosses
// more than one day boundary.
QString normalizeDateTextToUtc(const QString& raw)
{
    static const QRegularExpression re(
            u"^(\\d{4}-\\d{2}-\\d{2})[Tt ](\\d{2}):(\\d{2})"
            "(?::(\\d{2})(\\.\\d+)?)?([zZ]|[+-]\\d{2}:\\d{2})$"_s);
    const auto m = re.match(raw);
    if(!m.hasMatch())
        return raw;
    const QString suffix = m.captured(6);
    if(suffix == u'Z' || suffix == u'z')
        return raw;
    const int sign = suffix[0] == u'-' ? -1 : 1;
    const int offsetMinutes
            = suffix.mid(1, 2).toInt() * 60 + suffix.mid(4, 2).toInt();
    const QDate date = QDate::fromString(m.captured(1), u"yyyy-MM-dd"_s);
    const QTime time
            = QTime(m.captured(2).toInt(), m.captured(3).toInt(),
                    m.captured(4).isEmpty() ? 0 : m.captured(4).toInt());
    if(!date.isValid() || !time.isValid())
        return raw;
    const qint64 total = time.msecsSinceStartOfDay() / 1000
                         - qint64(sign) * offsetMinutes * 60;
    const qint64 dayShift
            = total < 0 ? (total - 86399) / 86400 : total / 86400;
    const int   shifted = int(total - dayShift * 86400);
    const QTime newTime = QTime::fromMSecsSinceStartOfDay(shifted * 1000);
    const QDate newDate = date.addDays(int(dayShift));
    QString     text    = newDate.toString(u"yyyy-MM-dd"_s) + u'T'
                   + newTime.toString(u"HH:mm"_s);
    if(!m.captured(4).isEmpty())
        text += u':' + m.captured(4);
    if(!m.captured(5).isEmpty())
        text += m.captured(5);
    text += u'Z';
    return text;
}

// Walks the tree and rewrites the raw text of the date/time values.
void transformDateValues(QTomlValue& value, bool normalize, bool utc)
{
    if(value.isObject())
    {
        QTomlObject       table = value.toObject();
        const QStringList keys  = table.keys();
        for(const QString& key: keys)
        {
            QTomlValue child = table[key];
            transformDateValues(child, normalize, utc);
            table[key] = child;
        }
        value.setObject(table);
    }
    else if(value.isArray())
    {
        QTomlArray array = value.toArray();
        for(qsizetype k = 0; k < array.size(); ++k)
        {
            QTomlValue child = array[k];
            transformDateValues(child, normalize, utc);
            array[k] = child;
        }
        value.setArray(array);
    }
    else if(value.isOffsetDateTime() || value.isLocalDateTime()
            || value.isLocalDate() || value.isLocalTime())
    {
        QString text = value.rawText();
        if(normalize)
            text = normalizeDateText(text);
        if(utc && value.isOffsetDateTime())
            text = normalizeDateTextToUtc(text);
        if(text != value.rawText())
            value = QTomlValue::raw(value.type(), text);
    }
}

// -s: sorts the entries of each block of table. The order of the headers
// (including every [[aot]] instance) is preserved. Standalone comments
// travel with the entry that follows them, trailing comments travel with
// their entry. Blank lines inside a block are dropped; blank lines before
// a header are kept as section separation. Sorting follows the code-point
// order of the full (dotted) key as written.
void sortEntries(QList<ScanItem>* items)
{
    struct Group
    {
        QList<ScanItem> preComments;
        ScanItem        entry;
    };
    QList<ScanItem> out;
    QList<Group>    block;
    QList<ScanItem> pendingComments;
    int             pendingBlanks = 0;

    auto flushBlock = [&]()
    {
        std::stable_sort(
                block.begin(), block.end(), [](const Group& a, const Group& b)
                { return joinPath(a.entry.path) < joinPath(b.entry.path); });
        for(const Group& group: block)
        {
            for(const ScanItem& comment: group.preComments)
                out.append(comment);
            out.append(group.entry);
        }
        block.clear();
    };

    for(const ScanItem& item: *items)
    {
        switch(item.kind)
        {
            case ScanItem::Kind::Comment:
                pendingComments.append(item);
                break;
            case ScanItem::Kind::Blank:
                ++pendingBlanks;
                break;
            case ScanItem::Kind::Entry:
            {
                Group group;
                group.preComments = pendingComments;
                group.entry       = item;
                block.append(group);
                pendingComments.clear();
                pendingBlanks = 0;  // blank inside a block: dropped
                break;
            }
            case ScanItem::Kind::Header:
                flushBlock();
                if(pendingBlanks > 0)
                {
                    ScanItem blank;
                    blank.kind   = ScanItem::Kind::Blank;
                    blank.blanks = pendingBlanks;
                    out.append(blank);
                    pendingBlanks = 0;
                }
                for(const ScanItem& comment: pendingComments)
                    out.append(comment);
                pendingComments.clear();
                out.append(item);  // headers never move
                break;
        }
    }
    flushBlock();
    if(pendingBlanks > 0)
    {
        ScanItem blank;
        blank.kind   = ScanItem::Kind::Blank;
        blank.blanks = pendingBlanks;
        out.append(blank);
    }
    out.append(pendingComments);
    *items = out;
}

// -U: de-inlines inline tables. An entry whose value is an inline table
// becomes a [table] header (carrying the entry's trailing comment) placed
// at the end of its block, followed by one entry per child. Nested inline
// tables are de-inlined by repeating the pass (the new entries are scanned
// again, each pass removing one nesting level). Inline tables inside
// arrays are never touched. Returns false when no entry was unfolded.
bool unfoldInlineTablesOnce(QList<ScanItem>* items, const QTomlObject& root)
{
    QHash<QString, int> aotCounters;
    QList<ScanItem>     out;
    bool                changed = false;
    QList<ScanItem>     block;  // buffer of the current block
    QList<ScanItem>     unfolded;

    auto resolve = [&](const QStringList& path, QTomlValue* result)
    { return resolvePath(root, path, aotCounters, result); };

    auto flushBlock = [&]()
    {
        out.append(block);
        out.append(unfolded);
        block.clear();
        unfolded.clear();
    };

    for(const ScanItem& item: *items)
    {
        if(item.kind == ScanItem::Kind::Header)
        {
            flushBlock();
            if(item.arrayOfTables)
            {
                const QString acc         = joinPath(item.path);
                aotCounters[acc]          = aotCounters.value(acc) + 1;
                const QList<QString> keys = aotCounters.keys();
                for(const QString& key: keys)
                {
                    if(key != acc && key.startsWith(acc + u'\x01'))
                        aotCounters.remove(key);
                }
            }
            out.append(item);
            continue;
        }
        if(item.kind != ScanItem::Kind::Entry)
        {
            block.append(item);
            continue;
        }
        QTomlValue value;
        if(!resolve(item.path, &value) || !value.isObject())
        {
            block.append(item);
            continue;
        }
        // Inline table: [table] header at the end of the block (the
        // trailing comment becomes a header comment), then one entry per
        // child, in document order
        changed = true;
        ScanItem header;
        header.kind    = ScanItem::Kind::Header;
        header.path    = item.path;
        header.comment = item.comment;
        unfolded.append(header);
        const QTomlObject table = value.toObject();
        for(const QString& key: table.keys())
        {
            ScanItem child;
            child.kind = ScanItem::Kind::Entry;
            child.path = item.path + QStringList{key};
            child.key  = QStringList{key};
            unfolded.append(child);
        }
    }
    flushBlock();
    if(changed)
        *items = out;
    return changed;
}

// -F: folds [table] headers into inline tables. Strict policy: only
// blocks without any comment (header comment, entry comments, standalone
// comments — inline tables cannot carry comments), with only simple
// single-segment entries, no [[aot]] header, no descendant table, an
// enclosing context equal to the table's parent (the folded entry lands
// where the header stands), and — when a width is set — an inline form
// that fits the width. The inline form is the one flushRun re-emits
// (specValue of the resolved value).
bool foldTables(QList<ScanItem>*       items,
                const QTomlObject&     root,
                const TomlPp::Options& options)
{
    // Header paths and their AoT flag, to detect descendant tables
    QList<QPair<QStringList, bool>> headers;
    for(const ScanItem& item: *items)
    {
        if(item.kind == ScanItem::Kind::Header)
            headers.append({item.path, item.arrayOfTables});
    }

    QHash<QString, int> aotCounters;
    QList<ScanItem>     out;
    bool                changed = false;
    QStringList         enclosing;  // table context: path of the previous
                                    // header in document order
    qsizetype i = 0;
    while(i < items->size())
    {
        const ScanItem& item = items->at(i);
        if(item.kind != ScanItem::Kind::Header || item.arrayOfTables
           || !item.comment.isEmpty())
        {
            if(item.kind == ScanItem::Kind::Header)
            {
                enclosing = item.path;
                if(item.arrayOfTables)
                {
                    const QString acc         = joinPath(item.path);
                    aotCounters[acc]          = aotCounters.value(acc) + 1;
                    const QList<QString> keys = aotCounters.keys();
                    for(const QString& key: keys)
                    {
                        if(key != acc && key.startsWith(acc + u'\x01'))
                            aotCounters.remove(key);
                    }
                }
            }
            out.append(item);
            ++i;
            continue;
        }
        // Collect the block: entries up to the next header
        qsizetype       j        = i + 1;
        bool            foldable = true;
        QList<ScanItem> blockEntries;
        for(; j < items->size(); ++j)
        {
            const ScanItem& entry = items->at(j);
            if(entry.kind == ScanItem::Kind::Header)
                break;
            if(entry.kind == ScanItem::Kind::Comment)
            {
                foldable = false;
                break;
            }
            if(entry.kind == ScanItem::Kind::Blank)
                continue;  // dropped when folding
            if(!entry.comment.isEmpty() || entry.key.size() != 1
               || entry.multiLineArray)
            {
                foldable = false;
                break;
            }
            blockEntries.append(entry);
        }
        // A descendant table or [[aot]] keeps the block unfolded
        if(foldable)
        {
            for(const auto& header: headers)
            {
                if(header.first != item.path
                   && header.first.size() > item.path.size()
                   && header.first.mid(0, item.path.size()) == item.path)
                {
                    foldable = false;
                    break;
                }
            }
        }
        // The folded entry lands in the enclosing table (the context of
        // its position in the file): that context must be the parent of
        // the folded table, or the root for a depth-1 table
        if(foldable
           && (item.path.size() != enclosing.size() + 1
               || item.path.mid(0, enclosing.size()) != enclosing))
        {
            foldable = false;
        }
        QTomlValue value;
        if(foldable && !resolvePath(root, item.path, aotCounters, &value))
            foldable = false;
        if(foldable && !value.isObject())
            foldable = false;
        QString inlineForm;
        if(foldable)
        {
            // The inline form emitted by flushRun is specValue of the
            // resolved value; the width test uses the same text
            inlineForm = specValue(value);
            const QString keyPart
                    = QString(qMax(0, item.path.size() - 1) * options.indent,
                              u' ')
                      + canonicalPath(item.key);
            if(options.width > 0 && !options.compact
               && keyPart.size() + 3 + inlineForm.size() > options.width)
                foldable = false;
        }
        if(!foldable)
        {
            out.append(item);
            enclosing = item.path;  // the block stays: it is now the
                                    // enclosing table for what follows
            ++i;
            continue;
        }
        ScanItem foldedEntry;
        changed              = true;
        foldedEntry.kind     = ScanItem::Kind::Entry;
        foldedEntry.path     = item.path;
        foldedEntry.key      = QStringList{item.path.last()};
        foldedEntry.rawValue = inlineForm;
        out.append(foldedEntry);
        i = j;  // skip the block
    }
    *items = out;
    return changed;
}

// ---------------------------------------------------------------------------
// String folding (toml-fmt): a basic string whose single-line form does not
// fit the width is re-emitted as a multi-line basic string cut at spaces,
// with '\' end-of-line continuations. The space at the cut stays at the end
// of the line, before the '\': the value is preserved byte for byte (the
// backslash trims the newline and the following indentation, not the space)
// and the line ends with '\', so the space is not trailing whitespace.
// Only basic strings can be folded; literal strings have no escapes.
// ---------------------------------------------------------------------------

// Escaped content of a multi-line basic string: the same escapes as
// QTomlWriter, but literal newlines stay literal (they are content in the
// multi-line form) and without the surrounding quotes.
QString escapeMlineContent(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for(const QChar c: text)
    {
        switch(c.unicode())
        {
            case u'\n':
                out += c;
                continue;
            case u'\b':
                out += u"\\b";
                continue;
            case u'\t':
                out += u"\\t";
                continue;
            case u'\f':
                out += u"\\f";
                continue;
            case u'\r':
                out += u"\\r";
                continue;
            case u'"':
                out += u"\\\"";
                continue;
            case u'\\':
                out += u"\\\\";
                continue;
            default:
                break;
        }
        if(c.unicode() < 0x20 || c.unicode() == 0x7F)
        {
            out += u"\\u"_s
                   + QString::number(c.unicode(), 16).rightJustified(4, u'0');
        }
        else
        {
            out += c;
        }
    }
    return out;
}

// Folds a string value into a multi-line basic string cut at spaces.
// valueCol is the column at which the opening """ stands; the continuation
// lines are indented to the same column (the '\' eats that indentation).
// Lines that follow a literal newline of the value start at column 0: an
// indentation there would become part of the value. If endCol is given, it
// receives the column just past the last character. Returns an empty string
// when there is no fold point (the caller keeps the single-line form).
QString foldBasicString(const QTomlValue& value,
                        int               valueCol,
                        int               width,
                        int*              endCol = nullptr)
{
    if(value.type() != QTomlValue::String)
        return {};
    const QString raw = value.toString();
    // A '"' as last character must be escaped: '"""' right after it would
    // be read as part of the content and the string would not close.
    const QString content
            = raw.endsWith(u'"')
                      ? escapeMlineContent(raw.left(raw.size() - 1)) + u"\\\""
                      : escapeMlineContent(raw);

    enum class Sep
    {
        None,    // first line
        Fold,    // separated by '\' + newline (indentation allowed)
        Newline  // separated by a literal newline of the value (no indent)
    };
    struct FoldLine
    {
        QString text;
        Sep     sep = Sep::None;
    };
    QList<FoldLine> lines;

    const bool ledNewline = content.startsWith(u'\n');
    // A literal newline right after """ would be trimmed by the parser:
    // emitted escaped instead (it takes two columns on the first line).
    const int firstCol = valueCol + 3 + (ledNewline ? 2 : 0);

    // Greedy wrap of one physical segment (between two literal newlines of
    // the value) at spaces: every cut line ends with its space, followed
    // by '\' — the backslash eats the newline and the next indentation,
    // never the space, so the value is preserved byte for byte.
    auto wrapSegment = [&](const QString& segment, int col0, Sep firstSep)
    {
        int     lineStart = col0;
        Sep     sep       = firstSep;
        int     i         = 0;
        QString line;
        while(i < segment.size())
        {
            const int sp        = segment.indexOf(u' ', i);
            const int tokenEnd  = sp == -1 ? segment.size() : sp + 1;
            const int tokenSize = tokenEnd - i;
            // The '\' closing a cut line takes one column too: the
            // physical line must stay within the width
            if(!line.isEmpty()
               && lineStart + line.size() + tokenSize + 1 > width)
            {
                // line ends with its last space (mid-segment tokens always
                // end with one); the token moves to the next line
                lines.append({line, sep});
                sep       = Sep::Fold;
                lineStart = valueCol;
                line.clear();
            }
            line += segment.mid(i, tokenSize);
            i = tokenEnd;
        }
        lines.append({line, sep});
    };

    int pos      = ledNewline ? 1 : 0;
    int segStart = pos;
    Sep segSep   = Sep::None;
    for(; pos <= content.size(); ++pos)
    {
        if(pos == content.size() || content.at(pos) == u'\n')
        {
            wrapSegment(content.mid(segStart, pos - segStart),
                        segSep == Sep::None ? firstCol : 0, segSep);
            segStart = pos + 1;
            segSep   = Sep::Newline;
        }
    }

    int foldCount = 0;
    for(const FoldLine& l: lines)
    {
        if(l.sep == Sep::Fold)
            ++foldCount;
    }
    // Without a fold point the multi-line form only helps when the value
    // carries literal newlines (the single-line form escapes them); a
    // one-word value without newlines stays on its single line.
    if(foldCount == 0 && !raw.contains(u'\n'))
        return {};

    QString text = u"\"\"\""_s;
    if(ledNewline)
        text += u"\\n";  // escaped: a raw one would be trimmed by the parser
    int col = valueCol + 3 + (ledNewline ? 2 : 0);
    for(int k = 0; k < lines.size(); ++k)
    {
        const FoldLine& l = lines.at(k);
        if(k > 0)
        {
            if(l.sep == Sep::Fold)
            {
                text += u"\\\n"_s + QString(valueCol, u' ');
                col = valueCol;
            }
            else
            {
                text += u'\n';
                col = 0;
            }
        }
        text += l.text;
        col += l.text.size();
    }
    text += u"\"\"\"";
    col += 3;
    if(endCol)
        *endCol = col;
    return text;
}

// Source form of a string value, from its raw text: single-line or
// multi-line, basic or literal. Other: not a string.
enum class StrForm
{
    Other,
    Basic1,
    Literal1,
    Basic3,
    Literal3
};

StrForm strForm(const QString& raw)
{
    if(raw.startsWith(u"'''"_s))
        return StrForm::Literal3;
    if(raw.startsWith(u"\"\"\""_s))
        return StrForm::Basic3;
    if(raw.startsWith(u'\''))
        return StrForm::Literal1;
    if(raw.startsWith(u'"'))
        return StrForm::Basic1;
    return StrForm::Other;
}

QString joinPath(const QStringList& path)
{
    QString acc;
    for(const QString& segment: path)
    {
        if(!acc.isEmpty())
            acc += u'\x01';
        acc += segment;
    }
    return acc;
}

// toml-fmt array layout, in the style of the specification example:
//   points = [ { x = 1, y = 2, z = 3 },
//              { x = 7, y = 8, z = 9 },
//              { x = 2, y = 4, z = 8 } ]
// Scalar elements are packed greedily, as many per line as the width
// allows; array and table elements always start their own line ("one per
// line above"), and a nested array too wide for its line is laid out
// recursively. The continuation lines are aligned under the first
// element; ']' follows the last element. bracketCol is the column at
// which the '[' stands on the first line (the caller has already written
// everything before it); the returned text starts with "[ ".
QString renderFmtArray(const QTomlArray& array, int bracketCol, int width)
{
    const QString continuation(bracketCol + 2, u' ');
    QString       text  = u"[ "_s;
    int           col   = bracketCol + 2;  // absolute column of the next char
    bool          first = true;
    bool          prevFolded = false;  // previous element was a folded string
    for(int k = 0; k < array.size(); ++k)
    {
        const QTomlValue& element   = array.at(k);
        const bool        container = element.isArray() || element.isObject();
        const bool        last      = k == array.size() - 1;
        // specValue: canonical form, padded like every inline value
        const QString elemText = specValue(element);

        if(!first
           && (container || prevFolded
               || col + elemText.size() + (last ? 0 : 1) > width))
        {
            text += u'\n';
            text += continuation;
            col = continuation.size();
        }
        else if(!first)
        {
            text += u' ';
            ++col;
        }

        // A nested array too wide for its line is laid out recursively,
        // its own '[' starting right here
        if(container && element.isArray() && element.toArray().size() >= 2
           && col + elemText.size() + 2 > width)
        {
            const QString nested
                    = renderFmtArray(element.toArray(), col, width);
            text += nested;
            col = int(nested.size() - nested.lastIndexOf(u'\n') - 1);
        }
        else if(!container && element.isString()
                && col + elemText.size() + (last ? 0 : 1) > width)
        {
            // A string that does not fit even alone on its line is folded
            // into a multi-line basic string; the next element goes back
            // to its own line
            int           endCol = 0;
            const QString folded
                    = foldBasicString(element, col, width, &endCol);
            if(!folded.isEmpty())
            {
                text += folded;
                col        = endCol;
                prevFolded = true;
            }
            else
            {
                text += elemText;
                col += elemText.size();
            }
        }
        else
        {
            text += elemText;
            col += elemText.size();
        }
        if(!last)
        {
            text += u',';
            ++col;
        }
        first = false;
    }
    text += u" ]"_s;
    return text;
}

// A multi-line array written by the user keeps its per-element layout
// only if it carries comments; otherwise toml-fmt re-renders it in the
// canonical form above (or collapses it back to one line).
bool arrayHasComments(const ScanItem& item)
{
    for(const QStringList& lines: item.arrayPre)
    {
        if(!lines.isEmpty())
            return true;
    }
    for(const QString& trailing: item.arrayTrailing)
    {
        if(!trailing.isEmpty())
            return true;
    }
    return !item.arrayEnd.isEmpty();
}

// Resolves an entry path in the tree, descending into the current instance
// of arrays of tables (one counter per path, advanced by the [[aot]] headers
// seen so far). Shared by the emitter and the -U/-F transformations.
bool resolvePath(const QTomlObject&   root,
                 const QStringList&   path,
                 QHash<QString, int>& aotCounters,
                 QTomlValue*          result)
{
    QTomlValue current(root);
    QString    acc;
    for(int k = 0; k < path.size(); ++k)
    {
        if(!acc.isEmpty())
            acc += u'\x01';
        acc += path[k];
        if(current.type() != QTomlValue::Object)
            return false;
        QTomlValue value = current.toObject().value(path[k]);
        if(k + 1 < path.size())
        {
            if(value.type() == QTomlValue::Array)
            {
                const int index = aotCounters.value(acc) - 1;
                if(index < 0)
                    return false;
                const QTomlArray array = value.toArray();
                if(index >= array.size())
                    return false;
                value = array.at(index);
            }
            else if(value.type() != QTomlValue::Object)
            {
                return false;
            }
        }
        current = value;
    }
    *result = current;
    return true;
}

bool emitItems(const QList<ScanItem>& items,
               const QTomlObject&     root,
               const TomlPp::Options& options,
               QString*               out,
               QString*               error)
{
    QHash<QString, int> aotCounters;
    QString&            text = *out;

    auto indentOf = [&](int width)
    { return options.compact ? QString() : QString(width, u' '); };

    // Resolves an entry path in the tree, descending into the current
    // instance of arrays of tables
    auto lookup = [&](const QStringList& path, QTomlValue* result) -> bool
    { return resolvePath(root, path, aotCounters, result); };

    // Renders an array over several lines, one element per line: input
    // multi-line arrays (with their per-element comments), or arrays that
    // toml-fmt wraps because the single-line form exceeds the width.
    auto renderMultilineArray
            = [&](const ScanItem& item, const QTomlArray& array,
                  const QString& indents) -> QString
    {
        const QString elementIndent
                = options.compact ? QString() : indents + u"  "_s;
        QString value = u"[\n"_s;
        for(int k = 0; k < array.size(); ++k)
        {
            if(item.multiLineArray && !options.stripComments)
            {
                if(k < item.arrayPre.size())
                {
                    for(const QString& cm: item.arrayPre.at(k))
                        value += elementIndent + u"# "_s + cm + u'\n';
                }
            }
            value += elementIndent + QTomlWriter::writeValue(array.at(k));
            if(k < array.size() - 1)
                value += u',';
            if(item.multiLineArray && !options.stripComments
               && k < item.arrayTrailing.size()
               && !item.arrayTrailing.at(k).isEmpty())
                value += u" # "_s + item.arrayTrailing.at(k);
            value += u'\n';
        }
        if(item.multiLineArray && !options.stripComments)
        {
            for(const QString& cm: item.arrayEnd)
                value += elementIndent + u"# "_s + cm + u'\n';
        }
        value += indents + u']';
        return value;
    };

    // A run: consecutive entries of the same table (blank lines and table
    // headers break it; standalone comments do not). toml-fmt aligns the
    // '=' and the trailing comments inside a run, and wraps arrays whose
    // single-line form would exceed the width.
    struct EntryRender
    {
        const ScanItem* item = nullptr;
        QString         keyPart;      // indent + key, without " = "
        QString         inlineValue;  // single-line form of the value
        QString         rawValue;     // value as written in the source
        QTomlValue      value;
        bool            multiLine = false;  // multi-line array as written
    };
    struct RunPiece
    {
        bool        isComment = false;
        QString     comment;
        EntryRender entry;
    };
    QList<RunPiece> run;

    auto flushRun = [&]() -> bool
    {
        if(run.isEmpty())
            return true;
        int keyCol = 0;
        if(options.align && !options.compact)
        {
            for(const RunPiece& piece: run)
            {
                if(!piece.isComment)
                    keyCol = qMax(keyCol, piece.entry.keyPart.size());
            }
        }

        // Rendering of every entry, after the wrap decision. In fmt mode
        // (align + width), a multi-line array written by the user keeps
        // its layout only if it carries comments; otherwise it is
        // re-rendered canonically: inline if it fits, else the aligned
        // greedy form.
        struct Rendered
        {
            QString value;  // full value text (may span several lines)
            bool    multiLine = false;
        };
        QList<Rendered> rendered;
        rendered.reserve(run.size());
        // A width is active even with --no-align: a user-written multi-line
        // array is re-rendered canonically (unless it carries comments) —
        // this is what makes the formatting idempotent: the greedy aligned
        // form of the first pass is recognized and re-emitted unchanged.
        const bool canonMode = options.width > 0 && !options.compact;
        for(const RunPiece& piece: run)
        {
            if(piece.isComment)
                continue;
            const EntryRender& r = piece.entry;
            Rendered           out;
            // Wrapping does not depend on alignment (--no-align -w wraps
            // too); the tested width is that of the actual line (padded
            // key in align mode, raw otherwise: keyCol is 0).
            const bool wrap
                    = options.width > 0 && !options.compact
                      && r.value.isArray() && r.value.toArray().size() >= 2
                      && keyCol + 3 + r.inlineValue.size() > options.width;
            if(r.multiLine && (!canonMode || arrayHasComments(*r.item)))
            {
                if(r.value.type() != QTomlValue::Array
                   || r.value.toArray().size() != r.item->arrayCount)
                {
                    *error = u"toml-pp: array layout mismatch for '"_s
                             + canonicalPath(r.item->path) + u'\'';
                    run.clear();
                    return false;
                }
                const int depth = r.item->path.size() - r.item->key.size();
                out.value       = renderMultilineArray(
                        *r.item, r.value.toArray(),
                        indentOf(depth * options.indent));
                out.multiLine = true;
            }
            else if(wrap)
            {
                const QString padded
                        = r.keyPart
                          + QString(keyCol - r.keyPart.size(), u' ');
                out.value     = renderFmtArray(r.value.toArray(),
                                               padded.size() + 3, options.width);
                out.multiLine = true;
            }
            else
            {
                // Strings: the canonical single-line form is used only if
                // it fits the width; otherwise the source form is kept —
                // basic strings are folded into a multi-line basic string
                // ('\' continuations, value preserved), literal strings are
                // kept verbatim (a literal has no escapes: folding it
                // would change the value), single-line or multi-line.
                const StrForm form     = strForm(r.rawValue);
                const int     keyWidth = options.align && !options.compact
                                                 ? keyCol
                                                 : r.keyPart.size();
                const bool    overflow = options.width > 0 && !options.compact
                                      && keyWidth + 3 + r.inlineValue.size()
                                                 > options.width;
                if(form == StrForm::Other || !overflow)
                {
                    out.value = r.inlineValue;
                }
                else if(form == StrForm::Literal1
                        || form == StrForm::Literal3)
                {
                    out.value     = r.rawValue;
                    out.multiLine = form == StrForm::Literal3;
                }
                else
                {
                    const QString padded
                            = r.keyPart
                              + QString(keyWidth - r.keyPart.size(), u' ');
                    const QString folded = foldBasicString(
                            r.value, padded.size() + 3, options.width);
                    if(!folded.isEmpty())
                    {
                        out.value     = folded;
                        out.multiLine = true;
                    }
                    else
                    {
                        out.value = r.inlineValue;
                    }
                }
            }
            rendered.append(out);
        }

        // Column of the trailing comments: the longest single-line entry
        // of the run that carries a comment (a long entry without comment
        // must not push the comments of the others far to the right)
        int commentCol = -1;
        if(options.align && !options.compact && !options.stripComments)
        {
            for(int k = 0; k < rendered.size(); ++k)
            {
                const RunPiece& piece = run.at(k);
                if(!rendered.at(k).multiLine && !piece.isComment
                   && !piece.entry.item->comment.isEmpty())
                {
                    commentCol
                            = qMax(commentCol,
                                   keyCol + 3 + rendered.at(k).value.size());
                }
            }
        }

        int next = 0;
        for(const RunPiece& piece: run)
        {
            if(piece.isComment)
            {
                text += u"# "_s + piece.comment + u'\n';
                continue;
            }
            const EntryRender& r    = piece.entry;
            const Rendered&    line = rendered.at(next++);
            const QString      padded
                    = options.align && !options.compact
                              ? r.keyPart
                                        + QString(keyCol - r.keyPart.size(),
                                                  u' ')
                              : r.keyPart;
            text += padded + u" = "_s + line.value;
            if(!options.stripComments && !r.item->comment.isEmpty())
            {
                if(line.multiLine)
                {
                    // A multi-line value has no single alignment column
                    text += u" # "_s + r.item->comment;
                }
                else
                {
                    const int width = padded.size() + 3 + line.value.size();
                    text += QString(qMax(commentCol, width) - width + 1, u' ')
                            + u"# "_s + r.item->comment;
                }
            }
            text += u'\n';
        }
        run.clear();
        return true;
    };

    for(const ScanItem& item: items)
    {
        switch(item.kind)
        {
            case ScanItem::Kind::Blank:
                if(flushRun() != true)
                    return false;
                if(!options.compact && !text.isEmpty())
                    text += u'\n';
                break;

            case ScanItem::Kind::Comment:
                if(!options.stripComments)
                {
                    RunPiece piece;
                    piece.isComment = true;
                    piece.comment   = item.comment;
                    run.append(piece);
                }
                break;

            case ScanItem::Kind::Header:
            {
                if(flushRun() != true)
                    return false;
                if(!options.compact && !text.isEmpty()
                   && !text.endsWith(u"\n\n"_s))
                    text += u'\n';
                text += (item.arrayOfTables ? u"[["_s : u"["_s)
                        + canonicalPath(item.path)
                        + (item.arrayOfTables ? u"]]"_s : u"]"_s);
                if(!options.stripComments && !item.comment.isEmpty())
                    text += u" # "_s + item.comment;
                text += u'\n';
                if(item.arrayOfTables)
                {
                    aotCounters[joinPath(item.path)]++;
                    // A new array-of-tables instance invalidates the
                    // element counters of its descendants: [[fruit]]
                    // (banana) must not inherit the [[fruit.variety]]
                    // counter of the previous [[fruit]] (apple).
                    const QString prefix = joinPath(item.path) + u'\x01';
                    for(auto it = aotCounters.begin();
                        it != aotCounters.end();)
                    {
                        if(it.key().startsWith(prefix))
                            it = aotCounters.erase(it);
                        else
                            ++it;
                    }
                }
                break;
            }

            case ScanItem::Kind::Entry:
            {
                QTomlValue value;
                if(!lookup(item.path, &value))
                {
                    *error = u"toml-pp: cannot resolve key '"_s
                             + canonicalPath(item.path) + u'\'';
                    return false;
                }
                const int     depth   = item.path.size() - item.key.size();
                const QString indents = indentOf(depth * options.indent);
                RunPiece      piece;
                piece.entry.item        = &item;
                piece.entry.keyPart     = indents + canonicalPath(item.key);
                piece.entry.inlineValue = specValue(value);
                piece.entry.rawValue    = item.rawValue;
                piece.entry.value       = value;
                piece.entry.multiLine   = item.multiLineArray;
                run.append(piece);
                break;
            }
        }
    }

    if(flushRun() != true)
        return false;
    if(!text.isEmpty() && !text.endsWith(u'\n'))
        text += u'\n';
    return true;
}

}  // namespace

bool TomlPp::format(const QString& input,
                    const Options& options,
                    QString*       out,
                    QString*       error)
{
    out->clear();

    // Validation first: a document that does not parse is not formatted
    QTomlParseError     parseError;
    const QTomlDocument document
            = QTomlDocument::fromToml(input, &parseError);
    if(parseError.error != QTomlParseError::NoError)
    {
        int line = 0, column = 0;
        lineColumn(input, parseError.offset, &line, &column);
        *error = u"toml-pp: %1 at %2:%3"_s.arg(parseError.errorString())
                         .arg(line)
                         .arg(column);
        return false;
    }

    QList<ScanItem> items;
    if(!scanLayout(input, &items, error))
        return false;

    // Tidy pipeline: dates first (value spelling), then the table-layout
    // transforms, then the entry sort (so that -s also orders the entries
    // created by -U and the entry produced by -F). -U and -F are
    // exclusive (usage error, checked by the tools).
    QTomlObject root = document.object();
    if(options.normalizeDates || options.utc)
    {
        QTomlValue rootValue(root);
        transformDateValues(rootValue, options.normalizeDates, options.utc);
        root = rootValue.toObject();
    }
    if(options.unfold)
    {
        while(unfoldInlineTablesOnce(&items, root))
        {
        }  // repeat until stable: nested inline tables, one level per pass
    }
    if(options.fold)
    {
        while(foldTables(&items, root, options))
        {
        }  // repeat until stable: folding [a.b] into [a] can make [a]
           // itself foldable at the next pass
    }
    if(options.sortKeys)
        sortEntries(&items);

    if(!emitItems(items, root, options, out, error))
        return false;
    // No orphan trailing blank lines (e.g. a trailing comment removed by
    // --strip-comments): exactly one final newline.
    while(out->endsWith(u"\n\n"_s))
        out->chop(1);
    if(!out->isEmpty() && !out->endsWith(u'\n'))
        *out += u'\n';
    return true;
}
