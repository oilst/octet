// GrooveLM Companion (requirement M2): runs the agent tool of the user for the plugin, because a plugin must
// not start a process. It has a small window and an icon in the menu bar.
//
// Options for developers and tests:
//     --socket PATH       a different socket, so that the real one stays free
//     --tool EXECUTABLE   a different program instead of the installed tool
//     --self-test         no window: asks the server as the plugin does, prints a result and quits
//     --snapshot FILE     no window: writes a picture of the window to a PNG file and quits
// The last two need --socket and --tool, so that a test can never use the tool or the socket of the user.
#include "BrandMark.h"
#include "CompanionHost.h"
#include "CompanionView.h"
#include "SelfTest.h"
#if JUCE_MAC
#include "StopSignals.h"
#endif
#include "menu_bar_name.h"
#include "octet/agent/CompanionAddress.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"
#include <iostream>
#include <juce_gui_extra/juce_gui_extra.h>

namespace octet {
namespace {

constexpr int kUpdatesPerSecond = 4;
constexpr int kUpdatesPerRetry = 3 * kUpdatesPerSecond;
constexpr int kWrongUse = 2;

enum Command : juce::CommandID { showWindow = 1, closeWindow, checkAgain };

struct Options {
    juce::String socket;
    juce::String tool;
    juce::String snapshot;
    bool isSelfTest = false;
    juce::String problem;

    bool hasWindow() const { return !isSelfTest && snapshot.isEmpty(); }
};

Options readOptions(const juce::StringArray& arguments) {
    Options options;
    for (int i = 0; i < arguments.size(); ++i) {
        const juce::String argument = arguments[i].unquoted();
        const auto readValue = [&](juce::String& value) {
            value = arguments[++i].unquoted(); // empty after the last argument
            if (value.isEmpty())
                options.problem = argument + " needs a value.";
        };
        if (argument == "--socket")
            readValue(options.socket);
        else if (argument == "--tool")
            readValue(options.tool);
        else if (argument == "--snapshot")
            readValue(options.snapshot);
        else if (argument == "--self-test")
            options.isSelfTest = true;
        // macOS can add its own arguments, so an unknown one is not a problem.
    }
    if (!options.hasWindow() && (options.socket.isEmpty() || options.tool.isEmpty()))
        options.problem = "--self-test and --snapshot need --socket and --tool.";
    return options;
}

/// macOS uses only the shape of the image, and gives it the colour of the menu bar.
juce::Image makeMenuBarImage() {
    constexpr int size = 40; // for 20 points on a screen with a high resolution
    juce::Image image(juce::Image::ARGB, size, size, true);
    juce::Graphics g(image);
    drawBrandMark(g, image.getBounds().toFloat().reduced(4.0f), [](int) { return juce::Colours::black; });
    return image;
}

class MenuBarIcon final : public juce::SystemTrayIconComponent {
public:
    explicit MenuBarIcon(std::function<juce::PopupMenu()> makeMenu) : makeMenu_(std::move(makeMenu)) {
        const auto image = makeMenuBarImage();
        setIconImage(image, image);
        setIconTooltip("GrooveLM Companion");
#if JUCE_MAC
        nameMenuBarItem(getNativeHandle(), "GrooveLM Companion");
#endif
    }
    void mouseDown(const juce::MouseEvent&) override {
#if JUCE_MAC
        showDropdownMenu(makeMenu_());
#else
        makeMenu_().showMenuAsync({});
#endif
    }

private:
    std::function<juce::PopupMenu()> makeMenu_;
};

class CompanionWindow final : public juce::DocumentWindow {
public:
    CompanionWindow(CompanionView& view, std::function<void()> onClose)
        : DocumentWindow("GrooveLM Companion", theme::background, minimiseButton | closeButton),
          onClose_(std::move(onClose)) {
        setUsingNativeTitleBar(true);
        setContentNonOwned(&view, true); // the window follows the size of the view
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
    }
    ~CompanionWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { onClose_(); }

private:
    std::function<void()> onClose_;
};

} // namespace

class CompanionApp final : public juce::JUCEApplication, private juce::MenuBarModel, private juce::Timer {
public:
    CompanionApp() : options_(readOptions(getCommandLineParameterArray())) {}

    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    /// One instance only. A test must run while the user has the real one open.
    bool moreThanOneInstanceAllowed() override {
        return options_.socket.isNotEmpty() || !options_.hasWindow();
    }
    void anotherInstanceStarted(const juce::String&) override { openWindow(); }

    void initialise(const juce::String&) override {
        if (options_.problem.isNotEmpty()) {
            std::cerr << options_.problem << std::endl;
            endWith(kWrongUse);
            return;
        }
        const std::string socket =
            options_.socket.isEmpty() ? defaultCompanionSocket() : options_.socket.toStdString();
        host_ = std::make_unique<CompanionHost>(socket, options_.tool.toStdString());
#if JUCE_MAC
        stopSignals_ = std::make_unique<StopSignals>([this] {
            if (!options_.hasWindow())
                setApplicationReturnValue(1); // there is no result
            systemRequestedQuit();
        });
#endif
        if (options_.isSelfTest) {
            selfTest_ =
                std::make_unique<SelfTest>(*host_, socket, [this](int exitCode) { endWith(exitCode); });
            return;
        }
        juce::LookAndFeel::setDefaultLookAndFeel(&look_);
        view_ = std::make_unique<CompanionView>();
        view_->onCheck = [this] { check(); };
        view_->onQuit = [this] { systemRequestedQuit(); };
        view_->onHeightChanged = [this] { view_->setSize(CompanionView::kWidth, view_->preferredHeight()); };
        if (options_.hasWindow())
            openInterface();
        check();
        startTimerHz(kUpdatesPerSecond);
    }

