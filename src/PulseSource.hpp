#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace watch_pulse {

enum class SourceMode {
    File,
    Http,
};

struct SourceConfig {
    SourceMode mode = SourceMode::File;
    std::filesystem::path filePath;
    std::string httpUrl = "http://127.0.0.1:8765/bpm";
    int pollIntervalMs = 500;
    int staleTimeoutSec = 10;
};

int parseBpmText(std::string_view text);

class PulseSource {
public:
    static PulseSource& get();

    void start();
    void stop();
    void configure(SourceConfig config);

    // Lock-free read for the game render thread.
    // Returns 0 when no valid / fresh BPM is available.
    int getBpm(int staleTimeoutSec) const;

private:
    PulseSource() = default;
    void workerLoop();
    static std::string fetchHttpBody(std::string const& url, int timeoutMs);

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    SourceConfig m_config;
    uint64_t m_configVersion = 0;
    bool m_stop = false;
    bool m_started = false;
    std::thread m_worker;

    std::atomic<int> m_liveBpm{0};
    std::atomic<int64_t> m_lastUpdateMs{0};
};

} // namespace watch_pulse
