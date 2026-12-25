// The API keys in the login keychain of macOS (requirement M5).
#pragma once
#include "octet/http/KeyStore.h"

namespace octet {

/// One item for one service. Plugins in different hosts share the item. macOS connects an item with the
/// program that wrote it, so it asks the user for permission when a different host reads the key.
class Keychain final : public KeyStore {
public:
    /// `service` is a part of the name of the item and must not change. `label` is for the user.
    Keychain(std::string service, std::string label);
    ApiKey read() override;
    std::string write(const std::string& key) override;
    std::string remove() override;

private:
    const std::string service_;
    const std::string label_;
};

} // namespace octet
