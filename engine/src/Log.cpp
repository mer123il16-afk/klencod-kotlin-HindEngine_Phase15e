#include "hind/Log.h"

#include <deque>
#include <mutex>

namespace hind {
namespace {
std::mutex g_mutex;
std::deque<LogEntry> g_history;
Log::Sink g_sink;
constexpr size_t kMaxHistory = 1000;
}  // namespace

void Log::write(LogLevel l, const std::string& m) {
    Sink sinkCopy;
    LogEntry e{l, m};
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_history.push_back(e);
        if (g_history.size() > kMaxHistory) g_history.pop_front();
        sinkCopy = g_sink;
    }
    if (sinkCopy) sinkCopy(e);
}

void Log::setSink(Sink s) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sink = std::move(s);
}

std::vector<LogEntry> Log::history() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return {g_history.begin(), g_history.end()};
}

void Log::clear() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_history.clear();
}

}  // namespace hind
