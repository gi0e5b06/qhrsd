// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qhrsdcontainer_p.h"

#include "parsestats_p.h"

#include <QtCore/qstringview.h>
#include <QtCore/qtimezone.h>
#include <QtCore/qutf8stringview.h>

#include <charconv>
#include <cstring>
#include <utility>

namespace osange
{
namespace hrsd
{

// Layout limits enforced by appendRaw (12-byte element: 32-bit offset,
// 32-bit length).
static constexpr quint64 MaxByteData = 0xFFFF'FFFFull;

static_assert(sizeof(QHrsdContainer::Element) == 12);

// Iterative teardown: children whose last owner is this container are
// dismantled from an explicit stack, so a deeply nested tree never
// recurses once per level.
QHrsdContainer::~QHrsdContainer()
{
    std::vector<QHrsdContainer*> orphans;
    releaseChildren(orphans);
    while(!orphans.empty())
    {
        QHrsdContainer* orphan = orphans.back();
        orphans.pop_back();
        orphan->releaseChildren(orphans);
        delete orphan;  // childless now: its destructor does not recurse
    }
}

void QHrsdContainer::releaseChildren(std::vector<QHrsdContainer*>& orphans)
{
    // A child list still shared with another container keeps its
    // children alive: dropping our reference to the list is enough.
    if(m_children.isDetached())
    {
        for(QExplicitlySharedDataPointer<QHrsdContainer>& child: m_children)
        {
            QHrsdContainer* raw = child.take();
            if(raw != nullptr && !raw->ref.deref())
                orphans.push_back(raw);
        }
    }
    m_children.clear();
}

QHrsdContainer::Element
        QHrsdContainer::appendRaw(quint8 tag, const char* bytes, quint32 len)
{
    Element element;
    element.w0 = quint32(appendBytes(bytes, len));
    element.w1 = len;
    element.t  = tag;
    m_elements.push_back(element);
    ++QTomlParseStats::elements;
    indexAppended(size() - 1);
    return element;
}

qsizetype QHrsdContainer::appendBytes(const char* bytes, quint32 len)
{
    const quint64 offset = quint64(m_byteData.size());
    // Hard layout limit (32-bit offsets): fail like an oversized Qt
    // container rather than truncate the offset silently.
    if(offset + len > MaxByteData)
        qBadAlloc();
    m_byteData.append(bytes, qsizetype(len));
    QTomlParseStats::bytes += len;
    return qsizetype(offset);
}

QHrsdContainer::Element
        QHrsdContainer::appendChild(quint8 tag, const QHrsdContainer* child)
{
    Element element;
    element.w0 = quint32(m_children.size());
    element.t  = tag;
    m_children.append(QExplicitlySharedDataPointer<QHrsdContainer>(
            const_cast<QHrsdContainer*>(child)));
    m_elements.push_back(element);
    indexAppended(size() - 1);
    ++QTomlParseStats::children;
    ++QTomlParseStats::elements;
    return element;
}

void QHrsdContainer::indexAppended(qsizetype pos)
{
    if(!m_keyIndexBuilt || (pos & 1) != 0)
        return;
    const Element& key = m_elements[size_t(pos)];
    if(key.type() != Tag::String)  // not an object layout
    {
        dropKeyIndex();
        return;
    }
    const QByteArrayView bytes = rawView(key);
    if(m_keyIndex.constFind(bytes) == m_keyIndex.cend())
        m_keyIndex.insert(QByteArray(bytes), pos);
}

void QHrsdContainer::unindexKeys(qsizetype pos, qsizetype count)
{
    if(!m_keyIndexBuilt)
        return;
    for(qsizetype p = pos + (pos & 1); p < pos + count; p += 2)
    {
        const Element& key = m_elements[size_t(p)];
        if(key.type() != Tag::String)
        {
            dropKeyIndex();
            return;
        }
        // Only the entry of this very slot goes: an earlier occurrence of
        // the same key keeps its own position.
        const auto it = m_keyIndex.constFind(rawView(key));
        if(it != m_keyIndex.cend() && it.value() == p)
            m_keyIndex.erase(it);
    }
}

QHrsdContainer* QHrsdContainer::sliceOf(const Element& element) const
{
    auto* slice              = new QHrsdContainer;
    slice->m_origin          = m_origin;
    const QByteArrayView raw = rawView(element);
    slice->appendRaw(element.type(), raw.data(), quint32(raw.size()));
    return slice;
}

// The side cache is keyed by the element's position (not by the 32-bit
// field): the field keeps meaning "raw offset" for strings and dates
// even after their typed form is cached, so the writer can always copy
// bytes without materializing a QString.

QByteArrayView QHrsdContainer::rawView(const Element& element) const
{
    // Invalid for scalars cached inside the slot (their raw text is gone
    // by design; the writer re-encodes them from the binary form).
    Q_ASSERT(!(element.isCached() && !element.inSideTable()));
    Q_ASSERT(element.type() != Tag::Array && element.type() != Tag::Object);
    return QByteArrayView(m_byteData.constData() + element.w0,
                          qsizetype(element.w1));
}

QHrsdCacheEntry& QHrsdContainer::sideEntry(const Element& element) const
{
    // Position of the element within m_elements; the side table grows
    // lazily.
    const qsizetype pos = (&element - m_elements.data());
    Q_ASSERT(pos >= 0 && pos < qsizetype(m_elements.size()));
    if(qsizetype(m_side.size()) <= pos)
        m_side.resize(size_t(pos) + 1);
    return m_side[size_t(pos)];
}

// Decodes a Boolean/Integer/Float element to its 64-bit payload without
// touching the container (no slot write): safe on shared containers.
quint64 QHrsdContainer::computeScalar(const Element& element) const
{
    Q_ASSERT(!element.isCached());  // the raw text is gone once cached
    const QByteArrayView raw   = rawView(element);
    quint64              value = 0;
    switch(element.type())
    {
        case Tag::Boolean:
            value = quint64(raw == "true");
            break;
        case Tag::Integer:
        {
            // Raw text is the token without underscores: decimal, or
            // 0x/0o/0b prefixed (std::from_chars has no prefix logic).
            const char* first = raw.data();
            const char* last  = first + raw.size();
            int         base  = 10;
            if(last - first > 2 && first[0] == '0')
            {
                if(first[1] == 'x' || first[1] == 'X')
                {
                    base = 16;
                    first += 2;
                }
                else if(first[1] == 'o' || first[1] == 'O')
                {
                    base = 8;
                    first += 2;
                }
                else if(first[1] == 'b' || first[1] == 'B')
                {
                    base = 2;
                    first += 2;
                }
            }
            qint64 integer = 0;
            const auto [ptr, ec]
                    = std::from_chars(first, last, integer, base);
            Q_ASSERT(ec == std::errc() && ptr == last);
            value = quint64(integer);
            break;
        }
        case Tag::Float:
        {
            const char* first = raw.data();
            const char* last  = first + raw.size();
            if(first[0] == '+')  // from_chars rejects a leading '+'
                ++first;
            double real          = 0.0;
            const auto [ptr, ec] = std::from_chars(first, last, real);
            Q_ASSERT(ec == std::errc() && ptr == last);
            static_assert(sizeof(real) == sizeof(value));
            std::memcpy(&value, &real, sizeof(value));
            break;
        }
        default:
            Q_ASSERT(false);
            return 0;
    }
    return value;
}

void QHrsdContainer::convert(const Element& element) const
{
    if(element.isCached() || element.isEmptyKind())
        return;
    const quint64 value = computeScalar(element);
    // Cache inside the slot only when exclusively owned (isExclusive()):
    // a shared container is read-only by the implicit-sharing contract,
    // its caches refill after the copy-on-write detach.
    if(isExclusive())
    {
        setValue64(const_cast<Element&>(element), value);
        const_cast<Element&>(element).flags |= Cached;
    }
}

qint64 QHrsdContainer::toInteger(const Element& element) const
{
    Q_ASSERT(element.type() == Tag::Integer);
    if(!element.isCached())
        convert(element);
    // A shared container skips the slot cache: decode on the fly.
    return element.isCached() ? qint64(value64(element))
                              : qint64(computeScalar(element));
}

double QHrsdContainer::toFloat(const Element& element) const
{
    Q_ASSERT(element.type() == Tag::Float);
    if(!element.isCached())
        convert(element);
    double  real = 0.0;
    quint64 value
            = element.isCached() ? value64(element) : computeScalar(element);
    std::memcpy(&real, &value, sizeof(real));
    return real;
}

bool QHrsdContainer::toBoolean(const Element& element) const
{
    Q_ASSERT(element.type() == Tag::Boolean);
    if(!element.isCached())
        convert(element);
    return (element.isCached() ? value64(element) : computeScalar(element))
           != 0;
}

QString QHrsdContainer::toString(const Element& element) const
{
    Q_ASSERT(element.type() == Tag::String);
    if(element.isCached())  // SideTable: the QString is in the side table
        return sideEntry(element).string;
    const QString text = QString::fromUtf8(rawView(element));
    // Cache by position only when exclusively owned (a shared container
    // is read-only by the implicit-sharing contract); the raw bytes stay
    // in the element for the writer and for byte comparisons.
    if(isExclusive())
    {
        sideEntry(element).string = text;
        const_cast<Element&>(element).flags |= Cached | SideTable;
    }
    return text;
}

QDateTime QHrsdContainer::toDateTime(const Element& element) const
{
    const quint8 type = element.type();
    Q_ASSERT(type == Tag::OffsetDateTime || type == Tag::LocalDateTime);
    if(element.isCached())
        return sideEntry(element).dateTime;
    QString text = QString::fromUtf8(rawView(element));
    // LocalDateTime carries no offset: keep the Qt::LocalTime spec so the
    // round trip through toVariant()/fromVariant() stays LocalDateTime.
    QTimeZone zone = QTimeZone::LocalTime;
    if(type == Tag::OffsetDateTime)
    {
        if(text.endsWith(u'Z') || text.endsWith(u'z'))
        {
            text.chop(1);
            zone = QTimeZone::UTC;
        }
        else
        {
            // Canonical offset "+HH:MM" / "-HH:MM": positional lookup, the
            // '-' of the date must not interfere.
            const qsizetype len = text.size();
            if(len >= 6
               && (text.at(len - 6) == u'+' || text.at(len - 6) == u'-'))
            {
                const int hours
                        = QStringView(text).sliced(len - 5, 2).toInt();
                const int minutes
                        = QStringView(text).sliced(len - 2, 2).toInt();
                const int totalSeconds = hours * 3600 + minutes * 60;
                zone                   = QTimeZone::fromSecondsAheadOfUtc(
                        text.at(len - 6) == u'-' ? -totalSeconds
                                                 : totalSeconds);
                text.truncate(len - 6);
            }
        }
    }
    // Date and time are read apart and combined in the target zone:
    // reading them as local time first shifts a moment that falls in a
    // local DST gap.
    QDateTime moment;
    if(text.size() >= 19)
    {
        const QStringView view(text);
        const QDate date = QDate::fromString(view.first(10), u"yyyy-MM-dd");
        const QStringView clock = view.sliced(11);
        QTime             time  = QTime::fromString(clock, u"HH:mm:ss.zzz");
        if(!time.isValid())  // TOML allows no fractional seconds
            time = QTime::fromString(clock, u"HH:mm:ss");
        moment = QDateTime(date, time, zone);
    }
    // Same exclusivity rule as toString(): cache only when the container
    // has a single owner.
    if(isExclusive())
    {
        sideEntry(element).dateTime = moment;
        const_cast<Element&>(element).flags |= Cached | SideTable;
    }
    return moment;
}

bool QHrsdContainer::rawEquals(const QHrsdContainer& a,
                               const Element&        ea,
                               const QHrsdContainer& b,
                               const Element&        eb)
{
    Q_ASSERT(ea.type() == eb.type());
    return a.rawView(ea) == b.rawView(eb);
}

void QHrsdContainer::buildKeyIndex() const
{
    // Keys are owned copies: raw views into byteData would dangle on
    // reallocation.
    const qsizetype count = qsizetype(m_elements.size()) / 2;
    for(qsizetype i = 0; i < count; ++i)
    {
        // First occurrence wins, exactly like the linear scan of the
        // small-table path (QHash::insert would keep the LAST position,
        // and a duplicate key would then be invisible to the readers).
        const QByteArray key(rawView(m_elements[size_t(2 * i)]));
        if(!m_keyIndex.contains(key))
            m_keyIndex.insert(key, 2 * i);
    }
    m_keyIndexBuilt = true;
}

qsizetype QHrsdContainer::findKey(QStringView key) const
{
    // Elements alternate key (String) and value; keys are at even
    // positions 2i, values at 2i+1.
    const qsizetype count = qsizetype(m_elements.size()) / 2;
    // Small tables: a linear scan with on-the-fly decoding beats
    // building a QHash and encoding the key (no allocation). The
    // threshold is a heuristic.
    if(count <= 8)
    {
        for(qsizetype i = 0; i < count; ++i)
        {
            const Element& keyElement = m_elements[size_t(2 * i)];
            if(QUtf8StringView(rawView(keyElement)) == key)
                return 2 * i;
        }
        return -1;
    }
    if(!isExclusive())
    {
        // Shared container: read-only by the implicit-sharing contract,
        // the key index must not be built here — full linear scan (the
        // index rebuilds after a copy-on-write detach).
        for(qsizetype i = 0; i < count; ++i)
        {
            const Element& keyElement = m_elements[size_t(2 * i)];
            if(QUtf8StringView(rawView(keyElement)) == key)
                return 2 * i;
        }
        return -1;
    }
    if(!m_keyIndexBuilt)
        buildKeyIndex();
    // API boundary: encode the UTF-16 key once for the byte-keyed index.
    const auto it = m_keyIndex.constFind(key.toUtf8());
    return it != m_keyIndex.cend() ? it.value() : -1;
}

qsizetype QHrsdContainer::findKeyBytes(QByteArrayView key) const
{
    const qsizetype count = qsizetype(m_elements.size()) / 2;
    // Small tables: raw byte comparison, no allocation, no decoding.
    if(count <= 8)
    {
        for(qsizetype i = 0; i < count; ++i)
        {
            if(rawView(m_elements[size_t(2 * i)]) == key)
                return 2 * i;
        }
        return -1;
    }
    if(!isExclusive())
    {
        // Shared container: same rule as findKey(), no index build.
        for(qsizetype i = 0; i < count; ++i)
        {
            if(rawView(m_elements[size_t(2 * i)]) == key)
                return 2 * i;
        }
        return -1;
    }
    if(!m_keyIndexBuilt)
        buildKeyIndex();
    // Heterogeneous lookup by the view: no allocation, no decoding.
    const auto it = m_keyIndex.constFind(key);
    return it != m_keyIndex.cend() ? it.value() : -1;
}

}  // namespace hrsd
}  // namespace osange
