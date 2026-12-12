// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QHRSDCONTAINER_P_H
#define QHRSDCONTAINER_P_H

//
// Common storage engine (the "base") for the human-readable structured
// data formats of this repository — TOML (osange::toml) and JSON
// (osange::json) so far. Mirrors the Qt 6 design where QJson* sits on
// QCborContainerPrivate:
//
//   - every value starts as a raw UTF-8 slice of one contiguous byteData
//     buffer (parsing is pure memcpy + slicing, no per-value allocation);
//   - scalars (Boolean/Integer/Float) are converted to their typed form
//     on first access and cached *inside the slot* (no indirection);
//   - strings and dates keep their raw bytes as the canonical form (the
//     writers copy them verbatim); their typed form (QString/QDateTime)
//     is built on demand and cached in a side table keyed by position,
//     so rawView() stays valid forever;
//   - the key index of an object table is built lazily, never by the
//     readers.
//
// The container knows the tags, the slots and the raw bytes — nothing
// about the value handles. Each API (QTomlValue, QJsonValue) declares
// its own bridges below, defined in the API's own .cpp where the handle
// class is complete.
//
// Layout limits (all implied by the 12-byte element, by design):
//   - byteData up to 4 GiB (32-bit offset),
//   - one raw value up to 4 GiB (32-bit length).

#include "parsestats_p.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qdatetime.h>
#include <QtCore/qhash.h>
#include <QtCore/qshareddata.h>
#include <QtCore/qstring.h>
#include <QtCore/qvector.h>

#include <cstring>
#include <vector>

namespace osange
{
namespace toml
{
class QTomlValue;
}
namespace json
{
class QJsonValue;
class QJsonDocument;
}  // namespace json
namespace hrsd
{

// Common tag set. The values are shared with the public enums: the tags
// of QTomlValue (Undefined moved to 0x80, Reserved merged into it) and
// of QJsonValue (Null = 0x00, Double = the common Float) compare equal
// to their tag, so element.type() == QJsonValue::Double works directly.
enum Tag : quint8
{
    Null           = 0x00,  // JSON/YAML only; TOML never stores it
    Boolean        = 0x01,
    Float          = 0x02,
    String         = 0x03,
    Array          = 0x04,
    Object         = 0x05,
    Integer        = 0x10,
    OffsetDateTime = 0x21,
    LocalDateTime  = 0x22,
    LocalDate      = 0x23,
    LocalTime      = 0x24,
    Undefined      = 0x80  // sentinel, never stored
};

// Where a value comes from (0 = built by hand / unknown). Carried by the
// containers (one byte, set by the readers) and copied into the value
// handles on materialization.
enum Origin : quint8
{
    OriginUnknown = 0,
    OriginToml    = 1,
    OriginJson    = 2
};

// One cached typed value of the side table (QString/QDateTime; the
// scalars live in the slot itself and never come here).
struct QHrsdCacheEntry
{
    QString   string;    // String cache
    QDateTime dateTime;  // OffsetDateTime / LocalDateTime cache
};

class QHrsdContainer : public QSharedData
{
  public:
    // Element flags (Element::flags). Bit 7: the value is converted;
    // bit 0: the converted form lives in the side table (strings and
    // dates) rather than in the slot itself (scalars).
    enum Flag : quint8
    {
        Cached    = 0x80,
        SideTable = 0x01
    };

    // 12-byte slot, 4-byte aligned: the 64-bit payloads (cached scalar,
    // child index) are stored as two 32-bit halves, otherwise a quint64
    // member would pad the element to 16 bytes.
    struct Element
    {
        quint8  flags = 0;
        quint8  t     = quint8(Tag::Undefined);
        quint32 w0 = 0;  // raw: offset  | scalar: low  | side: index | child:
                         // index
        quint32 w1
                = 0;  // raw: length  | scalar: high | side: 0     | child: 0

