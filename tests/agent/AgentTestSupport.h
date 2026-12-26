// Fake tools and fake companions. The tests wait for events (lines, closed descriptors), never for a time.
#pragma once
#include "octet/agent/AgentProvider.h"
#include "octet/agent/AgentTool.h"
#include "octet/agent/CompanionServer.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace octet::test {

using Json = nlohmann::json;

constexpr int kPatience = 30'000; // milliseconds; a test that waits so long has failed

/// A new folder with a short path, because the path of a socket has at most 103 characters.
class TestFolder {
public:
    TestFolder() {
        std::array<char, 32> name{"/tmp/octet-XXXXXX"};
        if (::mkdtemp(name.data()) == nullptr)
            throw std::runtime_error("mkdtemp failed");
        path_ = name.data();
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;
    ~TestFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    std::string operator/(const std::string& name) const { return path_ + "/" + name; }
    std::string read(const std::string& name) const {
        std::ostringstream text;
        text << std::ifstream(*this / name).rdbuf();
        return text.str();
    }
    std::vector<std::string> lines(const std::string& name) const {
        std::istringstream text(read(name));
        std::vector<std::string> list;
        for (std::string line; std::getline(text, line);)
            list.push_back(line);
        return list;
    }

    /// Writes a fake `agy`. `run` is the shell code of a request, `models` that of `agy models`. $T is this
    /// folder.
    std::string script(const std::string& run,
                       const std::string& models = "printf 'pro-3   Pro 3 (High)\\nflash  Flash\\n'") const {
        const std::string path = *this / "agy";
        std::ofstream file(path);
        file << "#!/bin/sh\nT='" << path_ << "'\nif [ \"$1\" = models ]; then\n"
             << models << "\nexit\nfi\n"
             << run << "\n";
        file.close();
        std::filesystem::permissions(path, std::filesystem::perms::owner_all);
        return path;
    }

private:
    std::string path_;
};

/// Shell code that prints the result event.
inline std::string printResult(const Json& result) {
    return "printf '%s\\n' '" + Json{{"event", "result"}, {"result", result}}.dump() + "'";
}
inline std::string printText(const std::string& text) {
    return printResult({{"status", "SUCCESS"}, {"response", text}});
}

/// A named pipe that tells the test what a script does, and when all its processes are gone: then no
/// process has the pipe open. The script uses `exec 9> $T/name`.
class Fifo {
public:
    Fifo(const TestFolder& folder, const std::string& name) {
        const std::string path = folder / name;
        if (::mkfifo(path.c_str(), 0600) != 0)
            throw std::runtime_error("mkfifo failed");
        reader_ = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        writer_ = ::open(path.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    }
    Fifo(const Fifo&) = delete;
    Fifo& operator=(const Fifo&) = delete;
    ~Fifo() {
        closeWriter();
        ::close(reader_);
    }

    /// Empty after a long time.
    std::string readLine() {
        std::string line;
        for (char c = 0; readByte(c) == 1;) {
            if (c == '\n')
                return line;
            line += c;
        }
        return {};
    }
    /// True when no other process has the pipe open. Call it after the script opened it.
    bool waitForEnd() {
        closeWriter();
        char c = 0;
        auto count = readByte(c);
        while (count == 1)
            count = readByte(c);
        return count == 0;
    }

private:
    /// On macOS, poll does not wake up when the last process closes a named pipe. So it reads again after a
    /// short time.
    ssize_t readByte(char& c) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kPatience);
        while (std::chrono::steady_clock::now() < deadline) {
            const auto count = ::read(reader_, &c, 1);
            if (count >= 0 || (errno != EAGAIN && errno != EINTR))
                return count;
            pollfd entry{reader_, POLLIN, 0};
            ::poll(&entry, 1, 2);
        }
        return -1;
    }
    void closeWriter() {
        if (writer_ >= 0)
            ::close(std::exchange(writer_, -1));
    }

    int reader_ = -1;
    int writer_ = -1;
};

inline sockaddr_un socketAddress(const std::string& path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strncpy(address.sun_path, path.c_str(), sizeof address.sun_path - 1);
    return address;
}

