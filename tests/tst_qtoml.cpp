// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsonobject.h"
#include "qjsonvalue.h"
#include "qtomlarray.h"
#include "qtomldocument.h"
#include "qtomlobject.h"
#include "qtomlwriter_p.h"

#include "../tools/convert/tomljsonconvert.h"
#include "../tools/tomlcheck/tomlcheck.h"
#include "../tools/tomlpp/tomlpp.h"
#include "../tools/tomlvalidate/tomlvalidate.h"
#include "../tools/tq/tqfilter.h"

#include <QtCore/qcoreapplication.h>
#include <QtCore/qfile.h>
#include <QtCore/qregularexpression.h>
#include <QtCore/qstring.h>
#include <QtCore/qtemporarydir.h>
#include <QtCore/qtimezone.h>
#include <QtCore/qurl.h>
#include <QtCore/quuid.h>

#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>

namespace oj = osange::json;
using namespace osange::toml;

using namespace Qt::StringLiterals;

static int g_checks   = 0;
static int g_failures = 0;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        ++g_checks;                                                     \
        if(!(cond))                                                     \
        {                                                               \
            ++g_failures;                                               \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while(false)

static QTomlDocument parseOk(const QString& text)
{
    QTomlParseError     error;
    const QTomlDocument document = QTomlDocument::fromToml(text, &error);
    if(error.error != QTomlParseError::NoError)
    {
        ++g_failures;
        std::printf("FAIL unexpected error '%s' at %d for:\n%s\n",
                    qPrintable(error.errorString()), error.offset,
                    qPrintable(text));
    }
    return document;
}

static QTomlParseError parseError(const QString& text)
{
    QTomlParseError error;
    QTomlDocument::fromToml(text, &error);
    if(error.error == QTomlParseError::NoError)
    {
        ++g_failures;
        std::printf("FAIL expected an error for:\n%s\n", qPrintable(text));
    }
    return error;
}

static void testScalars()
{
    const QTomlDocument document = parseOk(
            uR"(
int1 = +99
int2 = 42
int3 = 0
int4 = -17
big = 9_223_372_036_854_775_807
hex1 = 0xDEADBEEF
hex2 = 0xdead_beef
oct1 = 0o01234567
bin1 = 0b11010110
flt1 = +1.0
flt2 = 3.1415
flt3 = -0.01
flt4 = 5e+22
flt7 = 6.626e-34
flt8 = 224_617.445_991_228
sf1 = inf
sf3 = -inf
sf4 = nan
bool1 = true
bool2 = false
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"int1"_s).toInteger() == 99);
    CHECK(t.value(u"int4"_s).toInteger() == -17);
    CHECK(t.value(u"big"_s).toInteger() == 9223372036854775807LL);
    CHECK(t.value(u"hex1"_s).toInteger() == 0xDEADBEEF);
    CHECK(t.value(u"oct1"_s).toInteger() == 01234567);
    CHECK(t.value(u"bin1"_s).toInteger() == 0b11010110);
    CHECK(t.value(u"flt1"_s).toDouble() == 1.0);
    CHECK(t.value(u"flt7"_s).toDouble() == 6.626e-34);
    CHECK(t.value(u"sf1"_s).toDouble() == qInf());
    CHECK(t.value(u"sf3"_s).toDouble() == -qInf());
    CHECK(qIsNaN(t.value(u"sf4"_s).toDouble()));
    CHECK(t.value(u"bool1"_s).toBool() == true);
    CHECK(t.value(u"bool2"_s).type() == QTomlValue::Boolean);
    // Round-trip through the serializer
    const QTomlDocument reparsed = parseOk(document.toToml());
    CHECK(reparsed.object() == t);

    // A float whose shortest fixed form is a bare integer keeps its
    // type across the serializer (to_chars writes 9223372036854775808,
    // shorter than the scientific form — the writer must add ".0",
    // otherwise the value would re-parse as an Integer)
    const QTomlDocument big = parseOk(
            u"a = 9223372036854775808.0\nb = -9223372036854775809.0\n"
            u"c = 1e15\n"_s);
    CHECK(big.object().value(u"a"_s).isDouble());
    const QTomlDocument bigBack = parseOk(big.toToml());
    CHECK(bigBack.object().value(u"a"_s).isDouble()
          && bigBack.object().value(u"a"_s).toDouble()
                     == 9223372036854775808.0);
    CHECK(bigBack.object().value(u"b"_s).isDouble()
          && bigBack.object().value(u"b"_s).toDouble()
                     == -9223372036854775809.0);
    CHECK(bigBack.object().value(u"c"_s).isDouble()
          && bigBack.object().value(u"c"_s).toDouble() == 1e15);
}

static void testNumbersInvalid()
{
    parseError(u"a = 01\n"_s);                   // leading zero
    parseError(u"a = +0x10\n"_s);                // sign on prefixed integer
    parseError(u"a = 1__2\n"_s);                 // double underscore
    parseError(u"a = _1\n"_s);                   // underscore first
    parseError(u"a = 9223372036854775808\n"_s);  // overflow
    parseError(u"a = .7\n"_s);                   // invalid float
    parseError(u"a = 7.\n"_s);                   // invalid float
    parseError(u"a = 3.e+20\n"_s);               // invalid float
    parseError(u"a = 0x\n"_s);                   // empty prefixed
    parseError(u"a = tru\n"_s);                  // invalid boolean token
    parseError(u"a = 12:3\n"_s);                 // invalid time
}

static void testStrings()
{
    const QTomlDocument document = parseOk(
            uR"(
basic = "I'm a string. \"You can quote me\". Name\tJos\xE9\n"
esc = "\e[1m"
lit = 'C:\Users\nodejs\templates'
mlb = """
The quick brown \

  fox jumps over \
    the lazy dog."""
mlb2 = """Here are two quotation marks: "". Simple enough."""
ml = '''
The first newline is
trimmed in literal strings.
   All other whitespace
   is preserved.
'''
uni = "\u00e9\U0001F600"
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"basic"_s).toString()
          == u"I'm a string. \"You can quote me\". Name\tJos\x00E9\n"_s);
    CHECK(t.value(u"esc"_s).toString() == QString(QChar(0x1B)) + u"[1m"_s);
    CHECK(t.value(u"lit"_s).toString() == u"C:\\Users\\nodejs\\templates"_s);
    CHECK(t.value(u"mlb"_s).toString()
          == u"The quick brown fox jumps over the lazy dog."_s);
    CHECK(t.value(u"mlb2"_s).toString()
          == u"Here are two quotation marks: \"\". Simple enough."_s);
    CHECK(t.value(u"ml"_s).toString()
        == u"The first newline is\ntrimmed in literal strings.\n   All other whitespace\n   is preserved.\n"_s);
    CHECK(t.value(u"uni"_s).toString()
          == QString(QChar(0x00E9))
                     + QString::fromUcs4(&U"\U0001F600"[0], 1));
    parseError(u"a = \"unterminated\n"_s);
    parseError(u"a = \"bad \\q escape\"\n"_s);
    parseError(u"a = \"\\u00\"\n"_s);
    parseError(u"a = \"\\uD800\"\n"_s);  // surrogate
    parseError(u"a = \"\x01\"\n"_s);     // control char
    parseError(u"a = 'line\nbreak'\n"_s);
    parseError(u"a = \"\"\"abc\n"_s);  // unterminated multi-line string
    parseError(u"a = \"\"\"six quotes: \"\"\"\"\"\" \n"_s);  // unescaped 3+
                                                             // quote run in
                                                             // content
}

static void testDatesTimes()
{
    const QTomlDocument document = parseOk(
            uR"(
odt1 = 1979-05-27T07:32:00Z
odt2 = 1979-05-27T00:32:00-07:00
odt3 = 1979-05-27T00:32:00.999999-07:00
odt4 = 1979-05-27 07:32:00Z
odt5 = 1979-05-27 07:32Z
ldt1 = 1979-05-27T07:32:00
ldt2 = 1979-05-27T00:32:00.999999
ldt3 = 1979-05-27T07:32
ld1 = 1979-05-27
lt1 = 07:32:00
lt2 = 00:32:00.999999
lt3 = 07:32
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"odt1"_s).type() == QTomlValue::OffsetDateTime);
    CHECK(t.value(u"odt1"_s).rawText() == u"1979-05-27T07:32:00.000Z"_s);
    CHECK(t.value(u"odt5"_s).type() == QTomlValue::OffsetDateTime);
    CHECK(t.value(u"odt5"_s).rawText() == u"1979-05-27T07:32:00.000Z"_s);
    CHECK(t.value(u"odt2"_s).toDateTime().offsetFromUtc() == -7 * 3600);
    CHECK(t.value(u"ldt3"_s).type() == QTomlValue::LocalDateTime);
    CHECK(t.value(u"ldt3"_s).rawText() == u"1979-05-27T07:32:00.000"_s);
    CHECK(t.value(u"ld1"_s).type() == QTomlValue::LocalDate);
    CHECK(t.value(u"ld1"_s).toDate() == QDate(1979, 5, 27));
    CHECK(t.value(u"lt1"_s).type() == QTomlValue::LocalTime);
    CHECK(t.value(u"lt3"_s).toTime() == QTime(7, 32, 0));
    CHECK(t.value(u"lt2"_s).toTime() == QTime(0, 32, 0, 999));
    CHECK(t.value(u"odt3"_s).rawText() == u"1979-05-27T00:32:00.999-07:00"_s);
    parseError(u"a = 1979-13-27\n"_s);
    parseError(u"a = 1979-05-32\n"_s);
    parseError(u"a = 25:00:00\n"_s);
    parseError(u"a = 07:99:00\n"_s);

    // CRLF inside multi-line strings is legal and normalized to LF
    // (a lone CR stays invalid)
    CHECK(parseOk(u"a = \"\"\"x\r\ny\"\"\"\n"_s)
                  .object()
                  .value(u"a"_s)
                  .toString()
          == u"x\ny"_s);
    CHECK(parseOk(u"a = '''x\r\ny'''\n"_s).object().value(u"a"_s).toString()
          == u"x\ny"_s);
    CHECK(parseOk(u"a = \"\"\"\r\nx\"\"\"\n"_s)
                  .object()
                  .value(u"a"_s)
                  .toString()
          == u"x"_s);  // the newline right after the delimiter is trimmed
    CHECK(parseOk(u"a = \"\"\"x\\\r\n        y\"\"\"\n"_s)
                  .object()
                  .value(u"a"_s)
                  .toString()
          == u"xy"_s);  // line-ending backslash across CRLF
    parseError(u"a = \"\"\"x\ry\"\"\"\n"_s);  // lone CR

    // Equal instants may be spelled differently: "Z" vs "+00:00", a
    // numeric offset carrying the same instant, fraction digits
    const QTomlValue zulu = t.value(u"odt1"_s);
    CHECK(QTomlValue::raw(QTomlValue::OffsetDateTime,
                          u"1979-05-27T07:32:00+00:00"_s)
          == zulu);
    CHECK(QTomlValue::raw(QTomlValue::OffsetDateTime,
                          u"1979-05-27T08:32:00+01:00"_s)
          == zulu);
    CHECK(QTomlValue::raw(QTomlValue::OffsetDateTime,
                          u"1979-05-27T07:32:00.0Z"_s)
          == zulu);
    CHECK(!(QTomlValue::raw(QTomlValue::OffsetDateTime,
                            u"1979-05-27T07:32:01Z"_s)
            == zulu));

    // Hand-built values without a fractional part still convert
    const QTomlValue wholeSecond = QTomlValue::raw(QTomlValue::LocalDateTime,
                                                   u"1979-05-27T07:32:00"_s);
    CHECK(wholeSecond.toDateTime()
          == QDateTime(QDate(1979, 5, 27), QTime(7, 32, 0)));
    const QTomlValue wholeSecondTime
            = QTomlValue::raw(QTomlValue::LocalTime, u"07:32:00"_s);
    CHECK(wholeSecondTime.toTime() == QTime(7, 32, 0));

    const QTomlDocument reparsed = parseOk(document.toToml());
    CHECK(reparsed.object() == t);
}

static void testArrays()
{
    const QTomlDocument document = parseOk(
            uR"(
integers = [ 1, 2, 3 ]
integers3 = [
  1,
  2, # this is ok
]
nested = [ [ 1, 2 ], ["a", "b", "c"] ]
mixed = [ 0.1, "one", true ]
empty = []
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"integers"_s).toArray().size() == 3);
    CHECK(t.value(u"integers"_s).toArray().at(2).toInteger() == 3);
    CHECK(t.value(u"integers3"_s).toArray().size() == 2);
    CHECK(t.value(u"nested"_s).toArray().at(1).toArray().at(0).toString()
          == u"a"_s);
    CHECK(t.value(u"mixed"_s).toArray().at(1).type() == QTomlValue::String);
    CHECK(t.value(u"empty"_s).toArray().isEmpty());
    parseError(u"a = [1, 2\n"_s);  // unterminated
    parseError(u"a = [1 2]\n"_s);  // missing comma
}

