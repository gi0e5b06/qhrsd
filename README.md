# qhrsd

JSON and TOML 1.1 for Qt 6, in the spirit of QJsonDocument/QJsonValue:
two value-tree families (a drop-in mirror of Qt's QJson*, and the same
API applied to TOML), one static library, and a family of command-line
tools built on top. Qt only, no other dependency.

## Contents

    qhrsd/
    ├── includes/        *Public API*
    │   ├── qtomldocument.h    QTomlDocument: fromToml, fromUtf8, toUtf8,
    │   │                      toVariant/fromVariant
    │   ├── qtomlvalue.h       QTomlValue: typed variant (mirror of QJsonValue)
    │   ├── qtomlobject.h      QTomlObject: insertion-ordered table (mirror of
    │   │                      QJsonObject)
    │   ├── qtomlarray.h       QTomlArray: array (mirror of QJsonArray)
    │   ├── qtomlparseerror.h  QTomlParseError: code + offset (line/column)
    │   ├── qtomlglobal.h
    │   └── qjson*.h           JSON family (QJsonDocument/QJsonValue/QJsonArray/
    │                          QJsonObject/QJsonParseError/QJsonGlobal), same
    │                          header names as Qt's, namespace osange::json
    ├── src/             *Implementation*
    │   ├── core/        Shared engine (parser, writer, strict UTF-8 decoding)
    │   ├── toml/        TOML parser/writer
    │   └── json/        JSON parser/writer
    ├── tools/           The executables, and their shared parts (convert/,
    │                    tomlpp/)
    ├── tests/           tst_qtoml and tst_qjson: unit test suites
    └── data/            example.toml

## Building

    cmake -S qhrsd -B build
    cmake --build build

## Installing

    cmake --install build --prefix /usr/local

installs one static library, `libqhrsd.a` (engine + TOML + JSON
families), the public headers (flat in `include/`) and the utilities
under two CMake components: `Development` (library, headers and the
export `lib/cmake/qhrsd/qhrsdTargets.cmake`) and `Tools` (`toml2json`,
`json2toml`, `toml-pp`, `toml-fmt`, `toml-check`, `toml-validate`).
Select one with `--component Development` / `--component Tools`. Because
the headers mirror the Qt names (`qjsondocument.h`, …), put this
project's include directory **before** Qt's on the compiler command
line (plain `-I` before the QtCore include path) so the
`osange::json`/`osange::toml` headers win.

## The library

- JSON family (`osange::json`): drop-in mirror of Qt's
  `QJsonDocument`/`QJsonValue`/`QJsonArray`/`QJsonObject` — same API and
  header names, defaults byte-identical to Qt's `toJson()`. Unlike Qt,
  integral values are kept loss-free (64-bit round trips); parse errors
  use Qt's enum codes and messages, with offsets in bytes (Qt counts
  UTF-16 units). No `QJsonValueConstRef` (documented divergence).
- Reading: `QTomlDocument::fromToml(QString)` or `fromUtf8(QByteArray)`
  (strict UTF-8 decoding, single leading BOM; any invalid document
  returns a `QTomlParseError` with offset).
- Writing: `QTomlDocument::toToml()` / `toUtf8()`; `QTomlWriter::writeValue`
  for a standalone value.
- Output options on the JSON side:
  `toJson(format = Indented, indentWidth = 4, sortKeys = true)` (same
  signature on `QJsonValue`/`QJsonArray`/`QJsonObject`/`QJsonDocument`).
  The defaults reproduce Qt's `QJsonDocument::toJson` byte for byte;
  `sortKeys = false` keeps the object's insertion order. The TOML side
  has `sortKeys` only (`toToml(format, sortKeys = false)`): it sorts the
  entries of every table, sub-table headers keeping the document order
  (the `-s` semantics of toml-fmt); `format` stays ignored there.
