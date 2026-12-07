// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QJSONGLOBAL_H
#define QJSONGLOBAL_H

#include <QtCore/qglobal.h>

#if defined(QJSON_LIBRARY)
#define Q_JSON_EXPORT Q_DECL_EXPORT
#else
#define Q_JSON_EXPORT Q_DECL_IMPORT
#endif

#endif  // QJSONGLOBAL_H
