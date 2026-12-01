#ifndef TEXASSOLVER_PROCESSSTATS_H
#define TEXASSOLVER_PROCESSSTATS_H

// Small helpers for progress logs: peak memory of this process and
// human-readable formatting of sizes, durations and iteration rates.

#include <QString>

#if defined(_WIN32)
// Defined in src/runtime/processstats_win.cpp so that <windows.h> stays out of headers.
long long processPeakMemoryBytes();
#else
#include <sys/resource.h>

// Peak resident memory of this process in bytes, or -1 if unavailable.
inline long long processPeakMemoryBytes() {
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0) return -1;
#if defined(__APPLE__)
    return static_cast<long long>(usage.ru_maxrss);           // bytes on macOS
#else
    return static_cast<long long>(usage.ru_maxrss) * 1024LL;  // KiB on Linux and BSD
#endif
}
#endif

// "512 MB" or "1.25 GB" (1024-based, like the memory estimate dialog).
inline QString formatMemorySize(long long bytes) {
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb < 1024.0) return QString::number(mb, 'f', 0) + " MB";
    return QString::number(mb / 1024.0, 'f', 2) + " GB";
}

// "h:mm:ss"
inline QString formatElapsedTime(double seconds) {
    long long total = static_cast<long long>(seconds + 0.5);
    if (total < 0) total = 0;
    return QString("%1:%2:%3")
            .arg(total / 3600)
            .arg((total / 60) % 60, 2, 10, QChar('0'))
            .arg(total % 60, 2, 10, QChar('0'));
}

// Iterations per second with precision suited to its magnitude.
inline QString formatIterationRate(double rate) {
    return QString::number(rate, 'f', rate >= 100 ? 0 : (rate >= 10 ? 1 : 2));
}

#endif // TEXASSOLVER_PROCESSSTATS_H
