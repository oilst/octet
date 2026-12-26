// The debug panel of the standalone app (F13): the list, the registers, the copies, and its window. The
// user sees no window.
#include "EditorTestSupport.h"
#include "FakeClock.h"
#include "FakeWindow.h"
#include "standalone/DebugWindow.h"
#include "ui/DebugPanel.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

const juce::KeyPress kFind('f', juce::ModifierKeys::commandModifier, 0);

struct OpenPanel {
    OpenPanel() {
        panel.onCopy = [this](const juce::String& text) { copied = text; };
        window.activate();
    }

    std::uint64_t begin(const std::string& prompt, RequestStep step = RequestStep::write) {
        ModelRequest request;
        request.system = "The instructions";
        request.schema = R"({"type":"object"})";
        request.prompt = prompt;
        request.model = "fake-model";
        const auto number = log->begin({step, 2, "Night Bass"}, provider, request);
        update();
        return number;
    }
    void finish(std::uint64_t number, const ModelAnswer& answer) {
        log->finish(number, provider, answer, false);
        update();
    }
    std::uint64_t add(const std::string& prompt, const std::string& answer) {
        const auto number = begin(prompt);
        finish(number, {answer, {}, {}});
        return number;
    }
    void update() { runMessages(0.3); } // the panel looks at the log five times each second

    juce::ListBox& list() { return *findAll<juce::ListBox>(panel).front(); }
    juce::String row(int index) { return list().getListBoxModel()->getNameForRow(index); }
    juce::TextEditor& field(bool isText) {
        for (auto* editor : findAll<juce::TextEditor>(panel))
            if (editor->isReadOnly() == isText)
                return *editor;
        FAIL("The field does not exist");
        return *findAll<juce::TextEditor>(panel).front();
    }
    juce::String text() { return field(true).getText(); }
    juce::String selectedText() { return field(true).getHighlightedText(); }
    juce::String matchCount() { return findAll<juce::Label>(panel).front()->getText(); }
    juce::String summary() { return findAll<TextBlock>(panel).back()->text(); }

    std::shared_ptr<RequestLog> log = std::make_shared<RequestLog>(FakeClock::now);
    FakeProvider provider;
    DebugPanel panel{log};
    FakeWindow window{panel};
    juce::String copied;
};

} // namespace

TEST_CASE("The empty debug panel tells what it shows (F13)") {
    OpenPanel open;
    auto& text = *findAll<TextBlock>(open.panel).front();
    CHECK(isVisibleIn(open.panel, text));
    CHECK(text.text() == "GrooveLM shows the next requests to the model here. It keeps the last 50 requests "
                         "until you quit.");
    CHECK(findButton(open.panel, "Clear") == nullptr);
    open.add("Write a bass", "{}");
    CHECK_FALSE(isVisibleIn(open.panel, text));
    CHECK(open.text() == "Write a bass");
    click(open.panel, "Clear");
    CHECK(isVisibleIn(open.panel, text));
}

TEST_CASE("The panel shows requests from before it opened, with the newest at the top (F13)") {
    OpenPanel first;
    first.add("one", "{}");
    first.add("two", "{}");
    DebugPanel later(first.log);
    auto& list = *findAll<juce::ListBox>(later).front();
    CHECK(list.getListBoxModel()->getNumRows() == 2);
    CHECK(list.getSelectedRow() == 0);
    for (auto* editor : findAll<juce::TextEditor>(later))
        if (editor->isReadOnly())
            CHECK(editor->getText() == "two");
}

TEST_CASE("A row has the time, the track, the step, the model, the duration and the result (F13)") {
    OpenPanel open;
    const auto number = open.begin("Write a bass", RequestStep::repair);
    FakeClock::moveSeconds(4.0);
    const auto time = timeText(*open.log->entries().front());
    CHECK(time.length() == 8);
    CHECK(open.row(0) == time + ", Track 2, Repair, Fake Model, 4.0 s, Working");
    FakeClock::moveSeconds(8.4);
    CHECK(open.row(0) == time + ", Track 2, Repair, Fake Model, 12.4 s, Working"); // it counts
    open.finish(number, {{}, "No network", "other-model"});
    FakeClock::moveSeconds(5.0);
    CHECK(open.row(0) == time + ", Track 2, Repair, other-model, 12.4 s, Error");
    CHECK(open.list().getListBoxModel()->getTooltipForRow(0) == "Night Bass\nother-model");
}

