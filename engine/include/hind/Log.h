#pragma once
#include <functional>
#include <string>
#include <vector>

namespace hind {

enum class LogLevel { Info = 0, Warning = 1, Error = 2 };

struct LogEntry {
    LogLevel level;
    std::string message;
};

// سجل بسيط وآمن للخيوط. ستغذّي به لوحة Console لاحقاً.
class Log {
public:
    using Sink = std::function<void(const LogEntry&)>;
    static void info(const std::string& m) { write(LogLevel::Info, m); }
    static void warn(const std::string& m) { write(LogLevel::Warning, m); }
    static void error(const std::string& m) { write(LogLevel::Error, m); }
    static void write(LogLevel l, const std::string& m);
    static void setSink(Sink s);              // مستقبِل خارجي (مثل logcat أو Console)
    static std::vector<LogEntry> history();   // آخر 1000 سجل
    static void clear();
};

}  // namespace hind