static void testInlineTables()
{
    const QTomlDocument document = parseOk(
            uR"(
name = { first = "Tom", last = "Preston-Werner" }
point = {x=1, y=2}
animal = { type.name = "pug" }
contact = {
    personal = {
        name = "Donald Duck",
        email = "donald@duckburg.com",
    },
    work = {
        name = "Coin cleaner",
    },
}
empty = {}
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"name"_s).toObject().value(u"first"_s).toString()
          == u"Tom"_s);
    CHECK(t.value(u"point"_s).toObject().value(u"y"_s).toInteger() == 2);
    CHECK(t.value(u"animal"_s)
                  .toObject()
                  .value(u"type"_s)
                  .toObject()
                  .value(u"name"_s)
                  .toString()
          == u"pug"_s);
    CHECK(t.value(u"contact"_s)
                  .toObject()
                  .value(u"work"_s)
                  .toObject()
                  .value(u"name"_s)
                  .toString()
          == u"Coin cleaner"_s);
    CHECK(t.value(u"empty"_s).toObject().isEmpty());
    parseError(u"a = { x = 1, x = 2 }\n"_s);  // duplicate inside inline
    parseError(u"a = { x = 1\n"_s);           // unterminated
    // Extending an inline table is invalid
    parseError(
            u"[product]\ntype = { name = \"Nail\" }\ntype.edible = false\n"_s);
    parseError(
            u"[product]\ntype.name = \"Nail\"\ntype = { edible = false }\n"_s);
    const QTomlDocument reparsed = parseOk(document.toToml());
    CHECK(reparsed.object() == t);
}

static void testTables()
{
    const QTomlDocument document = parseOk(
            uR"(
[table-1]
key1 = "some string"
key2 = 123

[ table-2 ]
key1 = "another string"

[dog."tater.man"]
type.name = "pug"

[x.y.z.w] # for this to work

[x] # defining a super-table afterward is ok

[fruit.apple]
texture = "smooth"

[fruit.orange]
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"table-1"_s).toObject().value(u"key2"_s).toInteger()
          == 123);
    CHECK(t.value(u"dog"_s)
                  .toObject()
                  .value(u"tater.man"_s)
                  .toObject()
                  .value(u"type"_s)
                  .toObject()
                  .value(u"name"_s)
                  .toString()
          == u"pug"_s);
    CHECK(t.contains(u"x"_s));
    CHECK(t.value(u"fruit"_s)
                  .toObject()
                  .value(u"apple"_s)
                  .toObject()
                  .value(u"texture"_s)
                  .toString()
          == u"smooth"_s);
    // Redefinitions
    parseError(
            u"[fruit]\napple = \"red\"\n\n[fruit]\norange = \"orange\"\n"_s);
    parseError(
            u"[fruit]\napple = \"red\"\n\n[fruit.apple]\ntexture = \"smooth\"\n"_s);
    parseError(u"a = 1\n[a]\n"_s);           // value then table
    parseError(u"[a]\nb.c = 1\n[a.b]\n"_s);  // dotted table then header
    const QTomlDocument reparsed = parseOk(document.toToml());
    CHECK(reparsed.object() == t);
}

static void testArraysOfTables()
{
    const QTomlDocument document = parseOk(
            uR"(
[[fruits]]
name = "apple"

[fruits.physical]
color = "red"
shape = "round"

[[fruits.varieties]]
name = "red delicious"

[[fruits.varieties]]
name = "granny smith"

[[fruits]]
name = "banana"

[[fruits.varieties]]
name = "plantain"

[[products]]
name = "Hammer"
sku = 738594937

[[products]]

[[products]]
name = "Nail"
sku = 284758393
color = "gray"
)"_s);
    const QTomlObject& t      = document.object();
    const QTomlArray   fruits = t.value(u"fruits"_s).toArray();
    CHECK(fruits.size() == 2);
    CHECK(fruits.at(0)
                  .toObject()
                  .value(u"physical"_s)
                  .toObject()
                  .value(u"color"_s)
                  .toString()
          == u"red"_s);
    CHECK(fruits.at(0).toObject().value(u"varieties"_s).toArray().size()
          == 2);
    CHECK(fruits.at(0)
                  .toObject()
                  .value(u"varieties"_s)
                  .toArray()
                  .at(1)
                  .toObject()
                  .value(u"name"_s)
                  .toString()
          == u"granny smith"_s);
    CHECK(fruits.at(1)
                  .toObject()
                  .value(u"varieties"_s)
                  .toArray()
                  .at(0)
                  .toObject()
                  .value(u"name"_s)
                  .toString()
          == u"plantain"_s);
    CHECK(t.value(u"products"_s).toArray().size() == 3);
    CHECK(t.value(u"products"_s).toArray().at(1).toObject().isEmpty());
    // Conflicts
    parseError(u"fruits = []\n\n[[fruits]]\n"_s);  // static array
    parseError(
            u"[fruit.physical]\ncolor = \"red\"\n\n[[fruit]]\nname = \"apple\"\n"_s);
    parseError(
            u"[[fruits]]\nname = \"apple\"\n\n[[fruits.varieties]]\nname = \"red\"\n\n[fruits.varieties]\nname = \"smith\"\n"_s);
    parseError(
            u"[fruits.physical]\ncolor = \"red\"\n\n[[fruits.physical]]\ncolor = \"green\"\n"_s);
    const QTomlDocument reparsed = parseOk(document.toToml());
    CHECK(reparsed.object() == t);
}

static void testDottedKeys()
{
    const QTomlDocument document = parseOk(
            uR"(
name = "Orange"
physical.color = "orange"
physical.shape = "round"
site."google.com" = true
fruit. color = "yellow"
3.14159 = "pi"
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"physical"_s).toObject().value(u"color"_s).toString()
          == u"orange"_s);
    CHECK(t.value(u"site"_s).toObject().value(u"google.com"_s).toBool());
    CHECK(t.value(u"fruit"_s).toObject().value(u"color"_s).toString()
          == u"yellow"_s);
    CHECK(t.value(u"3"_s).toObject().value(u"14159"_s).toString() == u"pi"_s);
    // Whitespace around dots (TOML 1.0+)
    const QTomlDocument spaced = parseOk(
            uR"(
count . b = 2
a = { x   .   y = 1 }
[ g . h . i ]
j . k . l = 1
)"_s);
    const QTomlObject& s = spaced.object();
    CHECK(s.value(u"count"_s).toObject().value(u"b"_s).toInteger() == 2);
    CHECK(s.value(u"g"_s).toObject().value(u"h"_s).toObject().contains(
            u"i"_s));
    CHECK(s.value(u"g"_s)
                  .toObject()
                  .value(u"h"_s)
                  .toObject()
                  .value(u"i"_s)
                  .toObject()
                  .value(u"j"_s)
                  .toObject()
                  .value(u"k"_s)
                  .toObject()
                  .value(u"l"_s)
                  .toInteger()
          == 1);
    CHECK(s.value(u"a"_s)
                  .toObject()
                  .value(u"x"_s)
                  .toObject()
                  .value(u"y"_s)
                  .toInteger()
          == 1);
    parseError(u"name = \"Tom\"\nname = \"Pradyun\"\n"_s);
    parseError(u"spelling = \"favorite\"\n\"spelling\" = \"favourite\"\n"_s);
    parseError(u"fruit.apple = 1\nfruit.apple.smooth = true\n"_s);
    parseError(u"fruit.apple.smooth = true\nfruit.apple = 1\n"_s);
}

static void testStructureErrors()
{
    parseError(u"= \"no key\"\n"_s);
    parseError(u"a = \n"_s);
    parseError(u"a = 1 garbage\n"_s);
    parseError(u"[a\n"_s);
    parseError(u"[[a]\nb = 1\n"_s);
    parseError(u"a = 1 b = 2\n"_s);
    parseError(u"[a] b = 1\n"_s);
}

static void testExampleFile()
{
    QFile file(QStringLiteral(QTOML_DATA_DIR) + u"/example.toml"_s);
    CHECK(file.open(QIODevice::ReadOnly));
    if(!file.isOpen())
        return;
    const QString       text     = QString::fromUtf8(file.readAll());
    const QTomlDocument document = parseOk(text);
    const QTomlObject&  t        = document.object();
    CHECK(t.value(u"title"_s).toString() == u"QToml Example"_s);
    CHECK(t.value(u"database"_s)
                  .toObject()
                  .value(u"limits"_s)
                  .toObject()
                  .value(u"max"_s)
                  .toInteger()
          == 5000);
    CHECK(t.value(u"servers"_s)
                  .toObject()
                  .value(u"alpha"_s)
                  .toObject()
                  .value(u"ip"_s)
                  .toString()
          == u"10.0.0.1"_s);
    CHECK(t.value(u"products"_s).toArray().size() == 3);
    CHECK(t.value(u"owner"_s).toObject().value(u"dob"_s).type()
          == QTomlValue::OffsetDateTime);
    // Round-trip: parse, serialize, parse again, compare
    const QTomlDocument reparsed = parseOk(document.toToml());
    CHECK(reparsed.object() == t);
}

static void testUtf8()
{
    // Strict decoding: valid input
    QTomlParseError     error;
    QString             decoded;
    const QTomlDocument ok = QTomlDocument::fromUtf8(
            QByteArray("a = 1\nb = \"é\"\n"), &error, &decoded);
    CHECK(error.error == QTomlParseError::NoError);
    CHECK(ok.object().value(u"a"_s).toInteger() == 1);
    CHECK(decoded == u"a = 1\nb = \"é\"\n"_s);

    // Leading BOM is ignored
    const QTomlDocument bom
            = QTomlDocument::fromUtf8(QByteArray("\xef\xbb\xbf"
                                                 "a = 1\n"),
                                      &error);
    CHECK(error.error == QTomlParseError::NoError);
    CHECK(bom.object().value(u"a"_s).toInteger() == 1);

    // A mid-stream BOM is invalid content (syntax error, not a decoding
    // error) — Qt only swallows leading BOMs
    const QTomlDocument midBom
            = QTomlDocument::fromUtf8(QByteArray("a = \xef\xbb\xbf"
                                                 "1\n"),
                                      &error);
    CHECK(error.error != QTomlParseError::NoError);
    CHECK(error.error != QTomlParseError::InvalidUtf8);

    // Double leading BOM is rejected
    const QTomlDocument twoBoms
            = QTomlDocument::fromUtf8(QByteArray("\xef\xbb\xbf"
                                                 "\xef\xbb\xbf"
                                                 "a = 1\n"),
                                      &error);
    CHECK(error.error == QTomlParseError::InvalidUtf8);

    // Invalid byte: InvalidUtf8, no silent replacement
    const QTomlDocument bad
            = QTomlDocument::fromUtf8(QByteArray("a = \"\xff\"\n"), &error);
    CHECK(error.error == QTomlParseError::InvalidUtf8);
    CHECK(bad.isNull());

    // Truncated sequence at end of data
    const QTomlDocument truncated = QTomlDocument::fromUtf8(
            QByteArray("a = \"\"\"\nhello\n\"\"\"\n# \xc3"), &error);
    CHECK(error.error == QTomlParseError::InvalidUtf8);
    CHECK(truncated.isNull());

    // toUtf8
    const QTomlDocument document = parseOk(u"a = 1\nb = \"é\"\n"_s);
    CHECK(document.toUtf8() == document.toToml().toUtf8());
    CHECK(QTomlDocument().toUtf8().isEmpty());
    // TomlFormat mirrors oj::QJsonDocument::JsonFormat; the parameter is
    // currently ignored (single canonical TOML form)
    CHECK(document.toToml(QTomlDocument::Indented)
          == document.toToml(QTomlDocument::Compact));
    CHECK(document.toToml(QTomlDocument::Compact) == document.toToml());
    CHECK(document.toUtf8(QTomlDocument::Compact)
          == document.toToml().toUtf8());

    // sortKeys: entries of every table sorted (QString order), sub-table
    // headers keeping the document order; default keeps insertion order.
    const QTomlDocument unsorted = parseOk(
            u"z = 1\n"
            u"[inner]\n"
            u"y = 2\n"
            u"x = 3\n"
            u"[[list]]\n"
            u"b = true\n"
            u"a = 4\n"
            u"[[list]]\n"
            u"d = 5\n"
            u"c = { k = 1, j = 2 }\n"_s);
    const QString sortedToml = unsorted.toToml(QTomlDocument::Indented, true);
    CHECK(sortedToml ==
          // scalars sorted per table; headers keep the document order
          u"z = 1\n"
          u"[inner]\n"
          u"x = 3\n"
          u"y = 2\n"
          u"[[list]]\n"
          u"a = 4\n"
          u"b = true\n"
          u"[[list]]\n"
          u"d = 5\n"
          u"[list.c]\n"
          u"j = 2\n"
          u"k = 1\n"_s);
    // default: insertion order untouched (the canonical form of the
    // source text is the text itself)
    CHECK(unsorted.toToml() ==
             u"z = 1\n"
             u"[inner]\n"
             u"y = 2\n"
             u"x = 3\n"
             u"[[list]]\n"
             u"b = true\n"
             u"a = 4\n"
             u"[[list]]\n"
             u"d = 5\n"
             u"[list.c]\n"
             u"k = 1\n"
             u"j = 2\n"_s);
    // idempotent: writing the sorted document sorted again is a fixpoint
    CHECK(parseOk(sortedToml).toToml(QTomlDocument::Indented, true)
          == sortedToml);

    // isArray/isObject mirror oj::QJsonDocument: the TOML root is always a
    // table, so isArray() is always false; a parsed document (even an
    // empty one) is an object; a null document is neither
    CHECK(!document.isArray());
    CHECK(document.isObject());
    CHECK(!document.isNull());
    const QTomlDocument empty = parseOk(u""_s);
    CHECK(!empty.isArray());
    CHECK(empty.isObject());
    CHECK(empty.isEmpty());
    CHECK(!QTomlDocument().isArray());
    CHECK(!QTomlDocument().isObject());
    CHECK(QTomlDocument().isNull());
    // operator[](key): root-table shortcut, Undefined if absent
    CHECK(document[u"b"_s].toString() == u"é"_s);
    CHECK(document[u"missing"_s].isUndefined());
    CHECK(QTomlDocument()[u"any"_s].isUndefined());
}

