#include "../include/logging.h"
#include <iostream>

namespace mempool {

Logger::Logger() = default;

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::set_level(LogLevel level) {
    current_level = level;
}

void Logger::enable_timestamps(bool enabled) {
    show_timestamps = enabled;
}

void Logger::debug(const std::string& message) {
    if (current_level <= LogLevel::DEBUG) {
        log(LogLevel::DEBUG, message);
    }
}

void Logger::info(const std::string& message) {
    if (current_level <= LogLevel::INFO) {
        log(LogLevel::INFO, message);
    }
}

void Logger::warn(const std::string& message) {
    if (current_level <= LogLevel::WARN) {
        log(LogLevel::WARN, message);
    }
}

void Logger::error(const std::string& message) {
    if (current_level <= LogLevel::ERROR) {
        log(LogLevel::ERROR, message);
    }
}

void Logger::log(LogLevel level, const std::string& message) {
    std::string output;
    if (show_timestamps) {
        output += "[" + get_timestamp() + "] ";
    }
    output += "[" + level_to_string(level) + "] " + message;
    std::cout << output << std::endl;
}

std::string Logger::get_timestamp() const {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    std::ostringstream ss;
    ss << std::put_time(std::localtime(&time_t), "%H:%M:%S");
    return ss.str();
}

std::string Logger::level_to_string(LogLevel level) const {
    switch (level) {
        case LogLevel::DEBUG: return "DBG";
        case LogLevel::INFO: return "INF";
        case LogLevel::WARN: return "WRN";
        case LogLevel::ERROR: return "ERR";
        default: return "???";
    }
}

}  // namespace mempool
