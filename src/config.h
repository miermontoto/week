#pragma once

#include <string>

namespace week {

constexpr const char* APP_ID = "dev.mier.Week";
constexpr const char* APP_NAME = "Week";
constexpr int DEFAULT_FPS = 30;
constexpr int DEFAULT_GIF_FPS = 15;
constexpr int TIMER_INTERVAL_MS = 100;
constexpr int EOS_TIMEOUT_MS = 3000;

enum class OutputFormat { GIF, MP4, WEBM };

inline const char* format_extension(OutputFormat fmt) {
    switch (fmt) {
        case OutputFormat::GIF:  return ".gif";
        case OutputFormat::MP4:  return ".mp4";
        case OutputFormat::WEBM: return ".webm";
    }
    return "";
}

inline const char* format_label(OutputFormat fmt) {
    switch (fmt) {
        case OutputFormat::GIF:  return "GIF";
        case OutputFormat::MP4:  return "MP4";
        case OutputFormat::WEBM: return "WebM";
    }
    return "";
}

enum class AppState {
    IDLE,
    PORTAL_SELECTING,
    RECORDING,
    STOPPING,
    CONVERTING,
    DONE
};

} // namespace week
