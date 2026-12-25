// A host can unload the plugin directly after a request. Then no object of the system can use its code.
#include "octet/macos/UrlSessionTransport.h"
#include <arpa/inet.h>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <netinet/in.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace octet;

namespace {

std::atomic<int> destroyed{0};

void countAndDestroy(id object, SEL selector) {
    objc_super parent{object, class_getSuperclass(object_getClass(object))};
    reinterpret_cast<void (*)(objc_super*, SEL)>(objc_msgSendSuper)(&parent, selector);
    ++destroyed;
}

/// Counts the end of each delegate. The class has no `dealloc` of its own.
bool watchDelegates() {
    static const bool isWatching =
        class_addMethod(objc_getClass("OctetTransferDelegate"), sel_registerName("dealloc"),
                        reinterpret_cast<IMP>(countAndDestroy), "v@:");
    return isWatching;
}

/// Listens on a port of this computer.
class Listener {
public:
    Listener() : socket_(::socket(AF_INET, SOCK_STREAM, 0)) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(::bind(socket_, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0);
        REQUIRE(::listen(socket_, 1) == 0);
        socklen_t size = sizeof address;
        ::getsockname(socket_, reinterpret_cast<sockaddr*>(&address), &size);
        url = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/";
    }
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;
    ~Listener() { ::close(socket_); }

    int accept() const { return ::accept(socket_, nullptr, nullptr); }
    std::string url;

private:
    int socket_;
};

} // namespace

TEST_CASE("After the end of a request, the system does not have the delegate") {
    REQUIRE(watchDelegates());
    const bool isCancelled = GENERATE(true, false);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) {
        const Listener listener;
        CancelToken token;
        std::thread server([&] {
            const int client = listener.accept();
            if (isCancelled) {
                token.cancel();
            } else {
                char request[4096];
                CHECK(::read(client, request, sizeof request) > 0);
                const std::string answer = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}";
                CHECK(::write(client, answer.data(), answer.size()) > 0);
            }
            char byte = 0;
            while (::read(client, &byte, 1) > 0) { // until the system closes the connection
            }
            ::close(client);
        });
        const int before = destroyed;
        const auto response = UrlSessionTransport().send({"GET", listener.url, {}, {}}, [](auto) {}, token);
        CHECK(destroyed == before + 1);
        CHECK(response.status == (isCancelled ? 0 : 200));
        server.join();
    }
    // If the transport finds the end only by its limit of two seconds, this takes longer.
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
}
