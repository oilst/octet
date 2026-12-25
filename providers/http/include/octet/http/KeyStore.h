// Where an API key is stored (requirement M5). The app uses the keychain of the system; tests use a fake one.
#pragma once
#include <string>

namespace octet {

/// What the store of the system answered.
struct ApiKey {
    std::string text;    // empty if there is no key
    std::string problem; // why the key could not be read, in full sentences, or empty
};

/// Keeps the key of one service. All functions can wait for a long time, because the system can ask the user
/// for permission. Do not call them on the message thread. Different threads can call them. They never throw.
class KeyStore {
public:
    virtual ~KeyStore() = default;
    virtual ApiKey read() = 0;
    /// Returns an empty text, or the problem in full sentences.
    virtual std::string write(const std::string& key) = 0;
    virtual std::string remove() = 0;
};

} // namespace octet