        quint8 type() const
        {
            return t;
        }
        bool isCached() const
        {
            return flags & Cached;
        }
        bool inSideTable() const
        {
            return flags & SideTable;
        }
        bool isEmptyKind() const  // Undefined or Null: no payload
        {
            return t == quint8(Tag::Undefined) || t == quint8(Tag::Null);
        }
    };

    QHrsdContainer()
    {
        ++QTomlParseStats::containers;
    }
    ~QHrsdContainer();

    // Copy: shares the byteData (implicit sharing) and the child
    // containers (reference-counted); the copies detach on write.
    QHrsdContainer(const QHrsdContainer&)            = default;
    QHrsdContainer& operator=(const QHrsdContainer&) = delete;

    // True when this container has a single owner. Only an exclusive
    // container may be mutated by its logically-const readers (cache
    // fills, lazy key index): a shared container can be read
    // concurrently from several threads, so its readers compute their
    // result without writing anything back. This is the Qt
    // implicit-sharing contract: distinct instances and read-only
    // copies are safe without synchronization; a copy that must cache
    // again detaches first (refcount back to 1).
    // A count of 0 is exclusive too: the container is still being built
    // by a reader and has not been published to any owner yet.
    bool isExclusive() const
    {
        return ref.loadRelaxed() <= 1;
    }

    // ---- origin --------------------------------------------------------

    quint8 origin() const
    {
        return m_origin;
    }
    void setOrigin(quint8 origin)
    {
        m_origin = origin;
    }

    // ---- raw (uncached) appends: the readers' fast path ----------------

    // Appends len bytes (which must remain valid UTF-8) to byteData and
    // returns an element pointing at the slice. Numbers must be stored
    // without underscores (the readers strip them); the TOML 0x/0o/0b
    // prefixes are kept and understood by convert().
    Element appendRaw(quint8 tag, const char* bytes, quint32 len);
    Element appendRaw(quint8 tag, const QByteArray& bytes)
    {
        return appendRaw(tag, bytes.constData(), quint32(bytes.size()));
    }

    // ---- child containers (Array/Object elements) ----------------------

    // The element stores the child's index; the container keeps owning
    // the child (shared on copy, detached on write).
    Element appendChild(quint8 tag, const QHrsdContainer* child);

    // ---- typed access with cache ---------------------------------------

    // Converts a Boolean/Integer/Float element to its typed form
    // (std::from_chars) and caches it inside the slot. Strings and dates
    // are left untouched (raw bytes are canonical). The element must
    // live inside this container's m_elements. On a shared container
    // (isExclusive() false) nothing is written: the callers decode on
    // the fly via computeScalar().
    void convert(const Element& element) const;

    // Pure decode of an uncached Boolean/Integer/Float element to its
    // 64-bit payload: no slot write, safe on shared containers. The
    // element must not be cached (its raw text is gone once cached).
    quint64 computeScalar(const Element& element) const;

    // Typed readers; they call convert() first. Raw byte views are also
    // available so hot paths (writers, comparisons) skip conversion.
    QByteArrayView rawView(const Element& element) const;
    qint64         toInteger(const Element& element) const;
    double         toFloat(const Element& element) const;
    bool           toBoolean(const Element& element) const;
    QString        toString(const Element& element) const;
    QDateTime      toDateTime(const Element& element) const;

    // Equality of two raw scalars, directly on their bytes (no QString).
    static bool rawEquals(const QHrsdContainer& a,
                          const Element&        ea,
                          const QHrsdContainer& b,
                          const Element&        eb);

    // ---- object-table index (lazy, never touched by the readers) -------

    // Returns the element position of key, or -1. Linear scan for small
    // tables, QHash built on first need. Elements are laid out as
    // key/value pairs (positions 2i and 2i+1).
    qsizetype findKey(QStringView key) const;

    // Same lookup, key given as raw UTF-8 bytes: byte comparison, no
    // QString materialization (used by the JSON reader's duplicate-key
    // check). Small tables scan the raw bytes; larger tables fall back
    // to the byte-keyed index, looked up heterogeneously (no allocation).
    qsizetype findKeyBytes(QByteArrayView key) const;

