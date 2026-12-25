#include "octet/agent/CompanionServer.h"
#include "companion_protocol.h"
#include "posix_io.h"
#include <array>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace octet {
namespace {

using namespace agent;

constexpr int kMaxActiveRequests = 16;
constexpr std::size_t kMaxConnections = 64; // more than the requests, because a status is also a connection
constexpr int kListenQueue = 128;
constexpr const char* kSecondCompanion = "Octet Companion already runs. Use the one that is open.";

struct Connection {
    std::atomic<bool> hasEnded{false};
    std::thread thread;
};

std::string systemMessage(const std::string& problem) {
    return problem + ": " + std::strerror(errno) + ".";
}

/// Makes the folder of the socket. Only the user can open it.
std::string makeFolder(const std::string& socketPath) {
    const std::filesystem::path folder = std::filesystem::path(socketPath).parent_path();
    std::error_code error;
    if (folder.empty() || std::filesystem::is_directory(folder, error))
        return {};
    std::filesystem::create_directories(folder.parent_path(), error);
    if (::mkdir(folder.c_str(), S_IRWXU) == 0)
        return {};
    std::string problem = systemMessage("The companion app cannot make the folder " + folder.string());
    // A different companion can make it at the same time.
    return std::filesystem::is_directory(folder, error) ? std::string() : problem;
}

/// The lock prevents that two companions start at the same time, and that one removes the socket of the
/// other one. The file stays, because a removed lock file could have a second owner.
std::string lockSocket(const std::string& socketPath, Descriptor& lock) {
    const std::string path = socketPath + ".lock";
    lock = Descriptor(::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, S_IRUSR | S_IWUSR));
    if (!lock.isOpen())
        return systemMessage("The companion app cannot open " + path);
    if (::flock(lock.get(), LOCK_EX | LOCK_NB) == 0)
        return {};
    return errno == EWOULDBLOCK ? kSecondCompanion : systemMessage("The companion app cannot lock " + path);
}

bool isSocketFile(const std::string& path) {
    struct stat info{};
    return ::lstat(path.c_str(), &info) == 0 && S_ISSOCK(info.st_mode);
}

/// Removes the socket file of a companion that crashed.
std::string removeOldSocket(const std::string& path, const sockaddr_un& address, int wake,
                            Deadline deadline) {
    struct stat info{};
    if (::lstat(path.c_str(), &info) != 0)
        return errno == ENOENT ? std::string() : systemMessage("The companion app cannot use " + path);
    if (!S_ISSOCK(info.st_mode))
        return "The companion app cannot use " + path + ", because a different file has this name.";
    const Descriptor probe = makeSocket();
    errno = connectTo(probe.get(), address, wake, deadline);
    if (errno == 0)
        return kSecondCompanion;
    if (errno != ECONNREFUSED)
        return systemMessage("The companion app cannot use " + path);
    if (::unlink(path.c_str()) != 0)
        return systemMessage("The companion app cannot remove " + path);
    return {};
}

/// Nobody can connect between bind and chmod, because the socket does not listen before chmod.
std::string listenAt(const std::string& path, const sockaddr_un& address, Descriptor& listener) {
    listener = makeSocket();
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0)
        return systemMessage("The companion app cannot make the socket " + path);
    if (::chmod(path.c_str(), S_IRUSR | S_IWUSR) != 0 || ::listen(listener.get(), kListenQueue) != 0) {
        std::string problem = systemMessage("The companion app cannot open the socket " + path);
        ::unlink(path.c_str());
        return problem;
    }
    return {};
}

bool isSameUser(int client) {
    uid_t user = 0;
    gid_t group = 0;
    return ::getpeereid(client, &user, &group) == 0 && user == ::geteuid();
}

} // namespace

struct CompanionServer::Impl {
    Impl(std::shared_ptr<AgentTool> agentTool, std::string socketPath, Limits serverLimits)
        : tool(std::move(agentTool)), path(std::move(socketPath)), limits(serverLimits) {}