static void testVariant()
{
    // Scalars: round trip
    const QTomlValue integer(42);
    CHECK(integer.toVariant().toLongLong() == 42);
    CHECK(QTomlValue::fromVariant(integer.toVariant()) == integer);

    const QTomlValue real(2.5);
    CHECK(real.toVariant().toDouble() == 2.5);
    CHECK(QTomlValue::fromVariant(real.toVariant()) == real);

    const QTomlValue text(u"hello"_s);
    CHECK(text.toVariant().toString() == u"hello"_s);
    CHECK(QTomlValue::fromVariant(text.toVariant()) == text);

    const QTomlValue truth(true);
    CHECK(truth.toVariant().toBool());
    CHECK(QTomlValue::fromVariant(truth.toVariant()) == truth);

    // Undefined → invalid QVariant → back to Undefined
    CHECK(!QTomlValue().toVariant().isValid());
    CHECK(QTomlValue::fromVariant(QVariant()).isUndefined());
    CHECK(QTomlValue::fromVariant(QVariant(qlonglong(7))).toInteger() == 7);

    // Dates and times: round trip through Qt types
    const QTomlDocument document = parseOk(
            uR"(
odt = 1979-05-27T07:32:00+01:30
odt-z = 1979-05-27T07:32:00Z
ldt = 1979-05-27T07:32:00
ld = 1979-05-27
lt = 07:32:00
)"_s);
    const QTomlObject& t = document.object();
    CHECK(t.value(u"odt"_s).toVariant().typeId() == QMetaType::QDateTime);
    CHECK(t.value(u"ld"_s).toVariant().typeId() == QMetaType::QDate);
    CHECK(t.value(u"lt"_s).toVariant().typeId() == QMetaType::QTime);
    for(const QString& key:
        {u"odt"_s, u"odt-z"_s, u"ldt"_s, u"ld"_s, u"lt"_s})
        CHECK(QTomlValue::fromVariant(t.value(key).toVariant())
              == t.value(key));
    // The offset is preserved
    const QDateTime odt = t.value(u"odt"_s).toVariant().toDateTime();
    CHECK(odt.timeSpec() == Qt::OffsetFromUTC);
    CHECK(odt.offsetFromUtc() == 5400);
    // A local QDateTime becomes LocalDateTime, a UTC one OffsetDateTime
    const QDateTime local = QDateTime(QDate(2024, 1, 2), QTime(3, 4, 5),
                                      QTimeZone::LocalTime);
    CHECK(QTomlValue::fromVariant(local).isLocalDateTime());
    const QDateTime utc
            = QDateTime(QDate(2024, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    CHECK(QTomlValue::fromVariant(utc).isOffsetDateTime());
    CHECK(QTomlValue::fromVariant(QDate(2024, 1, 2)).isLocalDate());
    CHECK(QTomlValue::fromVariant(QTime(1, 2, 3)).isLocalTime());

    // Nested array and table: round trip
    const QTomlDocument nested = parseOk(
            uR"(
list = [1, "two", 3.5, true]
[inner]
x = 1
)"_s);
    const QVariant listVariant = nested.object().value(u"list"_s).toVariant();
    CHECK(listVariant.toList().size() == 4);
    CHECK(QTomlValue::fromVariant(listVariant)
          == nested.object().value(u"list"_s));
    const QVariant mapVariant = nested.object().toVariant();
    CHECK(mapVariant.toMap().value(u"inner"_s).toMap().value(u"x"_s).toInt()
          == 1);
    const QTomlValue rebuilt = QTomlValue::fromVariant(mapVariant);
    CHECK(rebuilt.isObject());
    CHECK(rebuilt.toObject()
                  .value(u"inner"_s)
                  .toObject()
                  .value(u"x"_s)
                  .toInteger()
          == 1);
    CHECK(rebuilt.toObject().value(u"list"_s).isArray());

    // Types with no TOML equivalent → Undefined
    CHECK(QTomlValue::fromVariant(
                  QVariant::fromValue(QRegularExpression(u"x"_s)))
                  .isUndefined());
    // Null QVariant → Undefined regardless of the carried type (like Qt)
    CHECK(QTomlValue::fromVariant(QVariant::fromValue(nullptr))
                  .isUndefined());
    // QUrl and QUuid → strings (like oj::QJsonValue::fromVariant)
    CHECK(QTomlValue::fromVariant(QUrl(u"https://example.com/a b"_s))
                  .toString()
          == u"https://example.com/a%20b"_s);
    CHECK(QTomlValue::fromVariant(QUuid(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10))
                  .toString()
          == u"00000000-0001-0002-0304-05060708090a"_s);
    // QStringList → array of strings
    CHECK(QTomlValue::fromVariant(QStringList{u"a"_s, u"b"_s})
                  .toArray()
                  .size()
          == 2);
    // ULongLong beyond INT64_MAX → float (like oj::QJsonValue)
    const QTomlValue huge = QTomlValue::fromVariant(
            QVariant::fromValue(qulonglong(18446744073709551615ULL)));
    CHECK(huge.isDouble());

    // Document level: toVariant / fromVariant
    CHECK(nested.object()
                  .toVariant()
                  .toMap()
                  .value(u"inner"_s)
                  .toMap()
                  .value(u"x"_s)
                  .toInt()
          == 1);
    CHECK(nested.toVariant() == nested.object().toVariant());
    CHECK(!QTomlDocument().toVariant().isValid());
    const QTomlDocument fromMap = QTomlDocument::fromVariant(mapVariant);
    CHECK(!fromMap.isNull());
    CHECK(fromMap.object()
                  .value(u"inner"_s)
                  .toObject()
                  .value(u"x"_s)
                  .toInteger()
          == 1);
    CHECK(QTomlDocument::fromVariant(QVariant(42)).isNull());
}

static void testNullAndEmpty()
{
    const QTomlDocument document;
    CHECK(document.isNull());
    CHECK(document.isEmpty());
    CHECK(document.toToml().isEmpty());
    const QTomlDocument empty = parseOk(u"# only a comment\n"_s);
    CHECK(!empty.isNull());
    CHECK(empty.isEmpty());
    CHECK(QTomlDocument() == QTomlDocument());
}

// QJson* API alignments (oj::QJsonValue, oj::QJsonArray, oj::QJsonObject,
// oj::QJsonDocument, oj::QJsonParseError).
static void testApiParity()
{
    // QTomlValue::toInt (miroir oj::QJsonValue::toInt)
    CHECK(QTomlValue(42).toInt() == 42);
    CHECK(QTomlValue(42).toInt(-1) == 42);
    CHECK(QTomlValue(9223372036854775807LL).toInt(-1) == -1);
    CHECK(QTomlValue(-9223372036854775807LL - 1).toInt(-1) == -1);
    CHECK(QTomlValue(2.0).toInt() == 2);
    CHECK(QTomlValue(2.5).toInt(-1) == -1);
    CHECK(QTomlValue(std::nan("")).toInt(-1) == -1);
    CHECK(QTomlValue(std::numeric_limits<double>::infinity()).toInt(-1)
          == -1);
    CHECK(QTomlValue().toInt(-1) == -1);
    CHECK(QTomlValue(u"text"_s).toInt(-1) == -1);

    // swap on the four classes (mirroring QJson*)
    QTomlValue a = QTomlValue(u"one"_s);
    QTomlValue b = QTomlValue(2);
    a.swap(b);
    CHECK(a.toInteger() == 2);
    CHECK(b.toString() == u"one"_s);

    QTomlArray arrayA;
    arrayA.append(QTomlValue(1));
    QTomlArray arrayB;
    arrayB.append(QTomlValue(u"two"_s));
    arrayA.swap(arrayB);
    CHECK(arrayA.at(0).toString() == u"two"_s);
    CHECK(arrayB.at(0).toInteger() == 1);

    QTomlObject tableA;
    tableA.insert(u"k"_s, QTomlValue(1));
    QTomlObject tableB;
    tableB.insert(u"other"_s, QTomlValue(2));
    tableA.swap(tableB);
    CHECK(tableA.contains(u"other"_s));
    CHECK(!tableA.contains(u"k"_s));
    CHECK(tableB.contains(u"k"_s));
    CHECK(!tableB.contains(u"other"_s));

    QTomlDocument docA = parseOk(u"a = 1\n"_s);
    QTomlDocument docB;
    docA.swap(docB);
    CHECK(docB.object().value(u"a"_s).toInteger() == 1);
    CHECK(docA.isNull());

    // QTomlArray::fromStringList / fromVariantList / toVariantList
    const QTomlArray fromStrings
            = QTomlArray::fromStringList(QStringList{u"a"_s, u"b"_s});
    CHECK(fromStrings.size() == 2);
    CHECK(fromStrings.at(0).toString() == u"a"_s);
    const QVariantList list{1, u"x"_s, true};
    const QTomlArray   fromList = QTomlArray::fromVariantList(list);
    CHECK(fromList.size() == 3);
    CHECK(fromList.at(0).toInteger() == 1);
    CHECK(fromList.at(1).toString() == u"x"_s);
    CHECK(fromList.at(2).toBool());
    const QVariantList back = fromList.toVariantList();
    CHECK(back.size() == 3);
    CHECK(back.at(0).toLongLong() == 1);
    CHECK(back.at(1).toString() == u"x"_s);
    CHECK(QTomlArray::fromVariantList(QVariantList()).isEmpty());

    // QTomlObject::take (miroir oj::QJsonObject::take)
    QTomlObject t;
    t.insert(u"present"_s, QTomlValue(7));
    const QTomlValue taken = t.take(u"present"_s);
    CHECK(taken.toInteger() == 7);
    CHECK(!t.contains(u"present"_s));
    CHECK(t.take(u"absent"_s).isUndefined());

    // QTomlObject::toVariantMap / toVariantHash / fromVariantMap /
    // fromVariantHash
    const QTomlObject source = parseOk(uR"(
b = 2
a = { x = 1 }
list = [1, 2]
)"_s)
                                       .object();
    const QVariantMap map = source.toVariantMap();
    CHECK(map.size() == 3);
    CHECK(map.value(u"a"_s).toMap().value(u"x"_s).toLongLong() == 1);
    CHECK(source.toVariant() == map);
    const QVariantHash hash = source.toVariantHash();
    CHECK(hash.size() == 3);
    CHECK(hash.value(u"b"_s).toLongLong() == 2);
    const QTomlObject fromMap = QTomlObject::fromVariantMap(map);
    CHECK(fromMap == source);
    const QTomlObject fromHash = QTomlObject::fromVariantHash(hash);
    CHECK(fromHash == source);
    CHECK(QTomlObject::fromVariantMap(QVariantMap()).isEmpty());

    // QTomlParseError::DeepNesting (miroir oj::QJsonParseError::DeepNesting)
    QString deep = u"a = "_s;
    for(int i = 0; i < 200; ++i)
        deep += u"["_s;
    for(int i = 0; i < 200; ++i)
        deep += u"]"_s;
    deep += u"\n"_s;
    const QTomlParseError deepError = parseError(deep);
    CHECK(deepError.error == QTomlParseError::DeepNesting);
    CHECK(deepError.errorString() == u"value nested too deeply"_s);
    // Nesting below the limit is still accepted
    QString ok = u"a = "_s;
    for(int i = 0; i < 100; ++i)
        ok += u"["_s;
    for(int i = 0; i < 100; ++i)
        ok += u"]"_s;
    ok += u"\n"_s;
    parseOk(ok);

    // Deep inline tables hit the same limit (depth threaded through
    // parseInlineTable -> parseKeyValueInto -> parseValue)
    QString deepTable = u"a = "_s;
    for(int i = 0; i < 200; ++i)
        deepTable += u"{ k = "_s;
    deepTable += u"1"_s;
    for(int i = 0; i < 200; ++i)
        deepTable += u" }"_s;
    deepTable += u"\n"_s;
    const QTomlParseError deepTableError = parseError(deepTable);
    CHECK(deepTableError.error == QTomlParseError::DeepNesting);
    QString okTable = u"a = "_s;
    for(int i = 0; i < 10; ++i)
        okTable += u"{ k = "_s;
    okTable += u"1"_s;
    for(int i = 0; i < 10; ++i)
        okTable += u" }"_s;
    okTable += u"\n"_s;
    const QTomlDocument okDoc  = parseOk(okTable);
    const QTomlValue    okLeaf = okDoc.object()
                                      .value(u"a"_s)
                                      .toObject()
                                      .value(u"k"_s)
                                      .toObject()
                                      .value(u"k"_s);
    CHECK(okLeaf.isObject());  // 9 niveaux restants sous « a »
    // Inline table nested in an array is bounded too
    QString mixed = u"a = ["_s;
    for(int i = 0; i < 200; ++i)
        mixed += u"{ k = "_s;
    mixed += u"1"_s;
    for(int i = 0; i < 200; ++i)
        mixed += u" }"_s;
    mixed += u"]\n"_s;
    CHECK(parseError(mixed).error == QTomlParseError::DeepNesting);

    // Undefined sentinel: default-constructed QTomlValue (regression:
    // the Type ctor used to Q_ASSERT on Undefined)
    const QTomlValue undefinedDefault;
    CHECK(undefinedDefault.isUndefined());
    CHECK(!undefinedDefault.isBoolean() && !undefinedDefault.isInteger()
          && !undefinedDefault.isDouble() && !undefinedDefault.isString()
          && !undefinedDefault.isArray() && !undefinedDefault.isObject());
    CHECK(undefinedDefault == QTomlValue(QTomlValue::Undefined));
    const QTomlValue explicitUndefined(QTomlValue::Undefined);
    CHECK(explicitUndefined.isUndefined());
    CHECK(explicitUndefined.toString().isEmpty());

    // --- oj::QJsonValue::setArray / setObject ---
    QTomlValue setter;
    setter.setArray(QTomlArray::fromStringList(QStringList{u"x"_s}));
    CHECK(setter.isArray());
    CHECK(setter.toArray().at(0).toString() == u"x"_s);
    QTomlObject obj;
    obj.insert(u"k"_s, QTomlValue(3));
    setter.setObject(obj);
    CHECK(setter.isObject());
    CHECK(setter.toObject().value(u"k"_s).toInteger() == 3);

    // --- oj::QJsonArray-style operators / STL aliases ---
    QTomlArray arr = QTomlArray::fromStringList(QStringList{u"a"_s});
    arr << QTomlValue(u"b"_s);
    CHECK(arr.size() == 2 && arr.last().toString() == u"b"_s);
    QTomlArray tail = QTomlArray::fromStringList(QStringList{u"c"_s});
    arr += tail;
    CHECK(arr.size() == 3 && arr.at(2).toString() == u"c"_s);
    const QTomlArray all = arr + tail;
    CHECK(all.size() == 4 && all.first().toString() == u"a"_s
          && all.last().toString() == u"c"_s);
    arr.push_back(QTomlValue(u"z"_s));
    arr.push_front(QTomlValue(u"top"_s));
    CHECK(arr.first().toString() == u"top"_s
          && arr.last().toString() == u"z"_s);
    arr.pop_back();
    arr.pop_front();
    CHECK(arr.size() == 3 && arr.first().toString() == u"a"_s
          && arr.last().toString() == u"c"_s);

    // --- toStringView (mirrors oj::QJsonValue::toStringView, since 6.10) ---
    const QTomlValue str = QTomlValue(u"hello"_s);
    CHECK(str.toStringView() == u"hello"_s);
    CHECK(QTomlValue().toStringView(u"fallback"_s) == u"fallback"_s);

    // --- toArray(default) / toObject(default) ---
    const QTomlArray fallbackArray
            = QTomlArray::fromStringList(QStringList{u"f"_s});
    CHECK(QTomlValue().toArray(fallbackArray) == fallbackArray);
    CHECK(setter.toArray(fallbackArray) == fallbackArray);
    CHECK(setter.toArray().isEmpty());
    const QTomlObject fallbackObject
            = QTomlObject::fromVariantMap(QVariantMap{{u"z"_s, QVariant(1)}});
    CHECK(QTomlValue().toObject(fallbackObject) == fallbackObject);
    CHECK(setter.toObject(fallbackObject) == obj);

    // --- oj::QJsonValue::operator[] ---
    const QTomlValue indexed = parseOk(uR"(
[t]
a = 1
list = [10, 20]
)"_s)
                                       .object()
                                       .value(u"t"_s);
    CHECK(indexed[u"a"_s].toInteger() == 1);
    CHECK(indexed[u"absent"_s].isUndefined());
    CHECK(indexed[u"list"_s][1].toInteger() == 20);

    // --- oj::QJsonValue::fromJson / toJson → fromToml / toToml ---
    const QTomlValue parsed = QTomlValue::fromToml(u"  { a = 1 }  "_s);
    CHECK(parsed.isObject());
    CHECK(parsed.toObject().value(u"a"_s).toInteger() == 1);
    QTomlParseError valueError;
    CHECK(QTomlValue::fromToml(u"1, 2"_s, &valueError).isUndefined());
    CHECK(valueError.error == QTomlParseError::TrailingGarbage);
    CHECK(QTomlValue::fromToml(u"[1,"_s, &valueError).isUndefined());
    CHECK(valueError.error == QTomlParseError::UnterminatedArray);
    CHECK(QTomlValue::fromToml(u""_s).isUndefined());
    CHECK(QTomlValue(42).toToml() == u"42"_s);
    CHECK(QTomlValue(u"hi"_s).toToml() == u"\"hi\""_s);
    CHECK(QTomlValue::fromToml(u"[1, \"two\"]"_s).toToml()
          == u"[1, \"two\"]"_s);
    CHECK(parsed.toToml() == u"{ a = 1 }"_s);
    // Full value round trip
    const QTomlValue roundTrip
            = QTomlValue::fromToml(parsed.toToml(), &valueError);
    CHECK(valueError.error == QTomlParseError::NoError);
    CHECK(roundTrip == parsed);

    // --- oj::QJsonArray: count/empty, removeFirst/removeLast, erase,
    // mutable iterator, non-const operator[], constBegin/constEnd ---
    QTomlArray array;
    array.append(QTomlValue(1));
    array.append(QTomlValue(2));
    array.append(QTomlValue(3));
    CHECK(array.count() == 3);
    CHECK(!array.empty());
    array.removeFirst();
    array.removeLast();
    CHECK(array.size() == 1);
    CHECK(array.at(0).toInteger() == 2);
    QTomlArray full = QTomlArray::fromVariantList(QVariantList{1, 2, 3, 4});
    full[0]         = QTomlValue(10);
    CHECK(full.at(0).toInteger() == 10);
    *full.begin() = QTomlValue(100);
    CHECK(full.at(0).toInteger() == 100);
    for(QTomlValueRef v: full)
        if(v.isInteger())
            v = QTomlValue(v.toInteger() * 2);
    CHECK(full.at(1).toInteger() == 4);
    CHECK(full.at(3).toInteger() == 8);
    auto it = full.begin();
    ++it;
    const auto next = full.erase(it);
    CHECK(next->toInteger() == 6);
    CHECK(full.size() == 3);
    CHECK(full.at(1).toInteger() == 6);
    CHECK(full.constBegin()->toInteger() == 200);
    CHECK(full.constEnd() - full.constBegin() == 3);

    // --- oj::QJsonObject: count/length/empty, find/constFind, erase,
    // non-const operator[], mutable iterator, keyValue, constBegin ---
    QTomlObject table;
    table.insert(u"a"_s, QTomlValue(1));
    table.insert(u"b"_s, QTomlValue(2));
    table.insert(u"c"_s, QTomlValue(3));
    CHECK(table.count() == 3);
    CHECK(table.length() == 3);
    CHECK(!table.empty());
    CHECK(table.find(u"b") != table.end());
    CHECK(table.find(u"b")->toInteger() == 2);
    CHECK(table.find(u"zz") == table.end());
    CHECK(table.constFind(u"a") != table.cend());
    CHECK(table.constFind(u"zz") == table.cend());
    *table.find(u"b") = QTomlObject();
    CHECK(table.value(u"b"_s).isObject());
    auto tableIt = table.find(u"a");
    *tableIt     = QTomlValue(99);
    CHECK(table.value(u"a"_s).toInteger() == 99);
    const auto erasedNext = table.erase(table.find(u"a"));
    CHECK(erasedNext != table.end());
    CHECK(erasedNext.key() == u"b"_s);
    CHECK(!table.contains(u"a"_s));
    CHECK(table.size() == 2);
    // const iterator built from the mutable iterator
    QTomlObject::const_iterator cit = table.begin();
    CHECK(cit.key() == u"b"_s);
    // non-const operator[]: inserts Undefined when absent
    QTomlObject& nonConst = table;
    CHECK(nonConst[u"new"_s].isUndefined());
    CHECK(table.contains(u"new"_s));
    CHECK(table.size() == 3);
    nonConst[u"new"_s] = QTomlValue(u"filled"_s);
    CHECK(table.value(u"new"_s).toString() == u"filled"_s);
    // keyValueBegin / asKeyValueRange: refs like oj::QJsonObject's
    // QKeyValueRef (const key, writable value), structured bindings work
    qsizetype pairsSeen = 0;
    QString   joined;
    for(auto [key, value]: table.asKeyValueRange())
    {
        joined += key;
        CHECK(!value.isUndefined());
        ++pairsSeen;
    }
    CHECK(pairsSeen == 3);
    CHECK(joined == u"bcnew"_s);
    // the mutable range writes through
    for(auto [key, value]: table.asKeyValueRange())
        if(key == u"new"_s)
            value = QTomlValue(u"rewritten"_s);
    CHECK(table.value(u"new"_s).toString() == u"rewritten"_s);
    auto kvIt = table.keyValueBegin();
    CHECK((*kvIt).key == u"b"_s);
    CHECK((*kvIt).value.isObject());
    CHECK(table.keyValueEnd() != kvIt);
    // const object: read-only range, same shape
    const QTomlObject& ctable = table;
    qsizetype          cpairs = 0;
    for(auto [key, value]: ctable.asKeyValueRange())
    {
        CHECK(!value.isUndefined());
        ++cpairs;
    }
    CHECK(cpairs == 3);
    // constKeyValueBegin / constKeyValueEnd (mirror of oj::QJsonObject)
    auto ckvIt = ctable.constKeyValueBegin();
    CHECK(ckvIt == ctable.keyValueBegin());
    CHECK(ctable.constKeyValueEnd() == ctable.keyValueEnd());
    CHECK((*ckvIt).key == u"b"_s);
    // QTomlValueRef: writable reference alias used by the containers
    table.begin().value() = QTomlValue(u"b-set"_s);
    CHECK(table.value(u"b"_s).toString() == u"b-set"_s);
}

// oj::QJsonObject 6.9+ positional access (keyAt / valueAt / setValueAt /
// removeAt) and the Qt hidden-friend equality operators, including the
// cross-type Object/Array == Value comparisons.
static void testPositionalAndEquality()
{
    QTomlObject table;
    table.insert(u"first"_s, QTomlValue(1));
    table.insert(u"second"_s, QTomlValue(u"two"_s));
    table.insert(u"third"_s, QTomlValue(3.5));

    // keyAt / valueAt follow the insertion order
    CHECK(table.keyAt(0) == u"first"_s);
    CHECK(table.keyAt(2) == u"third"_s);
    CHECK(table.valueAt(0).toInteger() == 1);
    CHECK(table.valueAt(1).toString() == u"two"_s);

    // setValueAt replaces the value, keeping the key and the position
    table.setValueAt(1, QTomlValue(2));
    CHECK(table.keyAt(1) == u"second"_s);
    CHECK(table.valueAt(1).toInteger() == 2);
    const QStringList expectedKeys{u"first"_s, u"second"_s, u"third"_s};
    CHECK(table.keys() == expectedKeys);

    // removeAt removes by position (erase by index)
    table.removeAt(0);
    CHECK(table.size() == 2);
    CHECK(table.keyAt(0) == u"second"_s);
    CHECK(!table.contains(u"first"_s));
    table.removeAt(table.size() - 1);
    CHECK(table.size() == 1);
    CHECK(table.contains(u"second"_s));

    // equality: hidden friends, cross-type Object == Value
    QTomlObject obj;
    obj.insert(u"k"_s, QTomlValue(1));
    const QTomlValue vobj(obj);
    CHECK(obj == vobj);
    CHECK(vobj == obj);
    QTomlObject other;
    other.insert(u"k"_s, QTomlValue(2));
    CHECK(obj != QTomlValue(other));
    CHECK(QTomlValue(other) != obj);

    // equality: hidden friends, cross-type Array == Value
    QTomlArray arr;
    arr.append(QTomlValue(1));
    arr.append(QTomlValue(2));
    const QTomlValue varr(arr);
    CHECK(arr == varr);
    CHECK(varr == arr);
    arr.append(QTomlValue(3));
    CHECK(varr != arr);
    CHECK(arr != QTomlValue(QTomlArray()));

    // plain copy equality still works through the generated operators
    const QTomlObject copy = obj;
    CHECK(copy == obj);
    CHECK(!(copy != obj));
}

static QList<QTomlValue> ev(const QString& text, const QTomlValue& input)
{
    QString error;
    return QTomlFilter(text).evaluate(input, &error);
}

static void testFilter()
{
    const QTomlDocument document = parseOk(
            uR"(
name = "tq"
0 = "zero"
2024 = "year"
tags = ["web", "db"]

[server]
host = "localhost"
port = 8080

[[items]]
id = 1

[[items]]
id = 2
)"_s);
    const QTomlValue root(document.object());

    // Identity filters
    CHECK(ev(u""_s, root).size() == 1);
    CHECK(ev(u"."_s, root).size() == 1);
    CHECK(ev(u"."_s, root).first().isObject());
    // Simple keys and nesting
    CHECK(ev(u".name"_s, root).first().toString() == u"tq"_s);
    CHECK(ev(u".server.host"_s, root).first().toString() == u"localhost"_s);
    CHECK(ev(u".server.port"_s, root).first().toInteger() == 8080);
    // Array index and iteration
    CHECK(ev(u".tags[0]"_s, root).first().toString() == u"web"_s);
    CHECK(ev(u".tags[-1]"_s, root).first().toString() == u"db"_s);
    CHECK(ev(u".tags[]"_s, root).size() == 2);
    CHECK(ev(u".items[].id"_s, root).size() == 2);
    CHECK(ev(u".items[].id"_s, root).last().toInteger() == 2);
    // Strict jq: indexing a table (including the document root) with a
    // number is a runtime error
    CHECK(ev(u".[0]"_s, root).isEmpty());
    CHECK(ev(u".[1],.[3]"_s, root).isEmpty());
    // Quoted keys
    CHECK(ev(u".server.\"port\""_s, root).first().toInteger() == 8080);
    // Bare keys may be digits or start with '-' (valid TOML keys)
    CHECK(ev(u".0"_s, root).first().toString() == u"zero"_s);
    CHECK(ev(u".2024"_s, root).first().toString() == u"year"_s);
    CHECK(ev(u".\"0\""_s, root).first().toString() == u"zero"_s);
    // Missing keys produce null (jq semantics)
    CHECK(ev(u".nope"_s, root).size() == 1);
    CHECK(ev(u".nope"_s, root).first().isUndefined());
    CHECK(ev(u".nope.deeper"_s, root).first().isUndefined());
    CHECK(ev(u".tags[7]"_s, root).first().isUndefined());
    // Pipes and comma
    CHECK(ev(u".server | .host"_s, root).first().toString()
          == u"localhost"_s);
    CHECK(ev(u".name, .tags[0]"_s, root).size() == 2);
    CHECK(ev(u".name, .tags[0]"_s, root).last().toString() == u"web"_s);
    // Indexing a string or iterating it is a runtime error
    CHECK(ev(u".name[0]"_s, root).isEmpty());
    CHECK(ev(u".tags.name"_s, root).isEmpty());
    // Invalid filters
    CHECK(!QTomlFilter(u".tags[0"_s).isValid());
    CHECK(!QTomlFilter(u"..a"_s).isValid());
    CHECK(!QTomlFilter(u".a..b"_s).isValid());
    CHECK(!QTomlFilter(u".a x"_s).isValid());
    CHECK(!QTomlFilter(u".a[]x"_s).isValid());
    CHECK(!QTomlFilter(u".a,"_s).isValid());
    CHECK(!QTomlFilter(u"1 +"_s).isValid());
    CHECK(!QTomlFilter(u"if .a"_s).isValid());
}

static void testFilterLanguage()
{
    const QTomlDocument document = parseOk(
            uR"(
title = "hello"
count = 3
price = 2.5
active = true
words = ["beta", "alpha", "beta"]
nums = [5, 2, 8, 2]
people = [
    { name = "ada", age = 36 },
    { name = "bob", age = 25 },
]

[deep]
nested = { x = 42 }
)"_s);
    const QTomlValue root(document.object());

    // Literals
    CHECK(ev(u"1"_s, root).first().toInteger() == 1);
    CHECK(ev(u"1.5"_s, root).first().toDouble() == 1.5);
    CHECK(ev(u"\"txt\""_s, root).first().toString() == u"txt"_s);
    CHECK(ev(u"null"_s, root).first().isUndefined());
    CHECK(ev(u"true"_s, root).first().toBool());

    // Alternative, and/or, not
    CHECK(ev(u".nope // \"fallback\""_s, root).first().toString()
          == u"fallback"_s);
    CHECK(ev(u"false // 7"_s, root).first().toInteger() == 7);
    CHECK(ev(u"true and false"_s, root).first().toBool() == false);
    CHECK(ev(u"true or false"_s, root).first().toBool());
    CHECK(ev(u"false | not"_s, root).first().toBool());

    // Comparisons
    CHECK(ev(u".count == 3"_s, root).first().toBool());
    CHECK(ev(u".count != 3"_s, root).first().toBool() == false);
    CHECK(ev(u".count < 10"_s, root).first().toBool());
    CHECK(ev(u".count >= 3"_s, root).first().toBool());
    CHECK(ev(u".title == \"hello\""_s, root).first().toBool());

    // Arithmetic
    CHECK(ev(u".count + 2"_s, root).first().toInteger() == 5);
    CHECK(ev(u".count - 10"_s, root).first().toInteger() == -7);
    CHECK(ev(u".price * 2"_s, root).first().toDouble() == 5.0);
    CHECK(ev(u"7 / 2"_s, root).first().toDouble() == 3.5);
    CHECK(ev(u"7 % 2"_s, root).first().toInteger() == 1);
    CHECK(ev(u"-3 | fabs"_s, root).first().toInteger() == 3);
    CHECK(ev(u"\"foo\" + \"bar\""_s, root).first().toString() == u"foobar"_s);
    CHECK(ev(u"-\"ab\""_s, root).isEmpty());  // runtime error

    // Array and object construction
    CHECK(ev(u"[.count, .title]"_s, root).first().isArray());
    CHECK(ev(u"[.count, .title]"_s, root).first().toArray().size() == 2);
    CHECK(ev(u"{a: .count}"_s, root)
                  .first()
                  .toObject()
                  .value(u"a"_s)
                  .toInteger()
          == 3);
    CHECK(ev(u"{(.title): .count}"_s, root)
                  .first()
                  .toObject()
                  .value(u"hello"_s)
                  .toInteger()
          == 3);

    // if/then/elif/else/end
    CHECK(ev(u"if .count > 2 then \"big\" else \"small\" end"_s, root)
                  .first()
                  .toString()
          == u"big"_s);
    CHECK(ev(u"if .count > 9 then 1 elif .count > 2 then 2 else 3 end"_s,
             root)
                  .first()
                  .toInteger()
          == 2);
    CHECK(ev(u"if .nope then 1 else 2 end"_s, root).first().toInteger() == 2);

    // Optional operator: suppresses the runtime error, null stays null
    CHECK(ev(u".title[0]?"_s, root).isEmpty());  // error suppressed
    CHECK(ev(u".nope?"_s, root).first().isUndefined());
    CHECK(ev(u".nope[0]?"_s, root).first().isUndefined());

    // length, keys, type, has
    CHECK(ev(u".title | length"_s, root).first().toInteger() == 5);
    CHECK(ev(u".nums | length"_s, root).first().toInteger() == 4);
    CHECK(ev(u"keys"_s, root).first().toArray().first().toString()
          == u"active"_s);
    CHECK(ev(u".deep | keys"_s, root).first().toArray().size() == 1);
    CHECK(ev(u"type"_s, root).first().toString() == u"object"_s);
    CHECK(ev(u".count | type"_s, root).first().toString() == u"number"_s);
    CHECK(ev(u".deep | has(\"nested\")"_s, root).first().toBool());
    CHECK(ev(u".deep | has(\"nope\")"_s, root).first().toBool() == false);

    // add, any, all
    CHECK(ev(u".nums | add"_s, root).first().toInteger() == 17);
    CHECK(ev(u".words | any(. == \"alpha\")"_s, root).first().toBool());
    CHECK(ev(u".words | all(. == \"alpha\")"_s, root).first().toBool()
          == false);

    // first, last, reverse, flatten
    CHECK(ev(u".nums | first"_s, root).first().toInteger() == 5);
    CHECK(ev(u".nums | last"_s, root).first().toInteger() == 2);
    CHECK(ev(u".nums | reverse | first"_s, root).first().toInteger() == 2);
    CHECK(ev(u"[[1, 2], [3]] | flatten"_s, root).first().toArray().size()
          == 3);

    // sort, unique, min, max
    CHECK(ev(u".nums | sort | first"_s, root).first().toInteger() == 2);
    CHECK(ev(u".nums | unique | length"_s, root).first().toInteger() == 3);
    CHECK(ev(u".nums | min"_s, root).first().toInteger() == 2);
    CHECK(ev(u".nums | max"_s, root).first().toInteger() == 8);

    // sort_by, group_by, map, select
    CHECK(ev(u".people | sort_by(.age) | first | .name"_s, root)
                  .first()
                  .toString()
          == u"bob"_s);
    CHECK(ev(u".people | max_by(.age) | .name"_s, root).first().toString()
          == u"ada"_s);
    CHECK(ev(u".people | group_by(.age) | length"_s, root).first().toInteger()
          == 2);
    CHECK(ev(u".nums | map(. * 2) | add"_s, root).first().toInteger() == 34);
    CHECK(ev(u".count | select(. > 100)"_s, root).isEmpty());
    CHECK(ev(u".nums | map(select(. > 4)) | length"_s, root)
                  .first()
                  .toInteger()
          == 2);

    // strings
    CHECK(ev(u".words | join(\", \")"_s, root).first().toString()
          == u"beta, alpha, beta"_s);
    CHECK(ev(u"\"a,b,c\" | split(\",\") | length"_s, root).first().toInteger()
          == 3);
    CHECK(ev(u"\"report.txt\" | ltrimstr(\"report\")"_s, root)
                  .first()
                  .toString()
          == u".txt"_s);
    CHECK(ev(u"\"report.txt\" | rtrimstr(\".txt\")"_s, root)
                  .first()
                  .toString()
          == u"report"_s);
    CHECK(ev(u"\"abc\" | startswith(\"ab\")"_s, root).first().toBool());
    CHECK(ev(u"\"abc\" | endswith(\"bc\")"_s, root).first().toBool());
    CHECK(ev(u"\"AbC\" | ascii_downcase"_s, root).first().toString()
          == u"abc"_s);
    CHECK(ev(u"\"abc\" | test(\"^a\")"_s, root).first().toBool());
    CHECK(ev(u"\"ABC\" | test(\"abc\"; \"i\")"_s, root).first().toBool());

    // numbers and conversion
    CHECK(ev(u"3.7 | floor"_s, root).first().toInteger() == 3);
    CHECK(ev(u"3.2 | ceil"_s, root).first().toInteger() == 4);
    CHECK(ev(u"9 | sqrt"_s, root).first().toDouble() == 3.0);
    CHECK(ev(u"\"42\" | tonumber"_s, root).first().toInteger() == 42);
    CHECK(ev(u".count | tostring"_s, root).first().toString() == u"3"_s);
    CHECK(ev(u".count | tojson"_s, root).first().toString() == u"3"_s);

    // range and empty
    CHECK(ev(u"[range(3)]"_s, root).first().toArray().size() == 3);
    CHECK(ev(u"[range(2; 5)]"_s, root).first().toArray().size() == 3);
    CHECK(ev(u"[range(0; 10; 3)] | length"_s, root).first().toInteger() == 4);
    CHECK(ev(u".nope | empty"_s, root).isEmpty());

    // error raises a runtime error
    CHECK(ev(u".nope | error"_s, root).isEmpty());
    CHECK(ev(u"error(\"boom\")"_s, root).isEmpty());
}

static void testConvert()
{
    QString        error;
    oj::QJsonValue json;
    QTomlValue     back;

    // scalars TOML -> JSON (an integer keeps its Integer handle — our
    // QJsonValue extension — so the TOML type survives the round trip)
    CHECK(TomlJsonConvert::tomlToJson(QTomlValue(qint64(42)), &json, &error));
    CHECK(json.isInteger() && json.toInteger() == 42);
    CHECK(TomlJsonConvert::tomlToJson(QTomlValue(true), &json, &error));
    CHECK(json.isBool() && json.toBool());
    CHECK(TomlJsonConvert::tomlToJson(QTomlValue(u"txt"_s), &json, &error));
    CHECK(json.isString() && json.toString() == u"txt"_s);
    CHECK(TomlJsonConvert::tomlToJson(QTomlValue(2.5), &json, &error));
    CHECK(json.toDouble() == 2.5);

    // incompatible: dates, inf/nan, integers beyond double precision
    const QTomlValue date = QTomlValue::fromDate(QDate(2026, 11, 29));
    CHECK(!TomlJsonConvert::tomlToJson(date, &json, &error));
    CHECK(!error.isEmpty());
    CHECK(!TomlJsonConvert::tomlToJson(
            QTomlValue(std::numeric_limits<double>::infinity()), &json,
            &error));
    CHECK(!TomlJsonConvert::tomlToJson(QTomlValue(qint64(9007199254740993ll)),
                                       &json, &error));

    // scalars JSON -> TOML: a JSON double keeps its TOML float type
    // (only the JSON *syntax* told integer from float, and the tree
    // already carries it as a Double)
    CHECK(TomlJsonConvert::jsonToToml(oj::QJsonValue(3.0), &back, &error));
    CHECK(back.isDouble() && back.toDouble() == 3.0);
    CHECK(TomlJsonConvert::jsonToToml(oj::QJsonValue(3.5), &back, &error));
    CHECK(back.isDouble() && back.toDouble() == 3.5);
    CHECK(TomlJsonConvert::jsonToToml(oj::QJsonValue(u"txt"_s), &back,
                                      &error));
    CHECK(back.toString() == u"txt"_s);

    // incompatible: null (TOML has no null)
    CHECK(!TomlJsonConvert::jsonToToml(oj::QJsonValue(oj::QJsonValue::Null),
                                       &back, &error));
    CHECK(!error.isEmpty());

    // nested structures round trip TOML -> JSON -> TOML
    const QTomlDocument document = parseOk(
            uR"(
a = 1
b = "x"
c = [1.5, true, "s"]
neg = -7

[cfg]
deep = { k = 2, list = [1, 2, 3] }
)"_s);
    const QTomlValue root(document.object());
    CHECK(TomlJsonConvert::tomlToJson(root, &json, &error));
    CHECK(json.isObject() && json.toObject().size() == 5);
    CHECK(TomlJsonConvert::jsonToToml(json, &back, &error));
    CHECK(back == root);

    // JSON nested null fails with the path of the offending key
    oj::QJsonObject object;
    object.insert(u"ok"_s, oj::QJsonValue(1.0));
    object.insert(u"bad"_s, oj::QJsonValue(oj::QJsonValue::Null));
    CHECK(!TomlJsonConvert::jsonToToml(oj::QJsonValue(object), &back,
                                       &error));
    CHECK(error.contains(u"bad"_s));

    // --- direct engine-to-engine conversion (jsonToToml(document)) ---
    const oj::QJsonDocument jsonDocument = oj::QJsonDocument::fromJson(
            QByteArray("{\"a\": 1, \"b\": {\"c\": [true, 7]}, \"d\": 2.5}"));
    QTomlValue direct;
    CHECK(TomlJsonConvert::jsonToToml(jsonDocument, &direct, &error));
    QTomlValue viaTree;
    CHECK(TomlJsonConvert::jsonToToml(oj::QJsonValue(jsonDocument.object()),
                                      &viaTree, &error));
    CHECK(direct == viaTree);
    // written output matches the tree path byte for byte
    CHECK(QTomlWriter::writeBytes(direct.toObject())
          == QTomlWriter::writeBytes(viaTree.toObject()));
    // nested null reports the full path
    const oj::QJsonDocument withNull = oj::QJsonDocument::fromJson(
            QByteArray("{\"b\": {\"c\": [true, null]}}"));
    CHECK(!TomlJsonConvert::jsonToToml(withNull, &direct, &error));
    CHECK(error.contains(u"b.c[1]"_s));
    // a non-object root is rejected (a TOML document is a table)
    const oj::QJsonDocument arrayRoot
            = oj::QJsonDocument::fromJson(QByteArray("[1,2]"));
    CHECK(!TomlJsonConvert::jsonToToml(arrayRoot, &direct, &error));
    CHECK(error.contains(u"table"_s));

    // --- direct TOML -> JSON text: both layouts match the tree path ---
    QTomlValue sample;
    CHECK(TomlJsonConvert::jsonToToml(jsonDocument, &sample, &error));
    oj::QJsonValue sampleJson;
    CHECK(TomlJsonConvert::tomlToJson(sample, &sampleJson, &error));
    const oj::QJsonDocument sampleDoc(sampleJson.toObject());
    QByteArray              text;
    CHECK(TomlJsonConvert::tomlToJsonText(sample, &text, &error));
    // no trailing newline: the caller adds it (Qt adds one for Indented)
    CHECK(text + '\n' == sampleDoc.toJson(oj::QJsonDocument::Indented));
    CHECK(TomlJsonConvert::tomlToJsonText(sample, &text, &error, true));
    CHECK(text == sampleDoc.toJson(oj::QJsonDocument::Compact));
    CHECK(text == QByteArray("{\"a\":1,\"b\":{\"c\":[true,7]},\"d\":2.5}"));
    // same failure rules as the tree path: a date has no JSON equivalent
    const QTomlValue withDate = QTomlValue::fromDate(QDate(2026, 12, 3));
    CHECK(!TomlJsonConvert::tomlToJsonText(withDate, &text, &error));
    CHECK(!TomlJsonConvert::tomlToJsonText(withDate, &text, &error, true));
    CHECK(text.isEmpty());
}

static void testTomlPp()
{
    // Identity: formatting is semantically neutral (pp then re-parse gives
    // the same tree)
    const QString source
            = uR"(
# document comment

title = "demo"

[owner]
name = "Tom"   # trailing comment
enabled = true

[database]
ports = [ 8000, 8001, 8002 ]
temp = { cpu = 79.5, case = 72.0 }

[[products]]
name = "hammer"
)"_s;
    TomlPp::Options options;
    QString         out;
    QString         error;
    CHECK(TomlPp::format(source, options, &out, &error));

    const QTomlDocument first  = parseOk(source);
    const QTomlDocument second = parseOk(out);
    CHECK(first == second);

    // Layout: comments kept in order, blank lines collapsed, headers col 0
    CHECK(out.contains(u"# document comment"_s));
    CHECK(out.contains(u"# trailing comment"_s));
    CHECK(!out.contains(u"\n\n\n"_s));
    CHECK(!out.contains(u"  \n"_s));
    CHECK(out.contains(u"\n[owner]\n"_s));
    CHECK(out.contains(u"\n[[products]]\n"_s));
    // Arrays and inline tables follow the specification examples
    CHECK(out.contains(u"ports = [ 8000, 8001, 8002 ]"_s));
    CHECK(out.contains(u"temp = { cpu = 79.5, case = 72.0 }"_s));
    // No accidental indentation with the default options
    CHECK(out.contains(u"\nname = \"Tom\""_s));

    // Compact: no blank lines at all, still semantically identical
    TomlPp::Options compact;
    compact.compact = true;
    CHECK(TomlPp::format(source, compact, &out, &error));
    CHECK(!out.contains(u"\n\n"_s));
    CHECK(parseOk(out) == first);

    // --strip-comments removes every comment
    TomlPp::Options strip;
    strip.stripComments = true;
    CHECK(TomlPp::format(source, strip, &out, &error));
    CHECK(!out.contains(u'#'));
    CHECK(parseOk(out) == first);

    // Multi-line array: one element per line, comments preserved
    const QString arraySource
            = uR"(nums = [
    1,
    2, # middle
    3,
]
)"_s;
    CHECK(TomlPp::format(arraySource, options, &out, &error));
    CHECK(out.contains(u"nums = [\n  1,\n  2, # middle\n  3\n]\n"_s));
    CHECK(parseOk(out) == parseOk(arraySource));

    // Standalone comments inside a multi-line array
    const QString arrayComments
            = uR"(nums = [
    # before
    1, # after
    2,
]
)"_s;
    CHECK(TomlPp::format(arrayComments, options, &out, &error));
    CHECK(out.contains(u"# before"_s));
    CHECK(out.contains(u"# after"_s));
    CHECK(parseOk(out) == parseOk(arrayComments));

    // Single-line array stays single-line and keeps the spec spacing
    CHECK(TomlPp::format(u"n = [1, 2]\n"_s, options, &out, &error));
    CHECK(out == u"n = [ 1, 2 ]\n"_s);

    // Empty array and empty inline table
    CHECK(TomlPp::format(u"a = []\nb = {}\n"_s, options, &out, &error));
    CHECK(out == u"a = []\nb = {}\n"_s);

    // Multi-line strings become single-line basic strings
    const QString mlSource
            = uR"(text = """