    // Builds m_keyIndex from the raw key bytes (owned copies).
    void buildKeyIndex() const;

    // Fresh one-element container holding a copy of a string or date
    // slice: a materialized value never pins this container's buffers.
    QHrsdContainer* sliceOf(const Element& element) const;

    qsizetype size() const
    {
        return qsizetype(m_elements.size());
    }

    // Read access to a slot (for the value handles built on top).
    // std::vector has no copy-on-write: a const read never detaches
    // anything (a QVector would, through its implicit operator[] on a
    // mutable member — that was a data race between threads reading
    // copies of one container).
    const Element& elementAt(qsizetype i) const
    {
        return m_elements[size_t(i)];
    }
    const QHrsdContainer* childAt(const Element& element) const
    {
        Q_ASSERT(element.type() == Tag::Array
                 || element.type() == Tag::Object);
        return m_children[element.w0].constData();
    }
    // Writable child of the Array/Object element at index: a child still
    // shared with another container is deep-copied first (copy-on-write
    // one level down). This container must itself be writable.
    QHrsdContainer* writableChildAt(qsizetype index)
    {
        const Element& element = m_elements[size_t(index)];
        Q_ASSERT(element.type() == Tag::Array
                 || element.type() == Tag::Object);
        QExplicitlySharedDataPointer<QHrsdContainer>& child
                = m_children[element.w0];
        child.detach();
        return child.data();
    }

    // ---- value-handle bridges (defined in the APIs' own .cpp files) ----

    // TOML side (defined in qtomlvalue.cpp).
    osange::toml::QTomlValue tomlValueFromElement(qsizetype index) const;
    Element   tomlElementForValue(const osange::toml::QTomlValue& value);
    qsizetype tomlAppendValue(const osange::toml::QTomlValue& value);

    // JSON side (defined in qjsonvalue.cpp / qjsondocument.cpp).
    osange::json::QJsonValue jsonValueFromElement(qsizetype index) const;
    Element   jsonElementForValue(const osange::json::QJsonValue& value);
    qsizetype jsonAppendValue(const osange::json::QJsonValue& value);

    // Raw container of a value (the container is a friend of both value
    // classes): direct engine access for the converters, without going
    // through the value handles. Null for scalar values.
    static const QHrsdContainer*
            ofValue(const osange::json::QJsonValue& value) noexcept;

    // Wrapper container of a JSON document (friend of QJsonDocument):
    // element 0 is the root.
    static const QHrsdContainer*
            ofDocument(const osange::json::QJsonDocument& document) noexcept;

    // ---- structural mutations (used by the value handles) --------------

    // Any structural change keeps the positional side cache in sync with
    // the elements (entries shifted/removed together); cached scalars in
    // the moved slots stay valid (they travel with their element).
    void setElementAt(qsizetype pos, const Element& element)
    {
        m_elements[size_t(pos)] = element;
        if(pos < qsizetype(m_side.size()))
            m_side[size_t(pos)] = QHrsdCacheEntry();
        if((pos & 1) == 0)  // a key slot changed
            dropKeyIndex();
    }
    void insertElementAt(qsizetype pos, const Element& element)
    {
        m_elements.insert(m_elements.begin() + ptrdiff_t(pos), element);
        // The side cache is position-keyed: shift the entries after the
        // insertion point in lockstep so the flagged slots keep pointing
        // at their own QString/DateTime.
        if(pos < qsizetype(m_side.size()))
            m_side.insert(m_side.begin() + ptrdiff_t(pos), QHrsdCacheEntry());
        dropKeyIndex();
    }
    void removeElementsAt(qsizetype pos, qsizetype count)
    {
        // A tail removal shifts nothing: only its own keys leave the
        // index (the JSON reader drops duplicate pairs this way).
        const bool tail = pos + count == size();
        if(tail)
            unindexKeys(pos, count);
        m_elements.erase(m_elements.begin() + ptrdiff_t(pos),
                         m_elements.begin() + ptrdiff_t(pos + count));
        // Drop the side entries of the removed slots and shift the ones
        // after them (same distance as the elements), otherwise the
        // Cached|SideTable flags of the survivors would read the wrong
        // (or a cleared) entry and return empty values.
        if(pos < qsizetype(m_side.size()))
        {
            const qsizetype last
                    = qMin(count, qsizetype(m_side.size()) - pos);
            m_side.erase(m_side.begin() + ptrdiff_t(pos),
                         m_side.begin() + ptrdiff_t(pos + last));
        }
        if(!tail)
            dropKeyIndex();
    }
    // Replaces the raw bytes of the element at index (type unchanged);
    // the old bytes stay in byteData as garbage (used on fresh slots).
    void setRawSlice(qsizetype index, const char* bytes, quint32 len)
    {
        m_elements[index].w0 = quint32(appendBytes(bytes, len));
        m_elements[index].w1 = len;
    }

