// HTTPS requests with the URL system of macOS, which uses the certificates and the proxy of the system.
#pragma once
#include "octet/http/HttpTransport.h"

namespace octet {

class UrlSessionTransport final : public HttpTransport {
public:
    HttpResponse send(const HttpRequest&, const std::function<void(std::string_view)>& onData,
                      CancelToken&) override;
};

} // namespace octet