- API mirroring QJson* exactly: `value()`, `operator[]` (including
  `QTomlDocument::operator[]`), `insert`, `take`, `find`/`constFind`,
  `keys()`, `count()/size()/length()`, iterators, `keyValueBegin()`,
  `asKeyValueRange()`, `setObject/setArray`, `toStringView()`,
  `push_back/pop_back`… Tables keep the document's insertion order.
  The only intended divergences come from TOML itself: no `null`
  (`isUndefined()`, `isNull()` deleted), Integer/Float split
  (`isInteger()`/`isDouble()`), date/time types, root always a table.
- `toVariant()/fromVariant()` on QTomlValue, QTomlObject and QTomlDocument
  (mirror of QJsonValue): dates → QDate/QTime/QDateTime, tables → QVariantMap
  (sorted keys), arrays → QVariantList.
- Dates/times keep their original text (`rawText()`): no precision loss,
  no implicit timezone conversion.

## The tools

| Tool         | Role |
|--------------|------|
| `toml-check` | Validates without producing output |
| `toml-pp`    | Canonical pretty-printer, comments and layout preserved |
| `toml-fmt`   | `toml-pp` + alignment of `=`, wrapping of arrays and strings (width 80 by default) |
| `toml2json`  | TOML → JSON, all or nothing |
| `json2toml`  | JSON → TOML, all or nothing |
| `toml-validate` | Validates documents against a JSON Schema (draft 7 core subset) |

Input: file argument, `-` or stdin; output stdout or `-o/--output`.
`toml-pp`/`toml-fmt` also accept `-i/--in-place` (rewrites the input file,
only if it is valid) and `-I/--indent=<n>`.

Transformation options (`toml-pp` and `toml-fmt`), all idempotent:

| Option | Effect |
|--------|--------|
| `-d`, `--normalize-dates` | Uppercase `T`/`Z` (plain text, values unchanged) |
| `--utc` | Shifts offset date-times to UTC at the text level (fractions preserved) |
| `-s`, `--sort-keys` | Sorts the entries of each table, headers unmoved |
| `-U`, `--unfold` | De-inlines inline tables into `[table]` headers |
| `-F`, `--fold` | Folds simple headers into inline tables (never `[[aot]]`) |

`-U` and `-F` are mutually exclusive.

### Exit codes

| Code | Meaning |
|------|---------|
| 0    | OK |
| 1    | `toml-check`: invalid input |
| 2    | I/O error (file not found…) |
| 3    | Usage error / filter compilation error |
| 5    | Syntax error in the TOML/JSON input |
| 6    | Converters: input not translatable (nothing is written) |

`toml-validate` validates every input file (or stdin with `-`/no argument).
With `-S/--schema <file>` the given schema (JSON or TOML) is used; without
`-S`, each document's `$schema` is resolved to a local file — a plain path,
or a URI transformed into a file name (`https://json-schema.org/draft-07/schema`
→ `json-schema_org_draft-07_schema` + optional `.json`/`.toml`/`.schema.*`
suffix), searched in the document's directory, the current directory and
any `-D/--schema-directory <dir>` (repeatable). No network: an unresolvable `$schema`
is an error (rc 3), so is a document without any `$schema`. It exits with 1
when a document violates the schema, 3 when the schema itself is invalid.
The schema is plain JSON (draft 7 core subset plus `prefixItems` and
`if`/`then`/`else`). A TOML-encoded schema is also accepted (tables, arrays,
strings, booleans and finite numbers only —
date/time values and integers beyond the exact double range are rejected).
The format is detected by trying JSON first, then TOML: the two grammars
are disjoint, so a strict parser never accepts both. TOML date/time values
in the documents are validated as strings (taplo convention).
Unknown schema keywords are a schema error (rc 3) — a misspelled keyword
must not silently weaken the validation; the standard annotation keywords
(`title`, `description`, `examples`, `format`, ...) carry no constraint and
are accepted.

## Tests and compliance

    ctest --test-dir build

The parser is 100% compliant with the toml-test 1.1.0 suite (218 valid
accepted, 502 invalid rejected).

Position errors are printed uniformly by every tool as
`file:line:column: message [tool]`
(`-` names standard input)
Errors without a position (usage, I/O, conversion) keep the
`tool: message` form.

___
https://lab.osange.com/qhrsd/index-en.html