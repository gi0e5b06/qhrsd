// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef TOMLPP_H
#define TOMLPP_H

#include <QtCore/qstring.h>

// Comment- and layout-preserving TOML pretty printer. Re-emits a document
// with canonical values (osange::toml::QTomlWriter), single spaces around
// '=', collapsed blank line runs and the original table modes ([] headers vs
// {} inline). Comments are kept unless stripComments is set. Strings are
// canonicalized to the single-line basic form only when it fits the width;
// otherwise the source form is kept: literal strings verbatim (a literal has
// no escapes, folding it would change the value), basic strings folded into a
// multi-line basic string cut at spaces with '\' end-of-line continuations
// (the space stays before the '\', the value is preserved).
class TomlPp
{
  public:
    struct Options
    {
        int  indent        = 0;  // spaces per nesting level (0: no indent)
        bool compact       = false;  // no indent, no blank lines
        bool stripComments = false;
        // toml-fmt extensions: align '=' and trailing comments within
        // consecutive-entry runs, and re-emit single-line arrays wider
        // than <width> columns one element per line (0: never wrap).
        bool align = false;
        int  width = 0;
        // Tidy transforms (opt-in, idempotent, value preserving):
        // -d normalizes the spelling of date/time values (already done by
        // the parser, so this is effectively a no-op that documents intent),
        // --utc shifts offset date-times to UTC (local ones are untouched;
        // fractions are kept: no QDateTime round trip),
        // -s sorts the entries of each table (headers keep their order),
        // -U de-inlines inline tables into [table] headers,
        // -F folds simple [table] headers into inline tables (no comments,
        // no sub-tables, fits the width). -U and -F are exclusive.
        bool sortKeys       = false;
        bool normalizeDates = false;
        bool utc            = false;
        bool unfold         = false;
        bool fold           = false;
    };

    // Formats text; returns false with *error on invalid TOML or an
    // internal layout mismatch.
    static bool format(const QString& text,
                       const Options& options,
                       QString*       out,
                       QString*       error);
};

#endif  // TOMLPP_H