TEST_CASE("While a request works, its row gets a new picture (F13)") {
    OpenPanel open;
    const auto number = open.begin("Write a bass");
    open.window.repainted.clear();
    open.update();
    CHECK_FALSE(open.window.repainted.isEmpty());
    open.finish(number, {"{}", {}, {}});
    open.window.repainted.clear();
    open.update();
    CHECK(open.window.repainted.isEmpty());
}

TEST_CASE("Only a selection of the newest request follows the next one (F13)") {
    OpenPanel open;
    open.add("one", "{}");
    open.add("two", "{}");
    CHECK(open.text() == "two");
    open.list().grabKeyboardFocus();
    open.window.press(juce::KeyPress::downKey);
    CHECK(open.text() == "one");
    open.add("three", "{}");
    CHECK(open.text() == "one");
    CHECK(open.list().getSelectedRow() == 2);
    open.window.press(juce::KeyPress::upKey);
    open.window.press(juce::KeyPress::upKey);
    CHECK(open.text() == "three");
    open.add("four", "{}");
    CHECK(open.text() == "four");
    CHECK(open.list().getSelectedRow() == 0);
}

TEST_CASE("If the selected request leaves the log, the newest one gets the selection (F13)") {
    OpenPanel open;
    open.add("one", "{}");
    open.add("two", "{}");
    open.list().selectRow(1);
    for (int i = 0; i < 50; ++i)
        open.log->begin({}, open.provider, {});
    open.update();
    CHECK(open.list().getSelectedRow() == 0);
    CHECK(open.text().isEmpty());
}

TEST_CASE("The registers show the parts of the request (F13)") {
    OpenPanel open;
    const auto number = open.begin("Write a bass");
    CHECK(findButton(open.panel, "Prompt")->getToggleState());
    CHECK(open.text() == "Write a bass");
    click(open.panel, "Instructions");
    CHECK(findButton(open.panel, "Instructions")->getToggleState());
    CHECK_FALSE(findButton(open.panel, "Prompt")->getToggleState());
    CHECK(open.text() == "The instructions");
    click(open.panel, "Format");
    CHECK(open.text() == "{\n  \"type\": \"object\"\n}");
    click(open.panel, "Error");
    CHECK(open.text() == "No error");
    click(open.panel, "Answer");
    CHECK(open.text().isEmpty());
    CHECK_FALSE(findButton(open.panel, "Copy")->isEnabled());

    open.finish(number, {R"({"title":"Bass"})", {}, {}}); // the open register gets the answer
    CHECK(open.text() == "{\n  \"title\": \"Bass\"\n}");
    CHECK(findButton(open.panel, "Copy")->isEnabled());
    open.add("again", "This is not JSON.");
    CHECK(open.text() == "This is not JSON."); // the register stays
    open.finish(open.begin("again"), {{}, "No network", {}});
    CHECK(open.text().isEmpty());
    click(open.panel, "Error");
    CHECK(open.text() == "No network");
}

TEST_CASE("One line tells the provider, the model and the lengths (F13)") {
    OpenPanel open;
    open.add("B\xc3\xa4ss", "{}");
    CHECK(open.summary() ==
          "Fake provider | Fake Model | Instructions 16 | Prompt 4 | Answer 2 characters");
    ModelRequest request;
    request.clip = std::make_shared<AudioClip>(AudioClip{std::string(44 + 88200 * 30, '\0')});
    open.log->begin({}, open.provider, request);
    open.update();
    CHECK(open.summary() == "Fake provider | Default model | Instructions 0 | Prompt 0 | "
                            "Answer 0 characters | Audio 30.0 s");
}

