// The transport with a small server on this computer. No request goes to the network.
#include "octet/macos/UrlSessionTransport.h"
#include <arpa/inet.h>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace octet;

namespace {

/// The checks of Catch2 are not safe on two threads at the same time. So the thread of a server only sets this,
/// and the main thread looks at it after the end of the thread.
std::atomic<bool> hasWriteFailed{false};

void write(int socket, const std::string& text) {
    if (::write(socket, text.data(), text.size()) != static_cast<ssize_t>(text.size()))
        hasWriteFailed = true;
}

/// Accepts one connection, reads the request, and lets the test write the answer.
class OneShotServer {
public:
    explicit OneShotServer(std::function<void(int socket)> answer) {
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0);
        REQUIRE(::listen(listener_, 1) == 0);
        socklen_t size = sizeof address;
        ::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this, answer = std::move(answer)] {
            const int client = ::accept(listener_, nullptr, nullptr);
            if (client < 0)
                return;
            const int on = 1;
            ::setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
            readRequest(client);
            answer(client);
            ::close(client);
        });
    }
    ~OneShotServer() {
        ::shutdown(listener_, SHUT_RDWR);
        ::close(listener_);
        thread_.join();
        CHECK_FALSE(hasWriteFailed.exchange(false));
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/v1"; }
    std::string request; // read it after send() returned

private:
    void readRequest(int client) {
        char buffer[4096];
        while (true) {
            const auto end = request.find("\r\n\r\n");
            if (end != std::string::npos) {
                const auto length = request.find("Content-Length: ");
                const std::size_t body =
                    length == std::string::npos ? 0 : std::stoul(request.substr(length + 16));
                if (request.size() >= end + 4 + body)
                    return;
            }
            const auto count = ::read(client, buffer, sizeof buffer);
            if (count <= 0)
                return;
            request.append(buffer, static_cast<std::size_t>(count));
        }
    }

    int listener_ = -1;
    int port_ = 0;
    std::thread thread_;
};

} // namespace

TEST_CASE("A request has its method, headers and body, and the answer arrives in pieces") {
    std::atomic<bool> gotFirstPiece{false};
    OneShotServer server([&](int socket) {
        write(socket, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nRetry-After: 7\r\n\r\n");
        write(socket, "600\r\n" + std::string(0x600, 'a') + "\r\n");
        while (!gotFirstPiece) // the program must not wait for the end of the answer
            std::this_thread::yield();
        write(socket, "3\r\nend\r\n0\r\n\r\n");
    });
    CancelToken token;
    std::string body;
    const auto response = UrlSessionTransport().send(
        {"POST",
         server.url(),
         {{"x-api-key", "secret"}, {"authorization", "Bearer secret"}, {"content-type", "application/json"}},
         "{\"a\":\"\xC3\xA4\"}"},
        [&](std::string_view data) {
            body += data;
            gotFirstPiece = true;
        },
        token);
    CHECK(response.status == 200);
    CHECK(response.error.empty());
    CHECK(body == std::string(0x600, 'a') + "end");
    CHECK(server.request.starts_with("POST /v1 HTTP/1.1\r\n"));
    CHECK(server.request.find("x-api-key: secret\r\n") != std::string::npos);
    CHECK(server.request.find("uthorization: Bearer secret\r\n") != std::string::npos);
    CHECK(server.request.ends_with("{\"a\":\"\xC3\xA4\"}"));
    bool hasHeader = false;
    for (const auto& [name, value] : response.headers)
        hasHeader |= name == "retry-after" && value == "7";
    CHECK(hasHeader);
}

TEST_CASE("The body of an error arrives also") {
    OneShotServer server(
        [](int socket) { write(socket, "HTTP/1.1 429 Too Many\r\nContent-Length: 2\r\n\r\n{}"); });
    CancelToken token;
    std::string body;
    const auto response =
        UrlSessionTransport().send({"GET", server.url(), {}, {}}, [&](auto data) { body += data; }, token);
    CHECK(response.status == 429);
    CHECK(body == "{}");
}

TEST_CASE("A redirect does not take the key to a different server") {
    OneShotServer other([](int) {});
    OneShotServer server([&](int socket) {
        write(socket, "HTTP/1.1 307 Moved\r\nLocation: " + other.url() + "\r\nContent-Length: 0\r\n\r\n");
    });
    CancelToken token;
    const auto response =
        UrlSessionTransport().send({"GET", server.url(), {{"x-api-key", "secret"}}, {}}, [](auto) {}, token);
    CHECK(response.status == 307);
    CHECK(other.request.empty());
}

TEST_CASE("Cancel stops a request that waits (G10)") {
    CancelToken token;
    std::atomic<bool> clientLeft{false};
    {
        OneShotServer server([&](int socket) {
            token.cancel();
            char byte = 0;
            clientLeft = ::read(socket, &byte, 1) <= 0;
        });
        const auto response = UrlSessionTransport().send({"GET", server.url(), {}, {}}, [](auto) {}, token);
        CHECK(response.status == 0);
        CHECK_FALSE(response.error.empty());
    }
    CHECK(clientLeft);
}

TEST_CASE("No server gives a message (M7)") {
    std::string url;
    {
        url = OneShotServer([](int) {}).url();
    }
    CancelToken token;
    const auto response = UrlSessionTransport().send({"GET", url, {}, {}}, [](auto) {}, token);
    CHECK(response.status == 0);
    CHECK(response.error == "GrooveLM cannot connect to the server.");
    CHECK(UrlSessionTransport().send({"GET", "", {}, {}}, [](auto) {}, token).status == 0);
}
