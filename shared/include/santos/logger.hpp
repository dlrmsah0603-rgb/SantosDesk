#pragma once

#include <windows.h>
#include <shlobj.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>

namespace santos {

enum class LogLevel : uint8_t {
    Debug = 0,
    Info,
    Warn,
    Error
};

class Logger {
public:
    using Callback = std::function<void(LogLevel, const std::string&)>;

    static Logger& Instance() {
        static Logger inst;
        return inst;
    }

    void InitializeFileLog(const std::string& tag = "santosdesk") {
        std::lock_guard<std::mutex> lock(mutex_);
        if (fileStream_.is_open()) return;

        PWSTR localAppData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
            std::filesystem::path dir = std::filesystem::path(localAppData) / L"SantosDesk";
            CoTaskMemFree(localAppData);
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            auto logPath = dir / (tag + ".log");
            fileStream_.open(logPath, std::ios::out | std::ios::app);
        }
    }

    void SetCallback(Callback cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        callback_ = std::move(cb);
    }

    void Log(LogLevel level, const char* fmt, ...) {
        char msgBuf[2048];
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
        va_end(args);

        const auto now = std::chrono::system_clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            now.time_since_epoch()) % 1000;
        const std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm localTm{};
        localtime_s(&localTm, &tt);

        const char* lvlStr = "INFO";
        switch (level) {
            case LogLevel::Debug: lvlStr = "DBG "; break;
            case LogLevel::Info:  lvlStr = "INFO"; break;
            case LogLevel::Warn:  lvlStr = "WARN"; break;
            case LogLevel::Error: lvlStr = "ERR "; break;
        }

        char line[2304];
        std::snprintf(line, sizeof(line), "[%02d:%02d:%02d.%03lld][%s] %s\n",
                      localTm.tm_hour, localTm.tm_min, localTm.tm_sec,
                      static_cast<long long>(ms.count()), lvlStr, msgBuf);

        OutputDebugStringA(line);

        std::lock_guard<std::mutex> lock(mutex_);
        if (fileStream_.is_open()) {
            fileStream_ << line;
            fileStream_.flush();
        }
        if (callback_) {
            callback_(level, std::string(line));
        }
    }

private:
    std::mutex    mutex_;
    std::ofstream fileStream_;
    Callback      callback_;
};

#define SANTOS_LOG_DBG(fmt, ...)  ::santos::Logger::Instance().Log(::santos::LogLevel::Debug, fmt, ##__VA_ARGS__)
#define SANTOS_LOG_INFO(fmt, ...) ::santos::Logger::Instance().Log(::santos::LogLevel::Info,  fmt, ##__VA_ARGS__)
#define SANTOS_LOG_WARN(fmt, ...) ::santos::Logger::Instance().Log(::santos::LogLevel::Warn,  fmt, ##__VA_ARGS__)
#define SANTOS_LOG_ERR(fmt, ...)  ::santos::Logger::Instance().Log(::santos::LogLevel::Error, fmt, ##__VA_ARGS__)

} // namespace santos