    std::string start();
    void stop();
    Snapshot snapshot() const;
    void refreshTool();

private:
    std::string open();
    void close();
    void acceptClients();
    void addConnection(Descriptor client);
    void serve(int client);
    std::optional<Reply> answerLine(int client, const std::string& line);
    ModelAnswer runTool(const ModelRequest&, CancelToken&);
    bool runWatched(int client, const std::function<void(CancelToken&)>& work);
    bool isStillWanted(int client, int finished) const;
    void send(int client, const Reply&) const;
    ToolReport report() const;
    void lookForTool();
    void waitForLook(CancelToken&);
    void lookIfOld();

    const std::shared_ptr<AgentTool> tool;
    const std::string path;
    const Limits limits;

    std::mutex lifecycle; // for start() and stop()
    Descriptor lock;
    Descriptor listener;
    std::unique_ptr<WakePipe> stopSignal; // exists while a thread runs
    std::thread acceptThread;
    std::thread lookThread;
    std::list<Connection> connections; // the accept thread uses it, then stop()

    mutable std::mutex mutex; // for the members below
    std::condition_variable changed;
    bool isRunning = false;
    int activeRequests = 0;
    std::uint64_t finishedRequests = 0;
    std::uint64_t wantedLooks = 0;
    std::uint64_t finishedLooks = 0;
    std::chrono::steady_clock::time_point lastLook; // its end
    CancelToken* currentLook = nullptr;
};

std::string CompanionServer::Impl::start() {
    const std::lock_guard lifecycleLock(lifecycle);
    if (stopSignal)
        return {};
    std::string problem;
    try {
        stopSignal = std::make_unique<WakePipe>();
        problem = open();
        if (problem.empty()) {
            {
                const std::lock_guard stateLock(mutex);
                isRunning = true;
                ++wantedLooks;
            }
            lookThread = std::thread([this] { lookForTool(); });
            acceptThread = std::thread([this] { acceptClients(); });
        }
    } catch (const std::exception& e) {
        problem = std::string("The companion app cannot start its server: ") + e.what() + ".";
    }
    if (!problem.empty())
        close();
    return problem;
}

/// Makes the socket. If there is a problem, close() removes what is there already.
std::string CompanionServer::Impl::open() {
    sockaddr_un address{};
    if (std::string problem = makeAddress(path, address); !problem.empty())
        return problem;
    if (std::string problem = makeFolder(path); !problem.empty())
        return problem;
    if (std::string problem = lockSocket(path, lock); !problem.empty()) {
        lock.close();
        return problem;
    }
    const int wake = stopSignal->descriptor();
    if (std::string problem = removeOldSocket(path, address, wake, after(limits.transfer)); !problem.empty())
        return problem;
    if (std::string problem = listenAt(path, address, listener); !problem.empty()) {
        listener.close();
        return problem;
    }
    return {};
}

void CompanionServer::Impl::stop() {
    const std::lock_guard lifecycleLock(lifecycle);
    if (stopSignal)
        close();
}

void CompanionServer::Impl::close() {
    stopSignal->signal();
    {
        const std::lock_guard stateLock(mutex);
        isRunning = false;
        if (currentLook != nullptr)
            currentLook->cancel();
    }
    changed.notify_all();
    if (acceptThread.joinable())
        acceptThread.join();
    for (Connection& connection : connections)
        connection.thread.join();
    connections.clear();
    if (lookThread.joinable())
        lookThread.join();
    if (listener.isOpen() && isSocketFile(path))
        ::unlink(path.c_str());
    listener.close();
    lock.close(); // last, because a different companion can start now
    stopSignal.reset();
}

CompanionServer::Snapshot CompanionServer::Impl::snapshot() const {
    Snapshot result;
    result.toolName = tool->name();
    result.tool = tool->status();
    const std::lock_guard stateLock(mutex);
    result.running = isRunning;
    result.activeRequests = activeRequests;
    result.finishedRequests = finishedRequests;
    return result;
}

void CompanionServer::Impl::refreshTool() {
    tool->forgetLimit();
    {
        const std::lock_guard stateLock(mutex);
        if (!isRunning)
            return;
        ++wantedLooks;
    }
    changed.notify_all();
}

// --- the thread that looks for the tool ---

