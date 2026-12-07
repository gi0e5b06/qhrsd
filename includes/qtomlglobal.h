// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLGLOBAL_H
#define QTOMLGLOBAL_H

#include <QtCore/qglobal.h>

#if defined(QTOML_LIBRARY)
#define Q_TOML_EXPORT Q_DECL_EXPORT
#else
#define Q_TOML_EXPORT Q_DECL_IMPORT
#endif

#endif  // QTOMLGLOBAL_H
