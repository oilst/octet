// The limits of the history that a session cannot show, with a private header.
#include "../../core/src/edit_history.h"
#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace octet;

namespace {

struct RemovedNumber {
    int number = 0;
};
using History = EditHistory<RemovedNumber>;

/// The numbers of the removed tracks, the newest one first.
std::vector<int> takeAll(History& history) {
    std::vector<int> numbers;
    while (const auto removed = history.takeRemovedTrack())
        numbers.push_back(removed->number);
    return numbers;
}

} // namespace

TEST_CASE("The history keeps the last 16 removed tracks (T2)") {
    History history;
    for (int i = 0; i < 20; ++i)
        history.add(RemovedNumber{i});
    const std::vector<int> numbers = takeAll(history);
    REQUIRE(numbers.size() == 16);
    CHECK(numbers.front() == 19);
    CHECK(numbers.back() == 4);
}

TEST_CASE("The history has 100 entries, also with removed tracks (F6)") {
    History history;
    history.add(RemovedNumber{1});
    for (int i = 0; i < 99; ++i)
        history.add(OtherBars{i % 4 + 1});
    CHECK(history.hasRemovedTrack());
    history.add(OtherBars{4});
    CHECK_FALSE(history.hasRemovedTrack());
    int entries = 0;
    while (history.takeUndo([](const auto&) { return true; }))
        ++entries;
    CHECK(entries == 100);
}