TEST_CASE("Copy copies the open register, and Copy all the complete request (F13)") {
    OpenPanel open;
    const auto number = open.begin("Use ``` and\n```` in a text");
    FakeClock::moveSeconds(1.5);
    open.finish(number, {R"({"a":1})", {}, {}});
    click(open.panel, "Copy");
    CHECK(open.copied == "Use ``` and\n```` in a text");
    click(open.panel, "Format");
    click(open.panel, "Copy");
    CHECK(open.copied == "{\n  \"type\": \"object\"\n}");
    click(open.panel, "Copy all");
    CHECK(open.copied == "# Request of " + timeText(*open.log->entries().front()) +
                             "\n\n- Track: 2, \"Night Bass\"\n- Step: Write\n- Provider: Fake provider\n"
                             "- Model: Fake Model\n- Duration: 1.5 s\n- Result: Answer\n"
                             "\n## Prompt\n\n`````\nUse ``` and\n```` in a text\n`````\n"
                             "\n## Instructions\n\n```\nThe instructions\n```\n"
                             "\n## Format\n\n```json\n{\n  \"type\": \"object\"\n}\n```\n"
                             "\n## Answer\n\n```json\n{\n  \"a\": 1\n}\n```\n"
                             "\n## Error\n\n```\nNo error\n```\n");
}

TEST_CASE("Clear keeps the requests that work (F13)") {
    OpenPanel open;
    const auto working = open.begin("working");
    open.add("done", "{}");
    click(open.panel, "Clear");
    CHECK(open.list().getListBoxModel()->getNumRows() == 1);
    CHECK(open.text() == "working");
    open.finish(working, {"{}", {}, {}});
    click(open.panel, "Clear");
    CHECK(open.log->entries().empty());
}

