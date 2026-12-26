// Base64 for the clips in a JSON text (F5).
#include "octet/core/Base64.h"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

using namespace octet;

TEST_CASE("Base64 agrees with the examples of RFC 4648 (F5)") {
    const std::vector<std::pair<std::string, std::string>> examples{
        {"", ""},          {"f", "Zg=="},         {"fo", "Zm8="},        {"foo", "Zm9v"},
        {"foob", "Zm9vYg=="}, {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"}};
    for (const auto& [bytes, text] : examples) {
        CHECK(encodeBase64(bytes) == text);
        CHECK(decodeBase64(text) == bytes);
    }
}

TEST_CASE("Base64 keeps all bytes (F5)") {
    std::string bytes;
    for (int i = 0; i < 1000; ++i)
        bytes += static_cast<char>(i * 7 % 256);
    for (std::size_t size = bytes.size() - 3; size <= bytes.size(); ++size) {
        const std::string part = bytes.substr(0, size);
        const std::string text = encodeBase64(part);
        CHECK(text.size() == (size + 2) / 3 * 4);
        CHECK(decodeBase64(text) == part);
    }
    CHECK(encodeBase64("\xfb\xff\xfe") == "+//+");
}

TEST_CASE("A damaged base64 text has no bytes (F5)") {
    for (const char* text : {"Z", "Zg", "Zg=", "Zm9", "Zg==Zg==", "Zm9v\n", " Zm9v", "Zm-v", "Zm_v", "====",
                             "Z===", "Zg=v", "=m9v", "Zh==", "Zm9="}) {
        CAPTURE(text);
        CHECK_FALSE(decodeBase64(text));
    }
}

TEST_CASE("An error text loses the audio data and keeps its words (F5)") {
    const std::string data = encodeBase64(std::string(3000, '\x5A') + "\xFF\xFF\xFF");
    CHECK(withoutBase64("") == "");
    CHECK(withoutBase64("The file /private/var/folders/ab/T/octet does not exist.") ==
          "The file /private/var/folders/ab/T/octet does not exist.");
    CHECK(withoutBase64(data) == "[audio]");
    CHECK(withoutBase64(R"(Bad value {"data":")" + data + R"("}.)") == R"(Bad value {"data":"[audio]"}.)");
    CHECK(withoutBase64(data.substr(0, 71)) == data.substr(0, 71));
    CHECK(withoutBase64(data.substr(0, 72)) == "[audio]");
    std::string escaped; // as some programs write it into JSON
    for (int i = 0; i < 50; ++i)
        escaped += "abc\\/";
    CHECK(withoutBase64(escaped) == "[audio]");
}

TEST_CASE("The size of a base64 text is known before") {
    for (std::size_t size = 0; size < 10; ++size)
        CHECK(base64Size(size) == encodeBase64(std::string(size, 'x')).size());
}