    void invalidateStructuralCaches()
    {
        m_side.clear();
        m_keyIndex.clear();
        m_keyIndexBuilt = false;
    }
    // Growth keeps a built key index current (a key appended at an even
    // position is indexed, first occurrence wins), so building a large
    // table stays linear.
    void indexAppended(qsizetype pos);
    void dropKeyIndex()
    {
        if(m_keyIndexBuilt)
        {
            m_keyIndex.clear();
            m_keyIndexBuilt = false;
        }
    }

    // Reader hint, called once before a container is filled: the exact
    // expected slot/child counts (known from the parse tree) and a byte
    // budget (statistical, text sizes ×1.3). Purely a reservation: no
    // behavioral effect, sizes stay exact afterwards.
    void reserveParse(qsizetype elements, qsizetype children, qsizetype bytes)
    {
        m_elements.reserve(size_t(m_elements.size() + elements));
        m_children.reserve(m_children.size() + children);
        if(bytes > m_byteData.size())
            m_byteData.reserve(bytes);
    }

    // 64-bit payload of an element (the two 32-bit halves).
    static quint64 payload64(const Element& element)
    {
        return (quint64(element.w1) << 32) | element.w0;
    }

    // Decodes a Double payload (used by the writers for inline scalars,
    // which have no container).
    static double doubleFromPayload(quint64 value)
    {
        double real = 0.0;
        std::memcpy(&real, &value, sizeof(real));
        return real;
    }

  private:
    qsizetype appendBytes(const char* bytes, quint32 len);
    void      unindexKeys(qsizetype pos, qsizetype count);
    void      releaseChildren(std::vector<QHrsdContainer*>& orphans);

    static quint64 value64(const Element& element)
    {
        return (quint64(element.w1) << 32) | element.w0;
    }
    static void setValue64(Element& element, quint64 value)
    {
        element.w0 = quint32(value);
        element.w1 = quint32(value >> 32);
    }
    QHrsdCacheEntry& sideEntry(const Element& element) const;

    // std::vector (not QVector) for the slots and the side cache: a
    // container copy deep-copies them, so the element references of one
    // copy never alias another copy's memory and a logically-const read
    // can never detach shared state. mutable: caching and the lazy key
    // index are logically const, but they are filled only while the
    // container is exclusive (isExclusive()): a shared container is
    // read-only by the implicit-sharing contract.
    mutable std::vector<Element>                          m_elements;
    QByteArray                                            m_byteData;
    QVector<QExplicitlySharedDataPointer<QHrsdContainer>> m_children;
    mutable std::vector<QHrsdCacheEntry> m_side;  // keyed by element position
    // Object layout: elements alternate key (String) and value.
    // Byte-keyed index: the keys are owned copies (raw views into
    // byteData would dangle on reallocation); lookups by QByteArrayView
    // are heterogeneous (QHashHeterogeneousSearch, Qt 6.10) so the
    // reader path costs no allocation and no decoding.
    mutable QHash<QByteArray, qsizetype> m_keyIndex;
    mutable bool                         m_keyIndexBuilt = false;
    quint8                               m_origin        = OriginUnknown;
};

}  // namespace hrsd
}  // namespace osange
#endif  // QHRSDCONTAINER_P_H
