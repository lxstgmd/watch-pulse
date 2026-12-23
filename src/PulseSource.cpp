#include "PulseSource.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <optional>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace watch_pulse {
namespace {

int64_t nowSteadyMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

int clampBpm(int val) {
    if (val <= 0) return 0;
    if (val < 20 || val > 360) return 0;
    return val;
}

std::optional<int> extractFirstIntAfter(std::string_view text, size_t startPos) {
    size_t i = startPos;
    while (i < text.size() && !std::isdigit(static_cast<unsigned char>(text[i]))) {
        // Ignore negative numbers like -1
        if (text[i] == '-' && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1]))) {
            return 0;
        }
        ++i;
    }
    if (i >= text.size()) return std::nullopt;
    size_t end = i;
    while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end]))) {
        ++end;
    }
    int value = 0;
    auto [ptr, ec] = std::from_chars(text.data() + i, text.data() + end, value);
    if (ec != std::errc{}) return std::nullopt;
    return value;
}

std::string toLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

struct ParsedUrl {
    std::string host;
    std::string port;
    std::string path;
    bool valid = false;
};

ParsedUrl parseHttpUrl(std::string_view url) {
    ParsedUrl out;
    constexpr std::string_view prefix = "http://";
    if (url.size() <= prefix.size()) return out;

    auto lowerPrefix = toLowerAscii(url.substr(0, prefix.size()));
    if (lowerPrefix != prefix) return out;

    auto rest = url.substr(prefix.size());
    size_t pathPos = rest.find('/');
    auto authority = (pathPos == std::string_view::npos) ? rest : rest.substr(0, pathPos);
    out.path = (pathPos == std::string_view::npos) ? "/" : std::string(rest.substr(pathPos));
    if (authority.empty()) return out;

    if (authority.front() == '[') {
        size_t close = authority.find(']');
        if (close == std::string_view::npos) return out;
        out.host = std::string(authority.substr(1, close - 1));
        if (close + 1 < authority.size() && authority[close + 1] == ':') {
            out.port = std::string(authority.substr(close + 2));
        } else {
            out.port = "80";
        }
    } else {
        size_t colon = authority.rfind(':');
        if (colon != std::string_view::npos) {
            out.host = std::string(authority.substr(0, colon));
            out.port = std::string(authority.substr(colon + 1));
        } else {
            out.host = std::string(authority);
            out.port = "80";
        }
    }

    if (out.host.empty() || out.port.empty()) return out;
    out.valid = true;
    return out;
}

#ifdef _WIN32
struct WsaGuard {
    bool ok = false;
    WsaGuard() {
        WSADATA wsa{};
        ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~WsaGuard() {
        if (ok) WSACleanup();
    }
};
#endif

} // namespace

int parseBpmText(std::string_view text) {
    if (text.empty()) return 0;

    // JSON convenience: look for "bpm", "heart_rate", or "hr" keys first.
    std::string lower = toLowerAscii(text);
    for (std::string_view key : {"\"bpm\"", "\"heart_rate\"", "\"heartrate\"", "\"hr\""}) {
        size_t pos = lower.find(key);
        if (pos != std::string::npos) {
            size_t colon = lower.find(':', pos + key.size());
            if (colon != std::string::npos) {
                if (auto val = extractFirstIntAfter(text, colon + 1)) {
                    return clampBpm(*val);
                }
            }
        }
    }

    // Fallback: plain number (e.g. "96" or "96 BPM").
    if (auto val = extractFirstIntAfter(text, 0)) {
        return clampBpm(*val);
    }
    return 0;
}

PulseSource& PulseSource::get() {
    static PulseSource instance;
    return instance;
}

void PulseSource::start() {
    std::lock_guard lock(m_mutex);
    if (m_started) return;
    m_stop = false;
    m_started = true;
    m_worker = std::thread([this] { workerLoop(); });
    m_worker.detach();
}

void PulseSource::stop() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
}

void PulseSource::configure(SourceConfig config) {
    config.pollIntervalMs = std::clamp(config.pollIntervalMs, 200, 5000);
    config.staleTimeoutSec = std::clamp(config.staleTimeoutSec, 0, 120);
    {
        std::lock_guard lock(m_mutex);
        m_config = std::move(config);
        ++m_configVersion;
    }
    m_cv.notify_all();
}

int PulseSource::getBpm(int staleTimeoutSec) const {
    int bpm = m_liveBpm.load(std::memory_order_acquire);
    if (bpm <= 0) return 0;
    if (staleTimeoutSec > 0) {
        int64_t lastMs = m_lastUpdateMs.load(std::memory_order_acquire);
        int64_t ageMs = nowSteadyMs() - lastMs;
        if (lastMs <= 0 || ageMs > static_cast<int64_t>(staleTimeoutSec) * 1000LL) {
            return 0;
        }
    }
    return bpm;
}