TEST_CASE("The panel shows a prompt with 60,000 characters completely (F13)") {
    OpenPanel open;
    std::string prompt;
    while (prompt.size() < 59'990)
        prompt += "A line of the prompt with the number " + std::to_string(prompt.size()) + "\n";
    prompt.resize(59'990, 'x');
    open.add(prompt + "\nThe end.", "{}");
    CHECK(open.text().length() == 59'999);
    CHECK(open.text().endsWith("The end."));
    auto& text = open.field(true);
    CHECK(text.getCaretPosition() == 0); // the first line is visible
    text.grabKeyboardFocus();
    open.window.press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
    CHECK(text.getCaretPosition() == 59'999);
    open.window.press(juce::KeyPress::leftKey,
                      juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier);
    CHECK(open.selectedText().isNotEmpty());
}

TEST_CASE("The panel cuts only a text with more than 300,000 characters, but not its copy (F13)") {
    OpenPanel open;
    const std::string line(99, 'x');
    std::string answer;
    while (answer.size() < 310'000)
        answer += line + "\n";
    open.add("Write a bass", answer);
    click(open.panel, "Answer");
    CHECK(open.text().length() < 300'100);
    CHECK(open.text().endsWith("[The text continues. Copy gives the complete text.]"));
    click(open.panel, "Copy");
    CHECK(open.copied == juce::String(answer));
}

TEST_CASE("A hostile answer does not become much longer in the panel (F13)") {
    OpenPanel open;
    const std::string answer = std::string(2'000'000, '[') + std::string(2'000'000, ']');
    open.add("Write a bass", answer);
    CHECK(textOf(*open.log->entries().front(), DebugRegister::answer).length() == 4'000'000);
}

TEST_CASE("The keys cannot change the text (F13)") {
    OpenPanel open;
    open.add("Write a bass", "{}");
    auto& text = open.field(true);
    text.grabKeyboardFocus();
    open.window.press('a', juce::ModifierKeys::commandModifier);
    CHECK(open.selectedText() == "Write a bass");
    for (const int key : {juce::KeyPress::backspaceKey, juce::KeyPress::deleteKey, juce::KeyPress::returnKey})
        open.window.press(key);
    CHECK(open.text() == "Write a bass");
}

TEST_CASE("Bytes that are not UTF-8 give a replacement character (F13)") {
    const auto replaced = juce::String::charToString(0xfffd);
    CHECK(readableText("a\xff\xc3(\xe2\x82") == "a" + replaced + replaced + "(" + replaced + replaced);
    CHECK(readableText(std::string_view("a\0b", 3)) == "a" + replaced + "b");
    CHECK(readableText("\xc3\xa4\xf0\x9f\x8e\xb5") == juce::String::fromUTF8("\xc3\xa4\xf0\x9f\x8e\xb5"));
    OpenPanel open;
    open.finish(open.begin("bad \xff prompt"), {"{\"a\":\"\xc3\"}", "bad \xf0 error", "bad \xfe model"});
    for (const auto* name : {"Prompt", "Answer", "Error"}) {
        click(open.panel, name);
        CHECK(open.text().containsChar(0xfffd));
    }
    click(open.panel, "Copy all");
    CHECK(open.copied.containsChar(0xfffd));
}

TEST_CASE("Command+F finds a text in the open register (F13)") {
    OpenPanel open;
    open.add(juce::CharPointer_UTF8("B\xc3\xa4ss, bass and BASS").getAddress(), "{\"bass\":1}");
    open.list().grabKeyboardFocus();
    open.window.press('f', juce::ModifierKeys::commandModifier);
    auto& find = open.field(false);
    REQUIRE(find.hasKeyboardFocus(true));
    find.setText("bass", juce::sendNotification);
    open.update();
    CHECK(open.matchCount() == "1 of 2");
    CHECK(open.selectedText() == "bass");
    open.window.press(juce::KeyPress::returnKey);
    CHECK(open.matchCount() == "2 of 2");
    CHECK(open.selectedText() == "BASS");
    open.window.press(juce::KeyPress::returnKey);
    CHECK(open.selectedText() == "bass"); // from the start again
    open.window.press(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier);
    CHECK(open.selectedText() == "BASS");

    find.setText("drum", juce::sendNotification);
    open.update();
    CHECK(open.matchCount() == "Not found");
    find.setText("bass", juce::sendNotification);
    click(open.panel, "Answer");
    CHECK(open.matchCount() == "1 of 1");
    CHECK(open.selectedText() == "bass");
    find.setText("", juce::sendNotification);
    open.update();
    CHECK(open.matchCount().isEmpty());
    find.grabKeyboardFocus();
    open.window.press(juce::KeyPress::escapeKey);
    CHECK(open.field(true).hasKeyboardFocus(true));
}

TEST_CASE("The window gives the keyboard to the panel at once (F13, U6)") {
    TemporaryFolder folder;
    juce::PropertiesFile settings(folder.folder.getChildFile("test.settings"),
                                  juce::PropertiesFile::Options());
    const auto log = std::make_shared<RequestLog>();
    const FakeProvider provider;
    const auto focused = [] { return juce::Component::getCurrentlyFocusedComponent(); };
    const auto key = [&](FakeWindow& window) {
        window.press('f', juce::ModifierKeys::commandModifier);
        return focused() != nullptr ? focused()->getTitle() : juce::String();
    };
    SECTION("With requests") {
        log->begin({}, provider, {});
        log->begin({}, provider, {});
        DebugWindow debugWindow(log, settings);
        FakeWindow window(debugWindow); // it takes the window from the screen
        window.activate();
        auto& list = *findAll<juce::ListBox>(debugWindow).front();
        CHECK(focused() == &list);
        window.press(juce::KeyPress::downKey);
        CHECK(list.getSelectedRow() == 1);
        CHECK(key(window) == "Find in the text");
    }
    SECTION("Before the first request") {
        DebugWindow debugWindow(log, settings);
        FakeWindow window(debugWindow);
        window.activate();
        CHECK(focused() == debugWindow.getContentComponent());
        CHECK(key(window) == "Debug panel"); // there is no text to find
        log->begin({}, provider, {});
        runMessages(0.3);
        CHECK(focused() == findAll<juce::ListBox>(debugWindow).front());
        CHECK(key(window) == "Find in the text");
    }
}

TEST_CASE("After Clear, the next request gives the keyboard to the list (F13, U6)") {
    OpenPanel open;
    open.add("one", "{}");
    findButton(open.panel, "Clear")->grabKeyboardFocus();
    open.window.press(juce::KeyPress::returnKey);
    REQUIRE(open.log->entries().empty());
    CHECK(open.panel.hasKeyboardFocus(false));
    open.add("two", "{}");
    CHECK(open.list().hasKeyboardFocus(false));
}

TEST_CASE("The list shows the keyboard focus (F13, U6)") {
    OpenPanel open;
    open.add("one", "{}");
    const auto corner = [&] { // the frame has two pixels
        const auto picture = open.list().createComponentSnapshot(open.list().getLocalBounds(), true, 1.0f);
        return picture.getPixelAt(1, picture.getHeight() / 2);
    };
    findButton(open.panel, "Clear")->grabKeyboardFocus();
    const auto without = corner();
    open.window.repainted.clear();
    open.list().grabKeyboardFocus();
    CHECK(corner() != without);
    CHECK(corner() == theme::accent);
    const auto area = open.window.getLocalArea(&open.list(), open.list().getLocalBounds());
    CHECK(open.window.repainted.containsRectangle(area));
    open.window.repainted.clear();
    findButton(open.panel, "Clear")->grabKeyboardFocus();
    CHECK(corner() == without);
    CHECK(open.window.repainted.containsRectangle(area));
}

TEST_CASE("The parts of the panel do not overlap (F13)") {
    const auto size = GENERATE(juce::Point<int>(DebugPanel::kMinimumWidth, DebugPanel::kMinimumHeight),
                               juce::Point<int>(DebugPanel::kDefaultWidth, DebugPanel::kDefaultHeight),
                               juce::Point<int>(1600, 1024));
    OpenPanel open;
    open.finish(open.begin("Write a bass"),
                {"{}", {}, "company-with-a-long-name/model-with-a-very-long-name-3.5-405b-instruct:free"});
    open.panel.setSize(size.x, size.y);
    auto& details = *open.list().getParentComponent();
    for (auto* first : details.getChildren()) {
        CAPTURE(first->getBounds().toString());
        CHECK(details.getLocalBounds().contains(first->getBounds()));
        CHECK_FALSE(first->getBounds().isEmpty());
        for (auto* second : details.getChildren())
            if (first != second)
                CHECK_FALSE(first->getBounds().intersects(second->getBounds()));
    }
}

TEST_CASE("The window frees its panel and keeps its size (F13)") {
    TemporaryFolder folder;
    juce::PropertiesFile settings(folder.folder.getChildFile("test.settings"),
                                  juce::PropertiesFile::Options());
    const auto log = std::make_shared<RequestLog>();
    auto window = std::make_unique<DebugWindow>(log, settings);
    CHECK_FALSE(window->isVisible());
    const juce::Component::SafePointer<juce::Component> panel = window->getContentComponent();
    REQUIRE(panel != nullptr);
    CHECK(panel->getWidth() == DebugPanel::kDefaultWidth);
    CHECK(panel->getHeight() == DebugPanel::kDefaultHeight);
    CHECK(dynamic_cast<OctetLookAndFeel*>(&panel->getLookAndFeel()) != nullptr);
    window->onClose = [&] { window = nullptr; };
    window->closeButtonPressed();
    CHECK(window == nullptr);
    CHECK(panel == nullptr);
    CHECK(log.use_count() == 1);

    // JUCE stores the size only while the window is on the screen, so the user can see through this one.
    window = std::make_unique<DebugWindow>(log, settings);
    window->setAlpha(0.0f);
    window->setVisible(true);
    window->setBounds(120, 130, 700, 500);
    window = nullptr;
    window = std::make_unique<DebugWindow>(log, settings);
    CHECK_FALSE(window->isVisible());
    CHECK(window->getPosition() == juce::Point<int>(120, 130));
    CHECK(window->getContentComponent()->getWidth() == 700);
    CHECK(window->getContentComponent()->getHeight() == 500);

    settings.setValue("debugWindow", "120 130 100 100");
    window = std::make_unique<DebugWindow>(log, settings);
    CHECK(window->getContentComponent()->getWidth() == DebugPanel::kMinimumWidth);
    CHECK(window->getContentComponent()->getHeight() == DebugPanel::kMinimumHeight);
}
