// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

// Temporary parse statistics, shared by the parser and the containers.
// The counters cost one increment per event; they are printed only when
// the QHRSD_STATS environment variable is set (end of QTomlParser parse).
#ifndef QHRSDPARSESTATS_P_H
#define QHRSDPARSESTATS_P_H

#include <QtGlobal>

#include <atomic>

namespace QTomlParseStats
{

// Atomic: several threads may parse distinct documents concurrently
// (the QJson*/QToml* handles are reentrant), so even these diagnostic
// counters must not race. Relaxed ordering: they are printed only at
// the end of a parse, never used for synchronization.
inline std::atomic<quint64> containers{
        0};  // QTomlContainer instances created
inline std::atomic<quint64> elements{
        0};  // Element slots appended (keys + values)
inline std::atomic<quint64> children{0};  // child containers registered
inline std::atomic<quint64> bytes{0};     // bytes appended to byteData
inline std::atomic<quint64> hashInserts{
        0};  // wide-table parse metadata QHash builds
inline std::atomic<quint64> keyHits{
        0};  // key interning hits (shared instance)
inline std::atomic<quint64> keyMisses{
        0};  // key interning misses (new instance)

}  // namespace QTomlParseStats

#endif  // QHRSDPARSESTATS_P_H
