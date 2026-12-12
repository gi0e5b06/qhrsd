// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

// Tests of the osange::json QJson* family. The Qt QJson* classes are
// used in the same translation unit for the layout-diff section (the
// Qt classes live at global scope, ours in osange::json — no clash).

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qjsonvalue.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUtf8StringView>
#include <QtGlobal>

#include <cstdio>
#include <thread>
#include <utility>

using namespace Qt::Literals::StringLiterals;

namespace ojson = osange::json;

static int s_checks   = 0;
static int s_failures = 0;

#define CHECK(cond)                                                      \
    do                                                                   \
    {                                                                    \
        ++s_checks;                                                      \
        if(!(cond))                                                      \
        {                                                                \
            ++s_failures;                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
        }                                                                \
    } while(false)

#define CHECK_EQ(a, b)                                               \
    do                                                               \
    {                                                                \
        ++s_checks;                                                  \
        if(!((a) == (b)))                                            \
        {                                                            \
            ++s_failures;                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s\n", __FILE__, \
                         __LINE__, #a, #b);                          \
        }                                                            \
    } while(false)

// Compares our output with Qt's for the same document (both formats).
static void checkAgainstQt(const char* utf8)
{
    const ojson::QJsonDocument ours
            = ojson::QJsonDocument::fromJson(QByteArray(utf8));
    const QJsonDocument theirs = QJsonDocument::fromJson(QByteArray(utf8));
    ++s_checks;
    if(ours.toJson(ojson::QJsonDocument::Compact)
       != theirs.toJson(QJsonDocument::Compact))
    {
        ++s_failures;
        std::fprintf(stderr,
                     "FAIL compact diff for %s\n ours:   %s\n qt:    "
                     " %s\n",
                     utf8,
                     ours.toJson(ojson::QJsonDocument::Compact).constData(),
                     theirs.toJson(QJsonDocument::Compact).constData());
    }
    ++s_checks;
    if(ours.toJson(ojson::QJsonDocument::Indented)
       != theirs.toJson(QJsonDocument::Indented))
    {
        ++s_failures;
        std::fprintf(stderr,
                     "FAIL indented diff for %s\n ours:   %s\n qt:   "
                     "  %s\n",
                     utf8,
                     ours.toJson(ojson::QJsonDocument::Indented).constData(),
                     theirs.toJson(QJsonDocument::Indented).constData());
    }
}

static void testScalars()
{
    ojson::QJsonParseError  error;
    const ojson::QJsonValue v = ojson::QJsonValue::fromJson("true", &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::NoError);
    CHECK(v.isBool() && v.toBool());
    CHECK(ojson::QJsonValue::fromJson("false").isBool()
          && !ojson::QJsonValue::fromJson("false").toBool());
    CHECK(ojson::QJsonValue::fromJson("null").isNull());
    const ojson::QJsonValue i = ojson::QJsonValue::fromJson("-42");
    CHECK(i.isInteger() && i.toInteger() == -42);
    CHECK(!i.isDouble());
    const ojson::QJsonValue d = ojson::QJsonValue::fromJson("-3.5e2");
    CHECK(d.isDouble() && d.toDouble() == -350.0);
    CHECK(!d.isInteger());
    const ojson::QJsonValue s = ojson::QJsonValue::fromJson("\"hello\"");
    CHECK(s.isString() && s.toString() == QLatin1String("hello"));
    // Integral exponent forms stay Double.
    CHECK(ojson::QJsonValue::fromJson("1e2").isDouble());
    CHECK(ojson::QJsonValue::fromJson("1.0").isDouble());
    CHECK(ojson::QJsonValue::fromJson("0").isInteger());
    CHECK(ojson::QJsonValue::fromJson("-0").isInteger());
    // Out-of-qint64 integers become doubles.
    CHECK(ojson::QJsonValue::fromJson("123456789012345678901234").isDouble());
    // Undefined default, JsonValue ctors (default constructor is Null,
    // mirroring Qt).
    CHECK(ojson::QJsonValue().isNull());
    CHECK(ojson::QJsonValue(ojson::QJsonValue::Undefined).isUndefined());
    CHECK(ojson::QJsonValue(ojson::QJsonValue::Null).isNull());
    CHECK(ojson::QJsonValue(true).toBool());
    CHECK(ojson::QJsonValue(42).toInteger() == 42);
    CHECK(ojson::QJsonValue(1.5).isDouble());
    CHECK(ojson::QJsonValue(QLatin1String("salut")).toString()
          == QLatin1String("salut"));
    CHECK(ojson::QJsonValue(QStringLiteral("a")).toString()
          == QLatin1String("a"));
}

static void testErrors()
{
    struct Case
    {
        const char*                        input;
        ojson::QJsonParseError::ParseError code;
        qsizetype                          offset;
    };
    const Case cases[] = {
            {"tru", ojson::QJsonParseError::IllegalValue, 0},
            {"{\"a\" 1}", ojson::QJsonParseError::MissingNameSeparator, 5},
            {"{\"a\":1", ojson::QJsonParseError::UnterminatedObject, 6},
            {"[1, 2", ojson::QJsonParseError::UnterminatedArray, 5},
            {"[1 2]", ojson::QJsonParseError::MissingValueSeparator, 3},
            {"{\"a\":1,}", ojson::QJsonParseError::IllegalValue, 7},
            {"01", ojson::QJsonParseError::IllegalNumber, 0},
            {"-01", ojson::QJsonParseError::IllegalNumber, 0},
            {"+1", ojson::QJsonParseError::IllegalValue, 0},
            {"1.", ojson::QJsonParseError::TerminationByNumber, 0},
            {"1e", ojson::QJsonParseError::TerminationByNumber, 0},
            {"\"abc", ojson::QJsonParseError::UnterminatedString, 0},
            {"\"a\\qb\"", ojson::QJsonParseError::IllegalEscapeSequence, 2},
            {"\"a\\u12\"", ojson::QJsonParseError::IllegalEscapeSequence, 2},
            {"\"a\rb\"", ojson::QJsonParseError::UnterminatedString, 2},
            {"1 2", ojson::QJsonParseError::GarbageAtEnd, 2},
            {"", ojson::QJsonParseError::IllegalValue, 0},
            {"   ", ojson::QJsonParseError::IllegalValue, 3},
            {"nul", ojson::QJsonParseError::IllegalValue, 0},
            {"\xff\xfe", ojson::QJsonParseError::IllegalValue, 0},
    };
    for(const Case& c: cases)
    {
        ojson::QJsonParseError  error;
        const ojson::QJsonValue v
                = ojson::QJsonValue::fromJson(c.input, &error);
        CHECK_EQ(error.error, c.code);
        CHECK_EQ(error.offset, c.offset);
        CHECK(v.isUndefined());
    }
    // Deep nesting: 1024 levels parse, 1025 fail.
    const QByteArray deep1024(1024, '[');
    const QByteArray deep1025(1025, '[');
    CHECK(ojson::QJsonValue::fromJson(deep1024 + QByteArray(1024, ']'))
                  .isArray());
    ojson::QJsonParseError error;
    ojson::QJsonValue::fromJson(deep1025, &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::DeepNesting);
}

static void testStrings()
{
    // Escapes are decoded on parse and re-escaped canonically.
    const ojson::QJsonValue v
            = ojson::QJsonValue::fromJson("\"a\\n\\t\\\"\\\\\\/\\b\\f\"");
    CHECK(v.toString() == QLatin1String("a\n\t\"\\/\b\f"));
    CHECK_EQ(v.toJson(ojson::QJsonDocument::Compact),
             QByteArray("\"a\\n\\t\\\"\\\\/\\b\\f\""));
    // Control characters become \u00xx.
    const ojson::QJsonValue c
            = ojson::QJsonValue::fromJson("\"\\u0001\\u001f\"");
    CHECK_EQ(c.toJson(ojson::QJsonDocument::Compact),
             QByteArray("\"\\u0001\\u001f\""));
    // Surrogate pairs.
    const ojson::QJsonValue e
            = ojson::QJsonValue::fromJson("\"\\ud83d\\ude00\"");
    CHECK(e.toString() == QString::fromUtf8("\xf0\x9f\x98\x80"));
    // Non-ASCII passes through raw.
    const ojson::QJsonValue u
            = ojson::QJsonValue::fromJson("\"\xc3\xa9\xf0\x9f\x98\x80\"");
    CHECK_EQ(u.toJson(ojson::QJsonDocument::Compact),
             QByteArray("\"\xc3\xa9\xf0\x9f\x98\x80\""));
    CHECK(u.toStringView() == QUtf8StringView("\xc3\xa9\xf0\x9f\x98\x80"));
    // Unpaired surrogate is rejected.
    ojson::QJsonParseError error;
    ojson::QJsonValue::fromJson("\"\\ud83d\"", &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::IllegalEscapeSequence);
    ojson::QJsonValue::fromJson("\"\\udc00\"", &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::IllegalEscapeSequence);
    // Invalid UTF-8 in a string is rejected.
    ojson::QJsonValue::fromJson("\"a\xc3\"", &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::IllegalUTF8String);
    ojson::QJsonValue::fromJson("\"a\xed\xa0\x80\"", &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::IllegalUTF8String);
    // A byte-order mark is skipped.
    CHECK(ojson::QJsonValue::fromJson(QByteArray("\xef\xbb\xbf")
                                      + QByteArray("true"))
                  .toBool());
}

static void testWriterLayout()
{
    // Compact / indented exact forms. By default the keys are sorted
    // (byte-identical to Qt); sortKeys = false keeps insertion order.
    const ojson::QJsonObject object
            = ojson::QJsonObject::fromJson("{\"b\":1,\"a\":[1,2],\"c\":{}}");
    CHECK_EQ(object.toJson(ojson::QJsonDocument::Compact),
             QByteArray("{\"a\":[1,2],\"b\":1,\"c\":{}}"));
    CHECK_EQ(object.toJson(ojson::QJsonDocument::Indented),
             QByteArray("{\n    \"a\": [\n        1,\n"
                        "        2\n    ],\n    \"b\": 1,\n    \"c\": {\n"
                        "    }\n}\n"));
    // sortKeys = false: the document's own key order.
    CHECK_EQ(object.toJson(ojson::QJsonDocument::Compact, 4, false),
             QByteArray("{\"b\":1,\"a\":[1,2],\"c\":{}}"));
    CHECK_EQ(object.toJson(ojson::QJsonDocument::Indented, 4, false),
             QByteArray("{\n    \"b\": 1,\n    \"a\": [\n        1,\n"
                        "        2\n    ],\n    \"c\": {\n    }\n}\n"));
    // Custom indent width (Compact ignores it).
    CHECK_EQ(object.toJson(ojson::QJsonDocument::Indented, 2),
             QByteArray("{\n  \"a\": [\n    1,\n"
                        "    2\n  ],\n  \"b\": 1,\n  \"c\": {\n  }\n}\n"));
    CHECK_EQ(object.toJson(ojson::QJsonDocument::Compact, 2),
             QByteArray("{\"a\":[1,2],\"b\":1,\"c\":{}}"));
    // Round trips. The keys are given unsorted; the default output
    // sorts them, sortKeys = false keeps them.
    const QByteArray text
            = "{\"n\":null,\"b\":false,\"i\":-7,\"d\":2.5,\"s\":\"x\","
              "\"a\":[],\"o\":{\"k\":\"v\"}}";
    const QByteArray sorted
            = "{\"a\":[],\"b\":false,\"d\":2.5,\"i\":-7,\"n\":null,"
              "\"o\":{\"k\":\"v\"},\"s\":\"x\"}";
    const ojson::QJsonDocument doc = ojson::QJsonDocument::fromJson(text);
    // Compact is exact (sorted by default); Qt appends a newline only
    // for indented output.
    CHECK_EQ(doc.toJson(ojson::QJsonDocument::Compact), sorted);
    CHECK_EQ(doc.toJson(ojson::QJsonDocument::Compact, 4, false), text);
    CHECK(doc.toJson(ojson::QJsonDocument::Indented).endsWith('\n'));
    // Value-level toJson has no trailing newline.
    CHECK_EQ(ojson::QJsonValue(1).toJson(ojson::QJsonDocument::Compact),
             QByteArray("1"));
    // NaN / infinity become null (via a double round trip through
    // toVariant is not possible: build through the writer path).
    CHECK_EQ(ojson::QJsonValue(0.0).toJson(ojson::QJsonDocument::Compact),
             QByteArray("0"));
    // Documents: indented terminates with a newline, compact does not.
    CHECK(ojson::QJsonDocument::fromJson(QByteArray("{}"))
                  .toJson(ojson::QJsonDocument::Indented)
                  .endsWith('\n'));
    CHECK_EQ(ojson::QJsonDocument::fromJson(QByteArray("{}"))
                     .toJson(ojson::QJsonDocument::Compact),
             QByteArray("{}"));
}

static void testContainers()
{
    // Array API.
    ojson::QJsonArray array;
    array.append(1);
    array.append(QStringLiteral("two"));
    array.prepend(0);
    array.insert(2, 1.5);
    array.append(ojson::QJsonValue::fromJson("[9]"));
    CHECK_EQ(array.size(), 5);
    CHECK_EQ(array.at(0).toInt(), 0);
    CHECK_EQ(array.at(2).toDouble(), 1.5);
    CHECK(array.at(4).isArray());
    CHECK_EQ(array.first().toInt(), 0);
    CHECK(array.last().isArray());
    CHECK(array.contains(ojson::QJsonValue(1.5)));  // numeric cross-type
    CHECK_EQ(array.takeAt(1).toInt(), 1);
    CHECK_EQ(array.size(), 4);
    array.removeAt(0);
    array.replace(0, true);
    CHECK(array.at(0).isBool());
    array[0] = 42;
    CHECK_EQ(array.at(0).toInt(), 42);
    // Iterator round: only the top-level integer contributes (the
    // nested array and the string convert to 0).
    qint64 sum = 0;
    for(const ojson::QJsonValue v: array)
        sum += v.toInteger();
    CHECK_EQ(sum, 42);
    auto it = array.begin();
    *it     = ojson::QJsonValue(QStringLiteral("x"));
    CHECK(array.at(0).toString() == QLatin1String("x"));
    CHECK((*std::as_const(array).cbegin()).toString() == QLatin1String("x"));
    array.erase(array.begin());
    CHECK_EQ(array.size(), 2);
    const ojson::QJsonArray copy = array;
    array.append(7);
    CHECK_EQ(copy.size(), 2);  // implicit sharing: copy not touched
    CHECK_EQ(array.size(), 3);
    CHECK(array != copy);
    CHECK(array == array);
    // fromStringList / variants.
    CHECK_EQ(ojson::QJsonArray::fromStringList({QStringLiteral("a")})
                     .at(0)
                     .toString(),
             QLatin1String("a"));
    const QVariantList variants{1, QStringLiteral("b")};
    CHECK_EQ(ojson::QJsonArray::fromVariantList(variants).toVariantList(),
             variants);

    // Object API.
    ojson::QJsonObject object;
    object.insert(QStringLiteral("z"), 1);
    object.insert(QStringLiteral("a"), 2);
    object[QStringLiteral("m")] = 3;  // missing key inserts
    CHECK_EQ(object.size(), 3);
    // Insertion order preserved (divergence from Qt, checked here).
    CHECK_EQ(object.keys(),
             QStringList({QStringLiteral("z"), QStringLiteral("a"),
                          QStringLiteral("m")}));
    CHECK_EQ(object.value(QStringLiteral("a")).toInt(), 2);
    CHECK(object.contains(QStringLiteral("m")));
    CHECK(!object.contains(QStringLiteral("x")));
    CHECK(object.take(QStringLiteral("z")).toInt() == 1);
    CHECK_EQ(object.size(), 2);
    object.remove(QStringLiteral("a"));
    CHECK_EQ(object.size(), 1);
    CHECK(object[QStringLiteral("m")].toInt() == 3);
    object[QStringLiteral("m")] = QStringLiteral("text");
    CHECK(object.value(QStringLiteral("m")).isString());
    // Positional access.
    CHECK(object.keyAt(0) == QLatin1String("m"));
    CHECK(object.valueAt(0).isString());
    object.setValueAt(0, 9);
    CHECK(object.valueAt(0).toInt() == 9);
    // find / constFind / erase.
    object.insert(QStringLiteral("k2"), 1);
    auto oit = object.find(QStringLiteral("k2"));
    CHECK(oit != object.end());
    CHECK(oit.key() == QLatin1String("k2"));
    CHECK_EQ((*oit).toInt(), 1);
    CHECK(object.constFind(QStringLiteral("nope")) == object.end());
    object.erase(object.find(QStringLiteral("k2")));
    CHECK_EQ(object.size(), 1);
    // key/value iteration.
    object.insert(QStringLiteral("k3"), 2);
    qsizetype pairs = 0;
    for(auto kv: object.asKeyValueRange())
    {
        Q_UNUSED(kv);
        ++pairs;
    }
    CHECK_EQ(pairs, 2);
    // initializer lists.
    const ojson::QJsonArray init{1, QStringLiteral("b"), true};
    CHECK_EQ(init.size(), 3);
    const ojson::QJsonObject initObject{
            {QStringLiteral("k"), ojson::QJsonValue(1)}};
    CHECK_EQ(initObject.size(), 1);
    // Duplicate keys in source: last wins, one pair kept.
    const ojson::QJsonObject dup
            = ojson::QJsonObject::fromJson("{\"a\":1,\"b\":2,\"a\":3}");
    CHECK_EQ(dup.size(), 2);
    CHECK_EQ(dup.value(QStringLiteral("a")).toInt(), 3);
    // Variants.
    const QVariantMap        map{{"k", 1}, {"j", QStringLiteral("v")}};
    const ojson::QJsonObject fromMap
            = ojson::QJsonObject::fromVariantMap(map);
    CHECK_EQ(fromMap.size(), 2);
    CHECK(fromMap.toVariantMap()[QLatin1String("k")].toInt() == 1);
    // Nested references.
    ojson::QJsonObject nested;
    nested[QStringLiteral("a")]                      = ojson::QJsonObject();
    nested[QStringLiteral("a")][QStringLiteral("b")] = 5;
    CHECK(nested.value(QStringLiteral("a"))
                  .toObject()
                  .value(QStringLiteral("b"))
                  .toInt()
          == 5);
    ojson::QJsonArray deepArray;
    deepArray.append(ojson::QJsonArray::fromJson("[1]"));
    deepArray[0][0] = QStringLiteral("deep");
    CHECK(deepArray.at(0).toArray().at(0).toString()
          == QLatin1String("deep"));
}

static void testDocument()
{
    // Bare scalar roots are rejected at document level (mirrors Qt;
    // QJsonValue::fromJson accepts them).
    ojson::QJsonParseError     error;
    const ojson::QJsonDocument scalar
            = ojson::QJsonDocument::fromJson("42", &error);
    CHECK_EQ(error.error, ojson::QJsonParseError::IllegalValue);
    CHECK_EQ(error.offset, 0);
    CHECK(scalar.isNull() && !scalar.isObject() && !scalar.isArray());
    CHECK(scalar.toJson(ojson::QJsonDocument::Compact).isEmpty());
    // A null (default) document serializes to nothing.
    const ojson::QJsonDocument empty;
    CHECK(empty.isNull() && empty.isEmpty());
    CHECK(empty.toJson(ojson::QJsonDocument::Compact).isEmpty());
    CHECK(empty.toJson(ojson::QJsonDocument::Indented).isEmpty());
    // object()/array() access, setObject/setArray.
    ojson::QJsonDocument doc(ojson::QJsonObject::fromJson("{\"k\":1}"));
    CHECK(doc.isObject());
    CHECK_EQ(doc.object().value(QStringLiteral("k")).toInt(), 1);
    CHECK_EQ(doc[QStringLiteral("k")].toInt(), 1);
    doc.setArray(ojson::QJsonArray::fromJson("[1,2]"));
    CHECK(doc.isArray());
    CHECK_EQ(doc[0].toInt(), 1);
    CHECK_EQ(doc.array().size(), 2);
    CHECK(doc != ojson::QJsonDocument());
    CHECK(doc == ojson::QJsonDocument::fromJson(doc.toJson()));
    // Variants.
    const QVariantList list{1, 2};
    CHECK_EQ(ojson::QJsonDocument::fromVariant(list).toJson(
                     ojson::QJsonDocument::Compact),
             QByteArray("[1,2]"));
    CHECK(ojson::QJsonDocument::fromJson(QByteArray("[1,2]"))
                  .toVariant()
                  .toList()
                  .size()
          == 2);
    // Parse error plumbing.
    ojson::QJsonParseError docError;
    ojson::QJsonDocument::fromJson("{", &docError);
    CHECK_EQ(docError.error, ojson::QJsonParseError::UnterminatedObject);
    CHECK_EQ(ojson::QJsonParseError(
                     ojson::QJsonParseError::UnterminatedObject, 1)
                     .errorString(),
             QStringLiteral("unterminated object"));
    CHECK(ojson::QJsonParseError().error == ojson::QJsonParseError::NoError);
    CHECK(ojson::QJsonParseError()
          == ojson::QJsonParseError(ojson::QJsonParseError::NoError, 0));
}

// Duplicate keys: the last value wins, the pair count stays exact —
// including above the 8-pair threshold where the key index would
// kick in (it must keep the FIRST occurrence, like the linear scan).
static void testDuplicateKeys()
{
    // 3 pairs: linear-scan path
    const ojson::QJsonObject small
            = ojson::QJsonObject::fromJson("{\"a\":1,\"b\":2,\"a\":3}");
    CHECK(small.size() == 2);
    CHECK(small.value(u"a"_s).toInteger() == 3);
    // 10 pairs, duplicate at the end: past the threshold
    const ojson::QJsonObject tail = ojson::QJsonObject::fromJson(
            "{\"a\":1,\"b\":2,\"c\":3,\"d\":4,"
            "\"e\":5,\"f\":6,\"g\":7,\"h\":8,"
            "\"i\":9,\"a\":10}");
    CHECK(tail.size() == 9);
    CHECK(tail.value(u"a"_s).toInteger() == 10);
    CHECK(tail.keys().count(u"a"_s) == 1);
    // 12 pairs, duplicate in the middle: the last value still wins
    const ojson::QJsonObject middle = ojson::QJsonObject::fromJson(
            "{\"a\":1,\"b\":2,\"c\":3,\"d\":4,"
            "\"e\":5,\"f\":6,\"g\":7,\"h\":8,"
            "\"i\":9,\"j\":10,\"a\":11,"
            "\"k\":12}");
    CHECK(middle.size() == 11);
    CHECK(middle.value(u"a"_s).toInteger() == 11);
    CHECK(middle.contains(u"k"_s));
}

static void testEquality()
{
    CHECK(ojson::QJsonValue(1) == ojson::QJsonValue(1.0));
    CHECK(ojson::QJsonValue(1) != ojson::QJsonValue(2));
    CHECK(ojson::QJsonValue(QStringLiteral("a"))
          == ojson::QJsonValue(QStringLiteral("a")));
    CHECK(ojson::QJsonValue(QStringLiteral("a")) != ojson::QJsonValue(1));
    CHECK(ojson::QJsonValue() == ojson::QJsonValue());
    CHECK(ojson::QJsonValue::fromJson("[1,{\"a\":2}]")
          == ojson::QJsonValue::fromJson("[1.0,{\"a\":2}]"));
    CHECK(ojson::QJsonValue::fromJson("[1,2]")
          != ojson::QJsonValue::fromJson("[2,1]"));
    CHECK(ojson::QJsonValue::fromJson("{\"a\":1}")
          != ojson::QJsonValue::fromJson("{\"a\":1,\"b\":2}"));
    CHECK(ojson::QJsonObject::fromJson("{\"a\":1,\"b\":2}")
          == ojson::QJsonObject::fromJson("{\"a\":1,\"b\":2}"));
    CHECK(ojson::QJsonArray::fromJson("[1]")
          != ojson::QJsonArray::fromJson("[2]"));
}

// Layout and formatting compared live against Qt for canonical inputs
// (keys inserted in a fixed order; no non-canonical escapes).
static void testAgainstQt()
{
    checkAgainstQt("{}");
    checkAgainstQt("[]");
    checkAgainstQt("[1,2,3]");
    checkAgainstQt("{\"a\":1,\"b\":2}");
    checkAgainstQt("{\"a\":[1,{\"b\":null}],\"c\":{},\"d\":[]}");
    checkAgainstQt("{\"s\":\"a\\n\\t\\\"\\\\\",\"u\":\"\\u00e9\"}");
    checkAgainstQt(
            "{\"ints\":[0,-0,42,-42,9223372036854775807,"
            "-9223372036854775808]}");
    checkAgainstQt(
            "{\"doubles\":[0.5,-0.5,1.5,2.25,1e10,1e-10,"
            "3.141592653589793,1e100,1e-100,123456789.125]}");
    checkAgainstQt("[true,false,null]");
    checkAgainstQt("\"\\ud83d\\ude00\"");
    checkAgainstQt("\"plain\"");
    checkAgainstQt("42");
    checkAgainstQt("-3.5");
    // Default document (null) formats.
    const QJsonDocument qtEmpty;
    ++s_checks;
    if(ojson::QJsonDocument().toJson(ojson::QJsonDocument::Indented)
       != qtEmpty.toJson(QJsonDocument::Indented))
    {
        ++s_failures;
        std::fprintf(stderr, "FAIL empty document format\n");
    }
    // Round trip through Qt output: Qt's text parses to the same value.
    const QJsonDocument theirs = QJsonDocument::fromJson(
            QByteArray("{\"a\":[1,2.5,\"x\"],\"b\":{\"c\":true}}"));
    const ojson::QJsonDocument ours = ojson::QJsonDocument::fromJson(
            theirs.toJson(QJsonDocument::Compact));
    ++s_checks;
    if(ours.toJson(ojson::QJsonDocument::Compact)
       != theirs.toJson(QJsonDocument::Compact))
    {
        ++s_failures;
        std::fprintf(stderr, "FAIL Qt round trip\n");
    }

    // Value-level toJson: byte-identical to Qt, including the trailing
    // newline Qt appends to an Indented container.
    const QByteArray valueText = "{\"b\":1,\"a\":[1,2],\"c\":{}}";
    const QJsonValue qtValue   = QJsonDocument::fromJson(valueText).object();
    const ojson::QJsonValue ourValue = ojson::QJsonValue::fromJson(valueText);
    ++s_checks;
    if(qtValue.toJson(QJsonDocument::Indented)
       != ourValue.toJson(ojson::QJsonDocument::Indented))
    {
        ++s_failures;
        std::fprintf(stderr, "FAIL Qt value toJson(Indented)\n");
    }
    ++s_checks;
    if(qtValue.toJson(QJsonDocument::Compact)
       != ourValue.toJson(ojson::QJsonDocument::Compact))
    {
        ++s_failures;
        std::fprintf(stderr, "FAIL Qt value toJson(Compact)\n");
    }
    const QByteArray arrayText = "[1,{\"x\":null},\"s\"]";
    const QJsonValue qtArray   = QJsonDocument::fromJson(arrayText).array();
    const ojson::QJsonValue ourArray = ojson::QJsonValue::fromJson(arrayText);
    ++s_checks;
    if(qtArray.toJson(QJsonDocument::Indented)
       != ourArray.toJson(ojson::QJsonDocument::Indented))
    {
        ++s_failures;
        std::fprintf(stderr, "FAIL Qt array toJson(Indented)\n");
    }
}

// Implicit-sharing thread contract (mirrors QJsonDocument): distinct
// instances and read-only copies of one document are safe without
// synchronization; a modification detaches first. Run this test under
// TSan to actually catch a race in the engine's read paths.
static void testThreading()
{
    const QByteArray text
            = "{\"s\":\"hello\",\"n\":42,\"pi\":3.5,"
              "\"arr\":[1,2,3],\"obj\":{\"k\":\"v\"}}";
    const ojson::QJsonDocument document
            = ojson::QJsonDocument::fromJson(text);
    const ojson::QJsonDocument copyA = document;
    const ojson::QJsonDocument copyB = document;
    const QByteArray compact = document.toJson(ojson::QJsonDocument::Compact);

    // Read-only copies, several threads, shared containers (refcount
    // > 1): every read must return the same result (no torn cache).
    auto reader = [document, compact]() mutable
    {
        bool ok = true;
        for(int i = 0; i < 2000; ++i)
        {
            const ojson::QJsonObject object = document.object();
            ok = ok && object.value(u"s"_s).toString() == u"hello"_s;
            ok = ok && object.value(u"n"_s).toInteger() == 42;
            ok = ok && object.value(u"pi"_s).toDouble() == 3.5;
            ok = ok
                 && object.value(u"obj"_s).toObject().value(u"k"_s).toString()
                            == u"v"_s;
            ok = ok
                 && object.value(u"arr"_s).toArray().at(1).toInteger() == 2;
            ok = ok
                 && document.toJson(ojson::QJsonDocument::Compact) == compact;
        }
        return ok;
    };
    // Distinct instances: concurrent parses must be safe too.
    auto independent = [text, compact]() mutable
    {
        bool ok = true;
        for(int i = 0; i < 500; ++i)
        {
            const ojson::QJsonDocument own
                    = ojson::QJsonDocument::fromJson(text);
            ok = ok && own.toJson(ojson::QJsonDocument::Compact) == compact;
        }
        return ok;
    };
    // One writer on its own copy (every write detaches) while two
    // readers keep using the original: the original stays untouched.
    auto writer = [copyB]() mutable
    {
        bool               ok     = true;
        ojson::QJsonObject object = copyB.object();
        for(int i = 0; i < 500; ++i)
        {
            object.insert(u"extra"_s, ojson::QJsonValue(double(i)));
            ok = ok && object.value(u"extra"_s).toDouble() == double(i);
            // Through the shared containers: the nested array of the
            // copy detaches on the first append.
            ojson::QJsonArray array
                    = copyB.object().value(u"arr"_s).toArray();
            array.append(ojson::QJsonValue(i));
            ok = ok && array.size() == 4 && array.last().toInteger() == i;
        }
        return ok;
    };

    bool readerA = false, readerB = false, independentA = false,
         independentB = false, writerOk = false;
    std::thread threads[5]
            = {std::thread([&] { readerA = reader(); }),
               std::thread([&] { readerB = reader(); }),
               std::thread([&] { independentA = independent(); }),
               std::thread([&] { independentB = independent(); }),
               std::thread([&] { writerOk = writer(); })};
    for(std::thread& thread: threads)
        thread.join();
    CHECK(readerA && readerB);
    CHECK(independentA && independentB);
    CHECK(writerOk);

    // The original document is untouched by the writer's detached copy.
    const ojson::QJsonObject after = document.object();
    CHECK(after.size() == 5);
    CHECK(!after.contains(u"extra"_s));
    CHECK(after.value(u"arr"_s).toArray().size() == 3);
    CHECK(document.toJson(ojson::QJsonDocument::Compact) == compact);
}

// Regressions found by the December 2026 audit (Obsidian QToml/Audit).
static void testAuditFixes()
{
    // COR-05: writes through refs never reach copies
    const ojson::QJsonDocument doc
            = ojson::QJsonDocument::fromJson(R"({"x":{"y":1},"k":0})");
    ojson::QJsonObject root = doc.object();
    root[u"x"_s][u"y"_s]    = 2;
    CHECK_EQ(doc.object().value(u"x"_s).toObject().value(u"y"_s).toInteger(),
             1);
    CHECK_EQ(root.value(u"x"_s).toObject().value(u"y"_s).toInteger(), 2);
    ojson::QJsonObject       copied = doc.object();
    ojson::QJsonValueRef     ref    = copied[u"k"_s];
    const ojson::QJsonObject other  = copied;
    ref                             = 5;
    CHECK_EQ(other.value(u"k"_s).toInteger(), 0);
    CHECK_EQ(copied.value(u"k"_s).toInteger(), 5);
    // COR-10: QJsonValue(Type) builds the empty value of that type
    ojson::QJsonObject empty;
    empty.insert(u"s"_s, ojson::QJsonValue(ojson::QJsonValue::String));
    empty.insert(u"a"_s, ojson::QJsonValue(ojson::QJsonValue::Array));
    CHECK(ojson::QJsonDocument(empty).toJson(ojson::QJsonDocument::Compact)
          == R"({"a":[],"s":""})");
    // COR-11: out-of-range reads give Undefined
    CHECK(ojson::QJsonArray().first().isUndefined());
    CHECK(ojson::QJsonDocument::fromJson("[1]").array().at(5).isUndefined());
    // COR-15: key order does not matter to equality, as in Qt
    CHECK(ojson::QJsonDocument::fromJson(R"({"a":1,"b":2})")
          == ojson::QJsonDocument::fromJson(R"({"b":2,"a":1})"));
    // COR-03 / COR-04: a duplicate past the small-table threshold, and a
    // wide object read in linear time (seconds before the fix)
    const ojson::QJsonObject dup
            = ojson::QJsonDocument::fromJson(
                      R"({"k1":1,"k2":2,"k3":3,"k4":4,"k5":5,"k6":6,)"
                      R"("k7":7,"k8":8,"a":1,"a":2})")
                      .object();
    CHECK_EQ(dup.size(), 9);
    CHECK_EQ(dup.value(u"a"_s).toInteger(), 2);
    QByteArray wide = "{";
    for(int i = 0; i < 20000; ++i)
        wide += (i ? ",\"k" : "\"k") + QByteArray::number(i)
                + "\":" + QByteArray::number(i);
    wide += "}";
    CHECK_EQ(ojson::QJsonDocument::fromJson(wide).object().size(), 20000);
    // API-05: a temporary object is captured by its range
    int values = 0;
    for(auto value: ojson::QJsonDocument::fromJson(R"({"a":1,"b":2})")
                            .object()
                            .asKeyValueRange())
        values += value.isUndefined() ? 0 : 1;
    CHECK_EQ(values, 2);
}

int main()
{
    testScalars();
    testErrors();
    testStrings();
    testWriterLayout();
    testContainers();
    testDocument();
    testDuplicateKeys();
    testEquality();
    testAgainstQt();
    testThreading();
    testAuditFixes();
    std::printf("tst_qjson: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