/// One look answers all requests that arrived before it started.
void CompanionServer::Impl::lookForTool() {
    std::unique_lock stateLock(mutex);
    for (;;) {
        changed.wait(stateLock, [&] { return !isRunning || wantedLooks > finishedLooks; });
        if (!isRunning) {
            finishedLooks = wantedLooks;
            return;
        }
        const std::uint64_t look = wantedLooks;
        CancelToken token;
        currentLook = &token;
        stateLock.unlock();
        try {
            tool->refresh(token);
        } catch (...) { // the status of the tool stays as it was
        }
        stateLock.lock();
        currentLook = nullptr;
        finishedLooks = look;
        lastLook = std::chrono::steady_clock::now();
        changed.notify_all();
    }
}

/// Waits for a look that starts after this call, because an older one can miss a new sign-in.
void CompanionServer::Impl::waitForLook(CancelToken& token) {
    bool isCancelled = false; // the token has its own mutex, so the wait below cannot ask it
    const CancelToken::Scope scope(token, [&] {
        {
            const std::lock_guard stateLock(mutex);
            isCancelled = true;
        }
        changed.notify_all();
    });
    std::unique_lock stateLock(mutex);
    const std::uint64_t look = ++wantedLooks;
    changed.notify_all();
    changed.wait(stateLock, [&] { return isCancelled || finishedLooks >= look; });
}

/// So the server sees a sign-in or a sign-out of the user also if nobody asks for a new look.
void CompanionServer::Impl::lookIfOld() {
    {
        const std::lock_guard stateLock(mutex);
        const bool isLooking = wantedLooks > finishedLooks;
        if (isLooking || std::chrono::steady_clock::now() - lastLook < limits.lookAge)
            return;
        ++wantedLooks;
    }
    changed.notify_all();
}

// --- the thread that accepts clients ---

void CompanionServer::Impl::acceptClients() {
    const int stop = stopSignal->descriptor();
    while (waitFor(listener.get(), POLLIN, stop, after(std::chrono::hours(1))) != IoEnd::cancelled) {
        Descriptor client(::accept(listener.get(), nullptr, nullptr));
        std::erase_if(connections, [](Connection& connection) {
            if (!connection.hasEnded)
                return false;
            connection.thread.join();
            return true;
        });
        if (client.isOpen()) {
            prepareSocket(client.get());
            if (isSameUser(client.get()))
                addConnection(std::move(client));
        } else if (errno != EAGAIN && errno != EINTR && errno != ECONNABORTED) {
            // For example, there are no more descriptors. A short wait prevents a loop at full speed.
            waitFor(-1, 0, stop, after(std::chrono::milliseconds(100)));
        }
    }
}

void CompanionServer::Impl::addConnection(Descriptor client) {
    try {
        if (connections.size() >= kMaxConnections) {
            Reply reply;
            reply.error = "The companion app has too many connections. Try again later.";
            const std::string line = writeReply(reply);
            writeAll(client.get(), line, stopSignal->descriptor(), after(std::chrono::milliseconds(0)));
            return;
        }
        Connection& connection = connections.emplace_back();
        connection.thread = std::thread([this, &connection, socket = std::move(client)]() mutable {
            try {
                serve(socket.get());
            } catch (...) { // no memory: the client sees a closed connection
            }
            socket.close();
            connection.hasEnded = true;
        });
    } catch (...) { // the system has no more threads: the client sees a closed connection
        if (!connections.empty() && !connections.back().thread.joinable())
            connections.pop_back();
    }
}

// --- the threads of the connections ---

void CompanionServer::Impl::serve(int client) {
    std::string line;
    switch (readLine(client, line, kMaxRequestBytes, stopSignal->descriptor(), after(limits.transfer))) {
    case IoEnd::done:
        if (const auto reply = answerLine(client, line))
            send(client, *reply);
        break;
    case IoEnd::tooLong: {
        Reply reply;
        reply.error = "The request is too long for the companion app.";
        send(client, reply);
        break;
    }
    default:
        break; // the client closed the connection, or it is too slow
    }
}