hello
world"""
)"_s;
    CHECK(TomlPp::format(mlSource, options, &out, &error));
    CHECK(out == u"text = \"hello\\nworld\"\n"_s);
    CHECK(parseOk(out) == parseOk(mlSource));

    // Quoted and dotted keys are preserved
    const QString keysSource
            = uR"(
a.b = 1
"x y" = 2
[server]
"0" = true
)"_s;
    CHECK(TomlPp::format(keysSource, options, &out, &error));
    CHECK(out.contains(u"a.b = 1"_s));
    CHECK(out.contains(u"\"x y\" = 2"_s));
    // "0" is re-emitted bare: digits are valid bare key characters, and the
    // bare form is semantically identical
    CHECK(out.contains(u"[server]\n0 = true"_s));
    CHECK(parseOk(out) == parseOk(keysSource));

    // Bare keys stay bare
    CHECK(TomlPp::format(u"[a.b-c]\n0 = 1\n"_s, options, &out, &error));
    CHECK(out == u"[a.b-c]\n0 = 1\n"_s);

    // Array of tables: entries resolve to the right instance
    const QString aotSource
            = uR"(
[[fruits]]
name = "apple"

[fruits.physical]
color = "red"

[[fruits]]
name = "banana"

[fruits.physical]
color = "yellow"
)"_s;
    CHECK(TomlPp::format(aotSource, options, &out, &error));
    CHECK(parseOk(out) == parseOk(aotSource));
    CHECK(out.contains(u"color = \"red\""_s));
    CHECK(out.contains(u"color = \"yellow\""_s));

    // Indentation on request: keys indented, headers in column 0
    TomlPp::Options indented;
    indented.indent = 4;
    CHECK(TomlPp::format(source, indented, &out, &error));
    CHECK(out.contains(u"\n    name = \"Tom\""_s));
    CHECK(out.contains(u"\n[owner]\n"_s));
    CHECK(parseOk(out) == first);

    // Invalid TOML is rejected
    CHECK(!TomlPp::format(u"a =\n"_s, options, &out, &error));
    CHECK(!TomlPp::format(u"[unclosed\n"_s, options, &out, &error));

    // Blank lines before headers are ensured even when absent
    CHECK(TomlPp::format(u"a = 1\n[b]\nc = 2\n"_s, options, &out, &error));
    CHECK(out == u"a = 1\n\n[b]\nc = 2\n"_s);

    // Idempotence: formatting an already formatted document changes nothing
    QString twice;
    CHECK(TomlPp::format(out, options, &twice, &error));
    CHECK(twice == out);
}

static void testTomlValidate()
{
    const auto schema = [](const char* json)
    { return oj::QJsonDocument::fromJson(QByteArray(json)); };
    const auto validate
            = [](const QTomlDocument& doc, const oj::QJsonDocument& schemaDoc,
                 QList<TomlValidate::Error>* errors)
    { return TomlValidate::validate(doc, schemaDoc, errors); };

    // --- type (object, array, string, integer, number, boolean) ---
    const QTomlDocument doc = parseOk(
            uR"(name = "toto"
count = 3
ratio = 1.5
on = true
dates = ["2024-01-02", "1979-05-27T07:32:00Z"]
tags = ["a", "b"]
[server]
port = 8080
)"_s);
    CHECK(validate(doc, schema(R"({"type": "object"})"), nullptr));
    CHECK(validate(doc, schema(R"({"type": ["object", "array"]})"), nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"type": "array"})"), &errors));
        CHECK(errors.size() == 1 && errors.first().path.isEmpty());
    }
    // dates validate as strings
    CHECK(validate(
            doc,
            schema(
                    R"({"properties": {"dates": {"type": "array", "items":
               {"type": "string"}}}})"),
            nullptr));
    // integer vs number
    CHECK(validate(doc,
                   schema(
                           R"({"properties": {"count": {"type": "integer"},
               "ratio": {"type": "number"}}})"),
                   nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(R"({"properties": {"count": {"type": "string"}}})"),
                &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().path == u"count"_s);
        CHECK(errors.first().message.contains(u"string"_s));
    }

    // --- required / properties / additionalProperties ---
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"required": ["server", "missing"]})"),
                        &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().message.contains(u"missing"_s));
    }
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"additionalProperties": false})"),
                        &errors));
        CHECK(errors.size() == 7);  // every top-level key is unexpected
    }
    // a key listed in properties is exempt from additionalProperties:false
    CHECK(validate(doc, schema(R"({"properties": {"name": {}, "count": {},
               "ratio": {}, "on": {}, "dates": {}, "tags": {}, "server": {}},
               "additionalProperties": false})"),
                   nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"properties": {"count": {}},
               "additionalProperties": false})"),
                        &errors));
        CHECK(errors.size() == 6);  // every key but count is unexpected
        CHECK(errors.first().path == u"name"_s);
    }
    // nested path reporting
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc,
                        schema(
                                R"({"properties": {"server": {"properties":
                   {"port": {"type": "string"}}}}})"),
                        &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().path == u"server.port"_s);
    }

    // --- enum / const / pattern / bounds ---
    CHECK(validate(
            doc,
            schema(R"({"properties": {"name": {"enum": ["toto", "titi"]}}})"),
            nullptr));
    CHECK(validate(doc, schema(R"({"properties": {"count": {"const": 3}}})"),
                   nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc,
                        schema(R"({"properties": {"count": {"const": 4}}})"),
                        &errors));
        CHECK(errors.size() == 1);
    }
    CHECK(validate(doc,
                   schema(R"({"properties": {"name": {"pattern": "^t"}}})"),
                   nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(R"({"properties": {"name": {"pattern": "^[A-Z]"}}})"),
                &errors));
        CHECK(errors.size() == 1);
    }
    CHECK(validate(
            doc,
            schema(
                    R"({"properties": {"count": {"minimum": 1, "maximum": 10},
               "ratio": {"exclusiveMinimum": 1.0}}})"),
            nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc, schema(R"({"properties": {"count": {"minimum": 10}}})"),
                &errors));
        CHECK(errors.size() == 1);
    }

    // --- arrays: items, tuple, uniqueItems ---
    CHECK(validate(
            doc,
            schema(
                    R"({"properties": {"tags": {"items": {"type": "string"},
               "minItems": 1, "maxItems": 5, "uniqueItems": true}}})"),
            nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(
                        R"({"properties": {"tags": {"uniqueItems": false,
                   "items": {"type": "integer"}}}})"),
                &errors));
        CHECK(errors.size() == 2);  // tags[0] and tags[1]
        CHECK(errors.first().path == u"tags[0]"_s);
    }
    CHECK(validate(
            doc,
            schema(
                    R"({"properties": {"tags": {"items": [{"type": "string"},
               {"type": "string"}], "additionalItems": false}}})"),
            nullptr));

    // --- combinators + $ref/$defs ---
    CHECK(validate(
            doc,
            schema(
                    R"({"properties": {"count": {"anyOf": [{"type": "integer"},
               {"type": "string"}]}}})"),
            nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(
                        R"({"properties": {"count": {"anyOf": [{"type": "string"},
                   {"type": "boolean"}]}}})"),
                &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().message.contains(u"anyOf"_s));
    }
    CHECK(validate(
            doc,
            schema(
                    R"({"properties": {"count": {"oneOf": [{"type": "integer"},
               {"const": 4}]}}})"),
            nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(
                        R"({"properties": {"count": {"oneOf": [{"type": "integer"},
                   {"type": "number"}]}}})"),
                &errors));
        CHECK(errors.first().message.contains(u"exactly one"_s));
    }
    CHECK(validate(
            doc,
            schema(R"({"properties": {"name": {"not": {"type": "integer"}}}})"),
            nullptr));
    CHECK(validate(
            doc,
            schema(
                    R"({"$defs": {"port": {"type": "integer", "minimum": 1024}},
               "properties": {"server": {"properties":
               {"port": {"$ref": "#/$defs/port"}}}}})"),
            nullptr));
    {
        // a failing $ref target is reported through the reference
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(
                        R"({"$defs": {"port": {"type": "string"}}, "properties":
                   {"server": {"properties":
                   {"port": {"$ref": "#/$defs/port"}}}}})"),
                &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().path == u"server.port"_s);
    }
    {
        // circular $ref: schema error, empty path
        QList<TomlValidate::Error> errors;
        CHECK(!validate(
                doc,
                schema(R"({"$ref": "#/self", "properties": {"self": {}}})"),
                &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().path.isEmpty());
    }
    {
        // schema pointing at an unknown key: schema error
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"$ref": "#/nowhere"})"), &errors));
        CHECK(errors.size() == 1 && errors.first().path.isEmpty());
    }

    // NOTE: a boolean root schema cannot even be loaded through
    // oj::QJsonDocument (only object/array roots); boolean sub-schemas are
    // exercised through additionalItems:false above.

    // --- propertyNames / minProperties ---
    CHECK(validate(
            doc,
            schema(
                    R"({"propertyNames": {"type": "string", "pattern": "^[a-z]+$"},
               "minProperties": 1})"),
            nullptr));
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"minProperties": 100})"), &errors));
        CHECK(errors.size() == 1);
    }

    // --- a date value compared as a string (const/enum) ---
    const QTomlDocument dated = parseOk(u"when = 1979-05-27T07:32:00Z\n"_s);
    CHECK(validate(dated,
                   schema(
                           R"({"properties": {"when": {"const":
               "1979-05-27T07:32:00.000Z"}}})"),
                   nullptr));
    CHECK(validate(dated,
                   schema(R"({"properties": {"when": {"minLength": 10}}})"),
                   nullptr));

    // --- schemaFromToml: a schema written in TOML ---
    {
        const QTomlDocument tomlSchema = parseOk(
                uR"("$defs" = { thing = { type = "string" } }
properties = { name = { type = "string" }, tags = { items = { "$ref" = "#/$defs/thing" } } }
required = ["name"]
)"_s);
        oj::QJsonDocument converted;
        QString           error;
        CHECK(TomlValidate::schemaFromToml(tomlSchema, &converted, &error));
        CHECK(validate(doc, converted, nullptr));
        // the converted schema still rejects violations
        QList<TomlValidate::Error> errors;
        CHECK(!validate(dated, converted, &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().message.contains(u"missing"_s));
    }
    {
        // date/time values are rejected in a schema
        const QTomlDocument tomlSchema
                = parseOk(u"properties = { d = { const = 1979-05-27 } }\n"_s);
        oj::QJsonDocument converted;
        QString           error;
        CHECK(!TomlValidate::schemaFromToml(tomlSchema, &converted, &error));
        CHECK(error.contains(u"date"_s));
    }
    {
        // integers beyond the exact JSON double range are rejected
        const QTomlDocument tomlSchema
                = parseOk(u"maximum = 9007199254740993\n"_s);
        oj::QJsonDocument converted;
        QString           error;
        CHECK(!TomlValidate::schemaFromToml(tomlSchema, &converted, &error));
        CHECK(error.contains(u"2^53"_s));
    }
    {
        // booleans, arrays and floats pass through
        const QTomlDocument tomlSchema = parseOk(
                u"properties = { on = { const = true }, tags = { minItems = "
                u"1 }, ratio = { maximum = 2.5 } }\n"_s);
        oj::QJsonDocument converted;
        QString           error;
        CHECK(TomlValidate::schemaFromToml(tomlSchema, &converted, &error));
        CHECK(validate(doc, converted, nullptr));
    }

    // --- if / then / else (draft 7) ---
    {
        const QTomlDocument shape = parseOk(
                uR"(allOf = [ { if = { required = ["kind"], properties = { kind = { const = "rect" } } }, then = { required = ["w", "h"] }, else = { required = ["r"] } } ] )"_s);
        oj::QJsonDocument shapeSchema;
        QString           convError;
        CHECK(TomlValidate::schemaFromToml(shape, &shapeSchema, &convError));
        CHECK(validate(parseOk(u"kind = \"rect\"\nw = 2\nh = 3\n"_s),
                       shapeSchema, nullptr));
        CHECK(validate(parseOk(u"kind = \"circle\"\nr = 5\n"_s), shapeSchema,
                       nullptr));
        {
            QList<TomlValidate::Error> errors;
            CHECK(!validate(parseOk(u"kind = \"circle\"\n"_s), shapeSchema,
                            &errors));
            CHECK(errors.size() == 1);
            CHECK(errors.first().message.contains(u"missing"_s));
        }
        // then/else without if are ignored (the spec requires it)
        CHECK(validate(doc, schema(R"({"then": {"type": "array"}})"),
                       nullptr));
    }

    // --- unknown keywords are schema errors; annotations are accepted ---
    {
        QList<TomlValidate::Error> errors;
        CHECK(!validate(doc, schema(R"({"typ0": {"type": "string"},
                   "properties": {"name": {"type": "string"}}})"),
                        &errors));
        CHECK(errors.size() == 1);
        CHECK(errors.first().schema);
        CHECK(errors.first().message.contains(u"typ0"_s));
    }
    CHECK(validate(
            doc, schema(R"({"title": "T", "description": "D", "examples": [],
               "properties": {"name": {"type": "string",
               "examples": ["x"], "default": "?"}}})"),
            nullptr));
}

static void testTomlCheck()
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString validFile   = dir.path() + u"/valid.toml"_s;
    const QString invalidFile = dir.path() + u"/invalid.toml"_s;

    QFile valid(validFile);
    CHECK(valid.open(QIODevice::WriteOnly | QIODevice::Text));
    valid.write("# ok\na = 1\n[b]\nc = \"x\"\n");
    valid.close();

    QFile invalid(invalidFile);
    CHECK(invalid.open(QIODevice::WriteOnly | QIODevice::Text));
    invalid.write("a = 1\nb =\nc = 2\n");
    invalid.close();

    // A valid document succeeds silently
    TomlCheck::Report report;
    CHECK(TomlCheck::check({validFile}, &report) == TomlCheck::Status::Valid);
    CHECK(report.message.isEmpty());

    // An invalid document fails with a located report
    CHECK(TomlCheck::check({invalidFile}, &report)
          == TomlCheck::Status::Invalid);
    CHECK(report.file == invalidFile);
    CHECK(report.line == 2);
    CHECK(report.column >= 1);
    CHECK(!report.message.isEmpty());

    // Checking stops at the first invalid file, which is reported
    CHECK(TomlCheck::check({validFile, invalidFile, validFile}, &report)
          == TomlCheck::Status::Invalid);
    CHECK(report.file == invalidFile);

    // All-valid list succeeds
    CHECK(TomlCheck::check({validFile, validFile}, &report)
          == TomlCheck::Status::Valid);
    CHECK(report.message.isEmpty());

    // Unreadable input is an I/O error, not an invalid document
    CHECK(TomlCheck::check({dir.path() + u"/missing.toml"_s}, &report)
          == TomlCheck::Status::IoError);
    CHECK(report.message.startsWith(u"toml-check: cannot open"_s));
}

// toml-fmt = TomlPp::format with align (== and comments) and wrap (wide
// arrays re-emitted one element per line).
static void testTomlFmt()
{
    const QString source
            = uR"(
[table]
short = 1
longer_key = 22  # note
arr = [ "alpha", "beta", "gamma", "delta" ]
str = "une longue chaîne de plus de soixante-dix-huit caractères pour vérifier que toml-fmt ne coupe jamais les chaînes."

[other]
n = 42
)"_s;
    QString out;
    QString error;

    // Align: = on the longest key of the block, comments aligned on the
    // longest commented entry
    TomlPp::Options options;
    options.align = true;
    options.width = 80;
    CHECK(TomlPp::format(source, options, &out, &error));
    CHECK(out.contains(u"short      = 1\n"_s));
    CHECK(out.contains(u"longer_key = 22 # note\n"_s));
    // The array fits in 80 columns: stays on one line
    CHECK(out.contains(
            u"arr        = [ \"alpha\", \"beta\", \"gamma\", \"delta\" ]\n"_s));
    // An over-long string is folded into multi-line basic, broken at
    // spaces, keeping the space before the trailing '\'
    CHECK(out.contains(
            u"str        = \"\"\"une longue chaîne de plus de soixante-dix-huit caractères pour \\\n"_s));
    // Semantics preserved
    CHECK(parseOk(source) == parseOk(out));

    // Idempotence: fmt(fmt(x)) == fmt(x)
    QString again;
    CHECK(TomlPp::format(out, options, &again, &error));
    CHECK(again == out);

    // Wrap: array too wide → greedy padding, continuation aligned under
    // the first element, ] glued to the end
    TomlPp::Options narrow;
    narrow.align = true;
    narrow.width = 40;
    CHECK(TomlPp::format(source, narrow, &out, &error));
    CHECK(out.contains(
            u"arr        = [ \"alpha\", \"beta\", \"gamma\",\n"_s));
    CHECK(out.contains(u"               \"delta\" ]\n"_s));
    CHECK(parseOk(source) == parseOk(out));
    // Idempotence after wrap (the re-emitted multi-line array is rendered
    // canonically identical)
    CHECK(TomlPp::format(out, narrow, &again, &error));
    CHECK(again == out);

    // width = 0: no wrap
    TomlPp::Options noWrap;
    noWrap.align = true;
    noWrap.width = 0;
    CHECK(TomlPp::format(source, noWrap, &out, &error));
    CHECK(out.contains(
            u"arr        = [ \"alpha\", \"beta\", \"gamma\", \"delta\" ]\n"_s));

    // no-align: no padding, wrap kept (3 + 37 = 40 columns for
    // "arr = [ ... ]": wrap only below the width)
    TomlPp::Options plain;
    plain.align = false;
    plain.width = 30;
    CHECK(TomlPp::format(source, plain, &out, &error));
    CHECK(out.contains(u"short = 1\n"_s));
    CHECK(out.contains(u"longer_key = 22 # note\n"_s));
    CHECK(out.contains(u"arr = [ \"alpha\", \"beta\",\n"_s));
    CHECK(out.contains(u"\n        \"gamma\", \"delta\" ]\n"_s));
    TomlPp::Options plain40;
    plain40.align = false;
    plain40.width = 40;
    CHECK(TomlPp::format(source, plain40, &out, &error));
    CHECK(out.contains(
            u"arr = [ \"alpha\", \"beta\", \"gamma\", \"delta\" ]\n"_s));

    // compact: no align, no wrap, no blank lines
    TomlPp::Options compact;
    compact.compact = true;
    compact.width   = 10;
    CHECK(TomlPp::format(source, compact, &out, &error));
    CHECK(out.contains(
            u"arr = [ \"alpha\", \"beta\", \"gamma\", \"delta\" ]\n"_s));
    CHECK(!out.contains(u"short      "_s));

    // A multi-line array in the input is kept, comments included
    const QString multiSource
            = uR"(
[table]
nums = [
    1,  # un
    2,
]
)"_s;
    TomlPp::Options fmt;
    fmt.align = true;
    fmt.width = 80;
    CHECK(TomlPp::format(multiSource, fmt, &out, &error));
    CHECK(out.contains(u"nums = [\n"_s));
    CHECK(out.contains(u"  1, # un\n"_s));
    CHECK(out.contains(u"  2\n"_s));
    CHECK(parseOk(multiSource) == parseOk(out));
    CHECK(TomlPp::format(out, fmt, &again, &error));
    CHECK(again == out);

    // ------------------------------------------------------------------
    // Tidy transformations: -s (sort), -U (unfold), -F (fold),
    // -d/--utc (dates)
    // ------------------------------------------------------------------
    const QString tidySource
            = uR"(
b = 2
a = 1
c = { x = 1 } # inline

[t]
y = 2
x = 1

[no] # header comment
k = 1

[[aot]]
v = 1
)"_s;
    TomlPp::Options sort;
    sort.sortKeys = true;
    CHECK(TomlPp::format(tidySource, sort, &out, &error));
    // Sorted root, headers unmoved, trailing comment follows its entry
    CHECK(out.contains(u"a = 1\n"_s));
    CHECK(out.contains(u"b = 2\n"_s));
    CHECK(out.contains(u"c = { x = 1 } # inline\n"_s));
    CHECK(out.contains(u"\n[t]\n"_s));
    CHECK(out.contains(u"\nx = 1\n"_s));
    CHECK(out.indexOf(u"a = 1\n"_s) < out.indexOf(u"b = 2\n"_s));
    CHECK(out.indexOf(u"y = 2\n"_s) > out.indexOf(u"x = 1\n"_s));
    CHECK(parseOk(tidySource) == parseOk(out));
    CHECK(TomlPp::format(out, sort, &again, &error));
    CHECK(again == out);

    TomlPp::Options unfold;
    unfold.unfold = true;
    CHECK(TomlPp::format(tidySource, unfold, &out, &error));
    // The inline table becomes a header, its comment becomes the header
    // comment; other tables and [[aot]] unchanged
    CHECK(out.contains(u"[c] # inline\n"_s));
    CHECK(out.contains(u"x = 1\n"_s));
    CHECK(out.contains(u"\n[no] # header comment\n"_s));
    CHECK(out.contains(u"[[aot]]\n"_s));
    CHECK(parseOk(tidySource) == parseOk(out));
    CHECK(TomlPp::format(out, unfold, &again, &error));
    CHECK(again == out);

    // -F: folds [t] (no comment, no sub-table), keeps [no]
    // (header comment); [[aot]] is never folded
    TomlPp::Options fold;
    fold.fold = true;
    CHECK(TomlPp::format(tidySource, fold, &out, &error));
    CHECK(out.contains(u"c = { x = 1 } # inline\n"_s));
    CHECK(out.contains(u"t = { y = 2, x = 1 }\n"_s));
    CHECK(out.contains(u"\n[no] # header comment\n"_s));
    CHECK(out.contains(u"[[aot]]\n"_s));
    CHECK(parseOk(tidySource) == parseOk(out));
    CHECK(TomlPp::format(out, fold, &again, &error));
    CHECK(again == out);

    // -F: a table following a non-parent table cannot be folded (entries
    // would land in the wrong table)
    const QString wrongParent
            = uR"(
[a]
x = 1

[nope] # comment
y = 2

[b]
z = 3
)"_s;
    TomlPp::Options fold2;
    fold2.fold = true;
    CHECK(TomlPp::format(wrongParent, fold2, &out, &error));
    // [a] comes first: root context → folded (the context stays the
    // root). [nope] has a comment → keeps its header AND becomes the
    // context: [b] (root parent ≠ [nope]) cannot be folded.
    CHECK(out.contains(u"a = { x = 1 }\n"_s));
    CHECK(out.contains(u"\n[nope] # comment\n"_s));
    CHECK(out.contains(u"\n[b]\n"_s));
    CHECK(parseOk(wrongParent) == parseOk(out));

    // -d: purely textual normalization (uppercase T/Z), value unchanged;
    // --utc: textual shift, fractions kept
    const QString dateSource
            = uR"(
o1 = 1979-05-27 07:32:00.999999-07:00
o2 = 1979-05-27T00:32:00z
loc = 1979-05-27T07:32:00
)"_s;
    TomlPp::Options norm;
    norm.normalizeDates = true;
    CHECK(TomlPp::format(dateSource, norm, &out, &error));
    CHECK(out.contains(u"o1 = 1979-05-27T07:32:00.999999-07:00\n"_s)
          || out.contains(u"o1 = 1979-05-27T07:32:00.999-07:00\n"_s));
    CHECK(out.contains(u"o2 = 1979-05-27T00:32:00.000Z\n"_s));
    CHECK(out.contains(u"loc = 1979-05-27T07:32:00.000\n"_s));

    TomlPp::Options utc;
    utc.utc = true;
    CHECK(TomlPp::format(dateSource, utc, &out, &error));
    // 07:32:00-07:00 → 14:32:00Z; the local one stays local
    CHECK(out.contains(u"o1 = 1979-05-27T14:32:00.999Z\n"_s)
          || out.contains(u"o1 = 1979-05-27T14:32:00.999999Z\n"_s));
    CHECK(out.contains(u"loc = 1979-05-27T07:32:00.000\n"_s));
    // --utc changes the reference instants: no input/output semantic
    // comparison here (intended)
}

// Regressions found by the December 2026 audit (Obsidian QToml/Audit).
static void testAuditFixes()
{
    // PAR-02: a key path is capped like value nesting
    QString header = u"[a"_s;
    for(int i = 0; i < 1000; ++i)
        header += u".a"_s;
    header += u"]\n"_s;
    CHECK(parseError(header).error == QTomlParseError::DeepNesting);
    // PAR-03: the extra quotes of a literal string are its own quote
    CHECK(parseOk(u"a = '''x\r\ny''''\n"_s).object().value(u"a").toString()
          == u"x\ny'"_s);
    // PAR-08: 63-digit binary literals, zero-padded prefixed integers
    CHECK(parseOk(u"a = 0b"_s + QString(63, u'1') + u"\n"_s)
                  .object()
                  .value(u"a")
                  .toInteger()
          == std::numeric_limits<qint64>::max());
    CHECK(parseOk(u"a = 0x000000000000000000000000000000000001\n"_s)
                  .object()
                  .value(u"a")
                  .toInteger()
          == 1);
    // PAR-09: \x escapes cover U+0080..U+009F
    CHECK(parseOk(u"a = \"\\x85\"\n"_s).object().value(u"a").toString()
          == QString(QChar(0x85)));
    // PAR-10: a duplicate key is reported at the key
    CHECK(parseError(u"a = 1\nb = 2\na = 3\n"_s).offset == 12);
    // PAR-06 / PAR-13: floats keep their type and sign
    CHECK(QTomlValue(-0.0).toToml() == u"-0.0"_s);
    CHECK(QTomlValue(1e20).toToml() == u"1e+20"_s);
    CHECK(QTomlValue(100.0).toToml() == u"100.0"_s);
    // COR-09: Undefined members and elements are absent from the output
    QTomlObject table;
    table.insert(u"keep", QTomlValue(1));
    table.insert(u"gone", QTomlValue());
    QTomlArray array
            = parseOk(u"a = [1, 2]\n"_s).object().value(u"a").toArray();
    array.insert(1, QTomlValue());
    table.insert(u"arr", array);
    CHECK(QTomlDocument(table).toToml() == u"keep = 1\narr = [1, 2]\n"_s);
    // COR-08 / COR-11: a += a terminates, out-of-range reads are Undefined
    QTomlArray twice = array;
    twice += twice;
    CHECK(twice.size() == 6);
    CHECK(array.at(99).isUndefined());
    // COR-07: milliseconds and offsets count in date equality
    CHECK(!(QTomlValue::fromToml(u"1979-05-27T07:32:00Z")
            == QTomlValue::fromToml(u"1979-05-27T07:32:00.999+05:00")));
    // COR-14: a named zone keeps its offset, an invalid date is Undefined
    const QDateTime paris(QDate(2024, 6, 1), QTime(12, 0),
                          QTimeZone("Europe/Paris"));
    CHECK(QTomlValue::fromOffsetDateTime(paris).rawText()
          == u"2024-06-01T12:00:00.000+02:00"_s);
    CHECK(QTomlValue::fromDate(QDate()).isUndefined());
    // API-04 / API-07: narrow literals are strings, raw() never injects
    CHECK(QTomlValue("abc").isString());
    CHECK(QTomlValue::raw(QTomlValue::Integer, u"1"_s).isUndefined());
    CHECK(QTomlValue::raw(QTomlValue::LocalDate, u"2024-01-01\n[x]"_s)
                  .isUndefined());
    // API-05 / API-06: a temporary range and reverse iteration stay valid
    int keys = 0;
    for(auto [key, value]:
        parseOk(u"a = 1\nb = 2\n"_s).object().asKeyValueRange())
        keys += int(key.size());
    CHECK(keys == 2);
    const QTomlArray three
            = parseOk(u"a = [1, 2, 3]\n"_s).object().value(u"a").toArray();
    CHECK((*std::make_reverse_iterator(three.cend())).toInteger() == 3);
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    testScalars();
    testNumbersInvalid();
    testStrings();
    testDatesTimes();
    testArrays();
    testInlineTables();
    testTables();
    testArraysOfTables();
    testDottedKeys();
    testStructureErrors();
    testExampleFile();
    testUtf8();
    testVariant();
    testNullAndEmpty();
    testApiParity();
    testPositionalAndEquality();
    testFilter();
    testFilterLanguage();
    testConvert();
    testTomlPp();
    testTomlFmt();
    testTomlCheck();
    testTomlValidate();
    testAuditFixes();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
