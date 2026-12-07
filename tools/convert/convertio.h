// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef CONVERTIO_H
#define CONVERTIO_H

#include <QtCore/qbytearray.h>
#include <QtCore/qcommandlineparser.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

// Shared input/output plumbing for the converter tools: the input comes from
// -i/--input, else the first positional argument, else standard input; the
// output goes to -o/--output, else standard output.
class ConvertIo
{
  public:
    ConvertIo(const QCommandLineParser& cli, const QStringList& positional);

    static void addOptions(QCommandLineParser* cli);

    // Reads raw bytes; strict UTF-8 decoding is done by the caller via
    // osange::toml::QTomlDocument::fromUtf8.
    bool readInput(QByteArray* out, QString* error) const;
    bool writeOutput(const QByteArray& data, QString* error) const;

    // The resolved input path: -i/--input, else the first positional
    // argument, else "-". Used for error reporting.
    QString inputPath() const;

  private:
    const QCommandLineParser& m_cli;
    // by value: positionalArguments() returns a temporary, a reference
    // member would dangle
    const QStringList m_positional;
};

#endif  // CONVERTIO_H