/// Empty if nobody waits for the answer.
std::optional<Reply> CompanionServer::Impl::answerLine(int client, const std::string& line) {
    Request request;
    Reply reply;
    reply.error = readRequest(line, request);
    if (!reply.error.empty())
        return reply;
    bool isWanted = true;
    if (request.isUserCheck)
        tool->forgetLimit();
    if (request.kind == Request::Kind::run)
        isWanted =
            runWatched(client, [&](CancelToken& token) { reply.answer = runTool(request.model, token); });
    else if (request.isNewLook)
        isWanted = runWatched(client, [&](CancelToken& token) { waitForLook(token); });
    else
        lookIfOld();
    if (!isWanted)
        return std::nullopt;
    reply.tool = report();
    return reply;
}

ModelAnswer CompanionServer::Impl::runTool(const ModelRequest& request, CancelToken& token) {
    {
        const std::lock_guard stateLock(mutex);
        if (activeRequests >= kMaxActiveRequests)
            return {{},
                    "The companion app already works on " + std::to_string(kMaxActiveRequests) +
                        " requests. Wait until one of them ends, then try again.",
                    request.model};
        ++activeRequests;
    }
    ModelAnswer answer;
    try {
        answer = tool->run(request, token);
    } catch (const std::exception& e) {
        answer.error = tool->name() + " had an error: " + e.what();
    } catch (...) {
        answer.error = tool->name() + " had an unknown error.";
    }
    const std::lock_guard stateLock(mutex);
    --activeRequests;
    ++finishedRequests;
    return answer;
}

/// Runs `work` on a second thread, while this thread watches the client. If the client closes the connection
/// or the server stops, it cancels the work and returns false. Always waits for the end of the work.
bool CompanionServer::Impl::runWatched(int client, const std::function<void(CancelToken&)>& work) {
    CancelToken token;
    const WakePipe finished;
    std::thread worker([&] {
        try {
            work(token);
        } catch (...) { // no memory: the client gets an empty answer
        }
        finished.signal();
    });
    const bool isWanted = isStillWanted(client, finished.descriptor());
    if (!isWanted)
        token.cancel();
    worker.join();
    return isWanted;
}

/// Returns true when the work is finished, and false when nobody needs it.
bool CompanionServer::Impl::isStillWanted(int client, int finished) const {
    for (;;) {
        std::array<pollfd, 3> entries{
            {{finished, POLLIN, 0}, {stopSignal->descriptor(), POLLIN, 0}, {client, POLLIN, 0}}};
        if (::poll(entries.data(), entries.size(), -1) < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (entries[0].revents != 0)
            return true;
        if (entries[1].revents != 0)
            return false;
        // A client sends nothing after its request. If it does, the server ignores it.
        std::array<char, 4096> ignored;
        const auto count = ::recv(client, ignored.data(), ignored.size(), 0);
        if (count == 0 || (count < 0 && errno != EAGAIN && errno != EINTR))
            return false;
    }
}

void CompanionServer::Impl::send(int client, const Reply& reply) const {
    std::string line = writeReply(reply);
    if (line.size() > kMaxReplyBytes) {
        Reply shorter = reply;
        shorter.answer.text.clear();
        shorter.answer.error = "The answer of " + reply.tool.name + " is too long. Try again.";
        line = writeReply(shorter);
    }
    writeAll(client, line, stopSignal->descriptor(), after(limits.transfer));
}

ToolReport CompanionServer::Impl::report() const {
    return {tool->name(), tool->isInstalled(), tool->status(), tool->models()};
}

// --- the public functions ---

CompanionServer::CompanionServer(std::shared_ptr<AgentTool> tool, std::string socketPath)
    : CompanionServer(std::move(tool), std::move(socketPath), Limits()) {}

CompanionServer::CompanionServer(std::shared_ptr<AgentTool> tool, std::string socketPath, Limits limits)
    : impl_(std::make_unique<Impl>(std::move(tool), std::move(socketPath), limits)) {}

CompanionServer::~CompanionServer() {
    stop();
}

std::string CompanionServer::start() {
    return impl_->start();
}

void CompanionServer::stop() {
    impl_->stop();
}

CompanionServer::Snapshot CompanionServer::snapshot() const {
    return impl_->snapshot();
}

void CompanionServer::refreshTool() {
    impl_->refreshTool();
}

} // namespace octet
