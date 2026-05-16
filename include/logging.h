#pragma once

#include <iostream>
#include <string>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <memory>

namespace mempool {

enum class LogLevel {
    DEBUG = 0,
    INFO = 1,
    WARN = 2,
    ERROR = 3
};

/**
 * Simple logger for the mempool system.
 */
class Logger {
public:
    static Logger& instance();

    void set_level(LogLevel level);
    void enable_timestamps(bool enabled);

    void debug(const std::string& message);
    void info(const std::string& message);
    void warn(const std::string& message);
    void error(const std::string& message);

    template <typename... Args>
    void debug_fmt(const std::string& fmt, Args... args) {
        if (current_level <= LogLevel::DEBUG) {
            log(LogLevel::DEBUG, format(fmt, args...));
        }
    }

    template <typename... Args>
    void info_fmt(const std::string& fmt, Args... args) {
        if (current_level <= LogLevel::INFO) {
            log(LogLevel::INFO, format(fmt, args...));
        }
    }

    template <typename... Args>
    void warn_fmt(const std::string& fmt, Args... args) {
        if (current_level <= LogLevel::WARN) {
            log(LogLevel::WARN, format(fmt, args...));
        }
    }

    template <typename... Args>
    void error_fmt(const std::string& fmt, Args... args) {
        if (current_level <= LogLevel::ERROR) {
            log(LogLevel::ERROR, format(fmt, args...));
        }
    }

private:
    Logger();

    LogLevel current_level = LogLevel::INFO;
    bool show_timestamps = true;

    std::string get_timestamp() const;
    std::string level_to_string(LogLevel level) const;

    void log(LogLevel level, const std::string& message);

    template<typename T>
    static std::string to_string_helper(const T& value) {
        std::ostringstream ss;
        ss << value;
        return ss.str();
    }

    template <typename T, typename... Args>
    static std::string format(const std::string& fmt, const T& first, Args... args) {
        size_t pos = fmt.find("{}");
        if (pos == std::string::npos) {
            return fmt;
        }
        return fmt.substr(0, pos) + to_string_helper(first) +
               format(fmt.substr(pos + 2), args...);
    }

    static std::string format(const std::string& fmt) {
        return fmt;
    }
};

}  // namespace mempool