/// A connection without the code of GrooveLM, so that a test can send any bytes.
class RawConnection {
public:
    explicit RawConnection(int socket) : socket_(socket) {
        const int on = 1;
        ::setsockopt(socket_, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        const timeval patience{kPatience / 1000, 0};
        ::setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
    }
    explicit RawConnection(const std::string& path) : RawConnection(::socket(AF_UNIX, SOCK_STREAM, 0)) {
        const sockaddr_un address = socketAddress(path);
        if (::connect(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0)
            throw std::runtime_error("connect failed");
    }
    RawConnection(RawConnection&& other) noexcept : socket_(std::exchange(other.socket_, -1)) {}
    RawConnection& operator=(RawConnection&&) = delete;
    ~RawConnection() { close(); }

    void write(std::string_view text) {
        while (!text.empty()) {
            const auto count = ::send(socket_, text.data(), text.size(), 0);
            if (count <= 0)
                return; // the other side can close the connection early
            text.remove_prefix(static_cast<std::size_t>(count));
        }
    }
    /// Everything until the line end or until the other side closes. "timeout" after a long time.
    std::string readLine() {
        std::string line;
        for (;;) {
            char c = 0;
            const auto count = ::recv(socket_, &c, 1, 0);
            if (count < 0 && errno == EAGAIN)
                return "timeout";
            if (count <= 0 || c == '\n')
                return line;
            line += c;
        }
    }
    void readBytes(std::size_t count) {
        std::vector<char> buffer(4096);
        while (count > 0) {
            const auto size = ::recv(socket_, buffer.data(), std::min(count, buffer.size()), 0);
            if (size <= 0)
                return;
            count -= static_cast<std::size_t>(size);
        }
    }
    Json readJson() { return Json::parse(readLine(), nullptr, false); }
    void close() {
        if (socket_ >= 0)
            ::close(std::exchange(socket_, -1));
    }

private:
    int socket_ = -1;
};

inline int listenAt(const std::string& path) {
    const int listener = ::socket(AF_UNIX, SOCK_STREAM, 0);
    const sockaddr_un address = socketAddress(path);
    if (::bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 ||
        ::listen(listener, 8) != 0)
        throw std::runtime_error("listen failed");
    return listener;
}

/// Takes one connection and one line, and then does what the test wants.
class FakeCompanion {
public:
    FakeCompanion(const std::string& path, std::function<void(RawConnection&)> answer)
        : listener_(listenAt(path)), thread_([this, answer = std::move(answer)] {
              RawConnection client(::accept(listener_, nullptr, nullptr));
              request = client.readLine();
              answer(client);
          }) {}
    ~FakeCompanion() {
        thread_.join();
        ::close(listener_);
    }

    std::string request; // read it after the client has its answer

private:
    int listener_;
    std::thread thread_;
};

/// A tool without a process. Its runs wait until the test releases them, or until they are cancelled.
class FakeTool : public AgentTool {
public:
    std::string name() const override { return "Fake"; }
    void refresh(CancelToken& token) override { wait(token, looks_, areLooksOpen_); }
    ConnectionStatus status() const override { return {ConnectionState::connected, {}}; }
    std::vector<ModelChoice> models() const override {
        return {{"one", "One"}, {"hears", "Hears", true, false, AudioInput::supported}};
    }
    ModelAnswer run(const ModelRequest& request, CancelToken& token) override {
        if (request.prompt == "throw")
            throw std::runtime_error("broken");
        {
            const std::lock_guard lock(mutex_);
            lastRequest_ = request;
        }
        const bool isDone = wait(token, runs_, areRunsOpen_);
        return isDone ? ModelAnswer{prefix + request.prompt, {}, {}, false, request.clip != nullptr}
                      : ModelAnswer{{}, "cancelled", {}};
    }

    std::string prefix; // set it before the server starts
    void closeRuns() { set(areRunsOpen_, false); }
    void openRuns() { set(areRunsOpen_, true); }
    void closeLooks() { set(areLooksOpen_, false); }
    void openLooks() { set(areLooksOpen_, true); }
    bool waitForRuns(int count) { return waitForCount(runs_, count); } // since the start of the test
    bool waitForLooks(int count) { return waitForCount(looks_, count); }
    int looks() {
        const std::lock_guard lock(mutex_);
        return looks_;
    }
    ModelRequest lastRequest() {
        const std::lock_guard lock(mutex_);
        return lastRequest_;
    }
    void forgetLimit() override { ++checks; }
    std::atomic<int> checks{0}; // how often the user wanted a check
    bool waitForCancels(int count) { return waitForCount(cancels_, count); }

private:
    bool wait(CancelToken& token, int& counter, const bool& isOpen) {
        bool isCancelled = false;
        const CancelToken::Scope scope(token, [&] { set(isCancelled, true); });
        std::unique_lock lock(mutex_);
        ++counter;
        changed_.notify_all();
        changed_.wait(lock, [&] { return isCancelled || isOpen; });
        if (isCancelled)
            ++cancels_;
        changed_.notify_all();
        return !isCancelled;
    }
    void set(bool& value, bool newValue) {
        {
            const std::lock_guard lock(mutex_);
            value = newValue;
        }
        changed_.notify_all();
    }
    bool waitForCount(const int& counter, int count) {
        const auto isReached = [&] { return counter >= count; };
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, std::chrono::milliseconds(kPatience), isReached);
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    bool areRunsOpen_ = true;
    bool areLooksOpen_ = true;
    int runs_ = 0;
    int looks_ = 0;
    int cancels_ = 0;
    ModelRequest lastRequest_;
};

inline ModelRequest makeRequest(const std::string& prompt) {
    ModelRequest request;
    request.prompt = prompt;
    return request;
}

inline bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace octet::test
