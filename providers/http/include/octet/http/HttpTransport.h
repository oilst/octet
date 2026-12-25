// How the API providers send HTTPS requests. The app gives an implementation; tests give a fake one.
#pragma once
#include "octet/core/CancelToken.h"
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace octet {

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};

struct HttpResponse {
    int status = 0;    // 0: there was no answer, and `error` has the reason
    std::string error; // for the user, in a full sentence
    /// Names in lower case.
    std::vector<std::pair<std::string, std::string>> headers;
};

class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    /// Blocks until the answer is complete. Calls onData for each piece of the body as it arrives, also if
    /// the status is an error. Returns soon after token.cancel(), with the status 0. Different threads can
    /// call it at the same time. It never throws. It does not follow a redirect to a different host, because
    /// the headers contain the key. onData can cancel the token, because the answer is too large. So do not
    /// call onData with a lock that the function in the Scope of the token needs.
    virtual HttpResponse send(const HttpRequest&, const std::function<void(std::string_view)>& onData,
                              CancelToken&) = 0;
};

} // namespace octet
