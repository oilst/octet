#include "octet/macos/Keychain.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <utility>

namespace octet {
namespace {

NSString* toText(const std::string& text) {
    return @(text.c_str());
}

NSMutableDictionary* makeQuery(const std::string& service) {
    return [@{
        (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService : toText("ch.octet.rack." + service),
        (__bridge id)kSecAttrAccount : @"api-key"
    } mutableCopy];
}

bool isRefused(OSStatus status) {
    return status == errSecUserCanceled || status == errSecAuthFailed || status == errSecInteractionNotAllowed;
}

std::string describe(OSStatus status) {
    if (isRefused(status))
        return "macOS did not permit the access to the API key in the keychain. Try again, and select Allow.";
    NSString* reason = CFBridgingRelease(SecCopyErrorMessageString(status, nullptr));
    std::string text = "The keychain has a problem (" + std::to_string(status) + ").";
    if (reason != nil)
        text += std::string(" Reason: ") + reason.UTF8String;
    return text;
}

} // namespace

Keychain::Keychain(std::string service, std::string label)
    : service_(std::move(service)), label_(std::move(label)) {}

ApiKey Keychain::read() {
    @autoreleasepool {
        NSMutableDictionary* query = makeQuery(service_);
        query[(__bridge id)kSecReturnData] = @YES;
        query[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
        CFTypeRef found = nullptr;
        const OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &found);
        if (status == errSecItemNotFound)
            return {};
        if (isRefused(status)) // GrooveLM does not ask again by itself, so the user must start it
            return {{},
                    "macOS did not permit the access to the API key in the keychain. Open the model settings, "
                    "click Check again, and select Allow."};
        if (status != errSecSuccess)
            return {{}, describe(status)};
        NSData* data = CFBridgingRelease(found);
        return {std::string(static_cast<const char*>(data.bytes), data.length), {}};
    }
}

std::string Keychain::write(const std::string& key) {
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:key.data() length:key.size()];
        NSDictionary* value = @{(__bridge id)kSecValueData : data};
        OSStatus status =
            SecItemUpdate((__bridge CFDictionaryRef)makeQuery(service_), (__bridge CFDictionaryRef)value);
        if (status == errSecItemNotFound) {
            NSMutableDictionary* item = makeQuery(service_);
            item[(__bridge id)kSecValueData] = data;
            item[(__bridge id)kSecAttrLabel] = toText(label_);
            status = SecItemAdd((__bridge CFDictionaryRef)item, nullptr);
        }
        return status == errSecSuccess ? std::string() : describe(status);
    }
}

std::string Keychain::remove() {
    @autoreleasepool {
        const OSStatus status = SecItemDelete((__bridge CFDictionaryRef)makeQuery(service_));
        return status == errSecSuccess || status == errSecItemNotFound ? std::string() : describe(status);
    }
}

} // namespace octet