    void shutdown() override {
        stopTimer();
        // The user must see at once that the app ends, because the tools can need a moment to stop.
        menuBarIcon_ = nullptr;
#if JUCE_MAC
        if (window_ != nullptr)
            setMacMainMenu(nullptr);
#endif
        window_ = nullptr;
        view_ = nullptr;
        selfTest_ = nullptr;
        host_ = nullptr;
#if JUCE_MAC
        stopSignals_ = nullptr; // last, because a signal must not interrupt the end of the tools
#endif
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    // --- commands ---
    void getAllCommands(juce::Array<juce::CommandID>& commands) override {
        JUCEApplication::getAllCommands(commands);
        commands.addArray({showWindow, closeWindow, checkAgain});
    }
    void getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info) override {
        const auto describeCommand = [&info](const char* name, const char* description, int key) {
            info.setInfo(name, description, "Window", 0);
            if (key != 0)
                info.addDefaultKeypress(key, juce::ModifierKeys::commandModifier);
        };
        switch (id) {
        case showWindow:
            describeCommand("Show window", "Shows the state of GrooveLM Companion", 0);
            break;
        case closeWindow:
            describeCommand("Close window", "GrooveLM Companion continues in the menu bar", 'W');
            break;
        case checkAgain:
            describeCommand("Check again", "Looks for the tool and its sign-in", 'R');
            break;
        default:
            JUCEApplication::getCommandInfo(id, info);
            break;
        }
    }
    bool perform(const InvocationInfo& info) override {
        switch (info.commandID) {
        case showWindow:
            openWindow();
            return true;
        case closeWindow:
            hideWindow();
            return true;
        case checkAgain:
            check();
            return true;
        default:
            return JUCEApplication::perform(info);
        }
    }

private:
    void endWith(int exitCode) {
        setApplicationReturnValue(exitCode);
        quit();
    }

    // --- menus ---
    juce::StringArray getMenuBarNames() override { return {"Window"}; }
    juce::PopupMenu getMenuForIndex(int, const juce::String&) override {
        juce::PopupMenu menu;
        for (const juce::CommandID id : {showWindow, closeWindow, checkAgain})
            menu.addCommandItem(&commands_, id);
        return menu;
    }
    void menuItemSelected(int, int) override {} // each item has its own action

    juce::PopupMenu makeIconMenu() {
        juce::PopupMenu menu;
        menu.addItem("GrooveLM Companion: " + describe(host_->state()).summary, false, false, nullptr);
        menu.addSeparator();
        menu.addItem("Show window", [this] { openWindow(); });
        menu.addItem("Check again", [this] { check(); });
        menu.addSeparator();
        menu.addItem("Quit", [this] { systemRequestedQuit(); });
        return menu;
    }

    // --- window ---
    void openInterface() {
        window_ = std::make_unique<CompanionWindow>(*view_, [this] { hideWindow(); });
        commands_.registerAllCommandsForTarget(this);
        window_->addKeyListener(commands_.getKeyMappings());
#if JUCE_MAC
        setMacMainMenu(this); // JUCE runs the actions of the menu bar icon only if there is a main menu
#endif
        menuBarIcon_ = std::make_unique<MenuBarIcon>([this] { return makeIconMenu(); });
        openWindow();
    }

    void openWindow() {
        if (window_ == nullptr)
            return;
#if JUCE_MAC
        juce::Process::setDockIconVisible(true);
#endif
        window_->setVisible(true);
        window_->setMinimised(false);
        juce::Process::makeForegroundProcess();
        window_->toFront(true);
    }

    void hideWindow() {
        if (window_ == nullptr)
            return;
        window_->setVisible(false);
#if JUCE_MAC
        juce::Process::setDockIconVisible(false);
        juce::Process::hide(); // the app before becomes active again
#endif
    }

    // --- state ---
    void check() {
        host_->check();
        update();
    }

    void update() {
        const CompanionState state = host_->state(); // returns at once
        view_->setState(state);
        if (options_.snapshot.isNotEmpty() && !state.isChecking)
            endWith(writeSnapshot() ? 0 : 1);
    }

    void timerCallback() override {
        update();
        // The user can quit the standalone app at any time. A plugin then needs the server of this app.
        if (host_->state().isServedElsewhere && ++updatesElsewhere_ % kUpdatesPerRetry == 0)
            host_->tryToTakeOver();
        // If the user opens the app again in the Finder, macOS only activates the one that runs.
        const bool isActive = juce::Process::isForegroundProcess();
        if (isActive && !wasActive_ && window_ != nullptr && !window_->isVisible())
            openWindow();
        wasActive_ = isActive;
    }

    bool writeSnapshot() {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(options_.snapshot);
        const auto image = view_->createComponentSnapshot(view_->getLocalBounds(), true, 2.0f);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
    }

    const Options options_;
    OctetLookAndFeel look_;
    juce::ApplicationCommandManager commands_;
    std::unique_ptr<CompanionHost> host_;
    std::unique_ptr<CompanionView> view_;
    std::unique_ptr<CompanionWindow> window_;
    std::unique_ptr<MenuBarIcon> menuBarIcon_;
    std::unique_ptr<SelfTest> selfTest_;
#if JUCE_MAC
    std::unique_ptr<StopSignals> stopSignals_;
#endif
    bool wasActive_ = false;
    int updatesElsewhere_ = 0;
};

} // namespace octet

START_JUCE_APPLICATION(octet::CompanionApp)
