#pragma once

#include <cstdio>
#include <cstdarg>
#include <chrono>
#include <iostream>
#include <string>

namespace ra2r {

enum class LogLevel { Info, Warn, Error, Debug };

inline void LogMsg(LogLevel level, const char* fmt, ...) {
    const char* tag = "[INFO]";
    FILE* out = stdout;
    switch (level) {
        case LogLevel::Info:  tag = "[INFO] "; out = stdout; break;
        case LogLevel::Warn:  tag = "[WARN] "; out = stderr; break;
        case LogLevel::Error: tag = "[ERROR]"; out = stderr; break;
        case LogLevel::Debug: tag = "[DEBUG]"; out = stdout; break;
    }
    fprintf(out, "%s ", tag);
    va_list args;
    va_start(args, fmt);
    vfprintf(out, fmt, args);
    va_end(args);
    fprintf(out, "\n");
    fflush(out);
}

#define RA2R_INFO(...)  ::ra2r::LogMsg(::ra2r::LogLevel::Info,  __VA_ARGS__)
#define RA2R_WARN(...)  ::ra2r::LogMsg(::ra2r::LogLevel::Warn,  __VA_ARGS__)
#define RA2R_ERROR(...) ::ra2r::LogMsg(::ra2r::LogLevel::Error, __VA_ARGS__)

} // namespace ra2r