std::string PulseSource::fetchHttpBody(std::string const& urlStr, int timeoutMs) {
#ifdef _WIN32
    static WsaGuard wsa;
    if (!wsa.ok) return {};

    auto url = parseHttpUrl(urlStr);
    if (!url.valid) return {};

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* result = nullptr;
    if (getaddrinfo(url.host.c_str(), url.port.c_str(), &hints, &result) != 0 || !result) {
        return {};
    }

    SOCKET sock = INVALID_SOCKET;
    for (addrinfo* ptr = result; ptr != nullptr; ptr = ptr->ai_next) {
        SOCKET s = socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol);
        if (s == INVALID_SOCKET) continue;

        u_long nonBlocking = 1;
        ioctlsocket(s, FIONBIO, &nonBlocking);

        int connRes = connect(s, ptr->ai_addr, static_cast<int>(ptr->ai_addrlen));
        if (connRes == 0) {
            sock = s;
            break;
        }
        if (WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set writeSet;
            FD_ZERO(&writeSet);
            FD_SET(s, &writeSet);
            timeval tv{};
            tv.tv_sec = timeoutMs / 1000;
            tv.tv_usec = (timeoutMs % 1000) * 1000;
            if (select(0, nullptr, &writeSet, nullptr, &tv) > 0) {
                int soErr = 0;
                int len = sizeof(soErr);
                if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &len) == 0 && soErr == 0) {
                    sock = s;
                    break;
                }
            }
        }
        closesocket(s);
    }
    freeaddrinfo(result);

    if (sock == INVALID_SOCKET) return {};

    u_long blocking = 0;
    ioctlsocket(sock, FIONBIO, &blocking);
    DWORD rwTimeout = static_cast<DWORD>(timeoutMs);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char const*>(&rwTimeout), sizeof(rwTimeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char const*>(&rwTimeout), sizeof(rwTimeout));

    std::string req = "GET " + url.path + " HTTP/1.0\r\nHost: " + url.host + "\r\nConnection: close\r\n\r\n";
    int sent = 0;
    while (sent < static_cast<int>(req.size())) {
        int n = send(sock, req.data() + sent, static_cast<int>(req.size()) - sent, 0);
        if (n <= 0) {
            closesocket(sock);
            return {};
        }
        sent += n;
    }

    std::string resp;
    resp.reserve(512);
    char buf[512];
    while (resp.size() < 4096) {
        int n = recv(sock, buf, sizeof(buf), 0);
        if (n <= 0) break;
        resp.append(buf, static_cast<size_t>(n));
    }
    closesocket(sock);

    size_t headerEnd = resp.find("\r\n\r\n");
    if (headerEnd == std::string::npos) return {};
    auto statusLine = std::string_view(resp).substr(0, resp.find("\r\n"));
    if (statusLine.find(" 200") == std::string_view::npos) return {};
    return resp.substr(headerEnd + 4);
#else
    (void)urlStr;
    (void)timeoutMs;
    return {};
#endif
}

void PulseSource::workerLoop() {
    uint64_t lastVersion = UINT64_MAX;
    bool hasLastWriteTime = false;
    std::filesystem::file_time_type lastWriteTime{};

    while (true) {
        SourceConfig cfg;
        uint64_t version = 0;
        {
            std::lock_guard lock(m_mutex);
            if (m_stop) return;
            cfg = m_config;
            version = m_configVersion;
        }

        if (version != lastVersion) {
            lastVersion = version;
            hasLastWriteTime = false;
        }

        if (cfg.mode == SourceMode::File) {
            if (!cfg.filePath.empty()) {
                std::error_code ec;
                if (std::filesystem::is_regular_file(cfg.filePath, ec) && !ec) {
                    auto ftime = std::filesystem::last_write_time(cfg.filePath, ec);
                    if (!ec) {
                        auto age = std::chrono::file_clock::now() - ftime;
                        auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(age).count();
                        if (ageMs < 0) ageMs = 0;

                        if (!hasLastWriteTime || ftime != lastWriteTime) {
                            hasLastWriteTime = true;
                            lastWriteTime = ftime;

                            std::ifstream in(cfg.filePath, std::ios::binary);
                            if (in) {
                                std::string buf(256, '\0');
                                in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
                                buf.resize(static_cast<size_t>(in.gcount()));
                                int bpm = parseBpmText(buf);
                                m_lastUpdateMs.store(nowSteadyMs() - ageMs, std::memory_order_release);
                                m_liveBpm.store(bpm, std::memory_order_release);
                            }
                        }
                    }
                }
            }
        } else {
            std::string body = fetchHttpBody(cfg.httpUrl, 500);
            if (!body.empty()) {
                int bpm = parseBpmText(body);
                if (bpm > 0) {
                    m_lastUpdateMs.store(nowSteadyMs(), std::memory_order_release);
                    m_liveBpm.store(bpm, std::memory_order_release);
                } else {
                    m_liveBpm.store(0, std::memory_order_release);
                }
            }
        }

        std::unique_lock lock(m_mutex);
        m_cv.wait_for(lock, std::chrono::milliseconds(cfg.pollIntervalMs), [this, version] {
            return m_stop || m_configVersion != version;
        });
        if (m_stop) return;
    }
}

} // namespace watch_pulse
