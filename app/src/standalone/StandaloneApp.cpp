// The standalone app (requirements D3, A1 to A4). It replaces the standard JUCE app, because that app has no
// session files and does not ask before changes are lost. The JUCE class StandalonePluginHolder still
// connects the plugin to the audio device and supplies the audio settings dialog.
#include "octet/agent/AgentAddress.h"
#include "plugin/PluginProcessor.h"
#include "standalone/AgentServer.h"
#include "standalone/DebugWindow.h"
#include "standalone/Recorder.h"
#include "standalone/SelfTest.h"
#include "standalone/SessionDocument.h"
#include "standalone/Splash.h"
#include "ui/Theme.h"
#include <juce_audio_utils/juce_audio_utils.h>
#if JUCE_MAC
#include "standalone/StopSignals.h"
#endif
// This header needs the module headers above.
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace octet {
namespace {

enum Command : juce::CommandID {
    newSession = 1,
    openExample,
    openSession,
    saveSessionFile,
    saveSessionAs,
    record,
    chooseRecordingsFolder,
    audioSettings,
    debugPanel
};

constexpr int kRecentMenuBase = 100;
constexpr int kTitleUpdatesPerSecond = 2;

} // namespace

/// The window with the editor of the plugin.
class MainWindow final : public juce::DocumentWindow {
public:
    MainWindow(juce::AudioProcessor& processor, juce::PropertiesFile& settings)
        : DocumentWindow("GrooveLM", theme::background, allButtons), processor_(processor),
          settings_(settings) {
        setUsingNativeTitleBar(true);
        if (auto* editor = processor.createEditorAndMakeActive()) {
            setResizable(editor->isResizable(), false);
            setContentNonOwned(editor, true);
            setConstrainer(nullptr);
            editor_.reset(editor);
        }
        limitToEditorSizes();
        centreWithSize(getWidth(), getHeight());
        restoreWindowStateFromString(settings_.getValue(kWindowKey));
        limitToEditorSizes();
        setVisible(true);
    }

    ~MainWindow() override {
        settings_.setValue(kWindowKey, getWindowStateAsString());
        clearContentComponent();
        if (editor_ != nullptr)
            processor_.editorBeingDeleted(editor_.get());
        editor_ = nullptr;
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    static constexpr const char* kWindowKey = "window";

    void limitToEditorSizes() {
        const auto border = getContentComponentBorder();
        const int x = border.getLeftAndRight();
        const int y = border.getTopAndBottom();
        setResizeLimits(theme::minimumWidth + x, theme::minimumHeight + y, theme::maximumWidth + x,
                        theme::maximumHeight + y);
    }

    juce::AudioProcessor& processor_;
    juce::PropertiesFile& settings_;
    std::unique_ptr<juce::AudioProcessorEditor> editor_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
};

class StandaloneApp final : public juce::JUCEApplication,
                            public juce::MenuBarModel,
                            private StandaloneShell,
                            private juce::Timer {
public:
    StandaloneApp() {
        juce::PropertiesFile::Options options;
        options.applicationName = "GrooveLM";
        options.folderName = "GrooveLM";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        properties_.setStorageParameters(options);
    }

    const juce::String getApplicationName() override { return "GrooveLM"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override {
        const bool isSelfTest = commandLine.contains(SelfTest::kOption);
        if (!isSelfTest) // a self-test must not start the tool of the user
            serveAgentTool();
        juce::Component::SafePointer<Splash> splash;
        if (!isSelfTest)
            splash = new Splash("Version " + getApplicationVersion()); // JUCE deletes it
        auto* settings = properties_.getUserSettings();
        holder_ = std::make_unique<juce::StandalonePluginHolder>(settings, false);
        processor_ = dynamic_cast<PluginProcessor*>(holder_->processor.get());
        if (processor_ == nullptr) {
            quit();
            return;
        }
        document_ = std::make_unique<SessionDocument>(*processor_, *settings);
        recorder_ = std::make_unique<Recorder>(*processor_, *settings, [this] { return document_->name(); });
        recorder_->onStateChange = [this] { commands_.commandStatusChanged(); };
        document_->beforeSessionChange = [this] { recorder_->interrupt(CaptureEnd::sessionChanged); };
        processor_->setShell(this);
        processor_->gate().edit([this](SessionController& c) { c.setRequestLog(requestLog_); });
        commands_.registerAllCommandsForTarget(this);

        const auto argument = commandLine.replace(SelfTest::kOption, "").trim().unquoted();
        if (juce::File::isAbsolutePath(argument) && juce::File(argument).existsAsFile())
            document_->open(juce::File(argument));
        else
            document_->restoreLastSession();

        window_ = std::make_unique<MainWindow>(*processor_, *settings);
        window_->addKeyListener(commands_.getKeyMappings());
#if JUCE_MAC
        setMacMainMenu(this);
#endif
        startTimerHz(kTitleUpdatesPerSecond);
        updateTitle();
        if (splash != nullptr)
            splash->finish();
        if (isSelfTest)
            selfTest_ = std::make_unique<SelfTest>(*processor_, [this](int exitCode) {
                setApplicationReturnValue(exitCode);
                quit();
            });
    }

    void shutdown() override {
        stopTimer();
        if (recorder_ != nullptr)
            recorder_->close(); // first, because the file must be complete before the audio stops
        selfTest_ = nullptr;
#if JUCE_MAC
        setMacMainMenu(nullptr);
#endif
        debugWindow_ = nullptr;
        window_ = nullptr;
        chooser_ = nullptr;
        document_ = nullptr;
        recorder_ = nullptr;
        if (processor_ != nullptr)
            processor_->setShell(nullptr);
        processor_ = nullptr;
        holder_ = nullptr;
        properties_.saveIfNeeded();
        connection_ = nullptr; // stops the agent tools
#if JUCE_MAC
        stopSignals_ = nullptr; // last, because a signal must not interrupt the end of the tools
#endif
    }

    void systemRequestedQuit() override {
        if (document_ == nullptr)
            quit();
        else
            document_->askToSaveThen([] { quit(); });
    }

    // --- commands ---
    void getAllCommands(juce::Array<juce::CommandID>& commands) override {
        JUCEApplication::getAllCommands(commands);
        commands.addArray({newSession, openExample, openSession, saveSessionFile, saveSessionAs, record,
                           chooseRecordingsFolder, audioSettings, debugPanel});
    }

    void getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info) override {
        const auto describe = [&info](const char* name, const char* description, int key,
                                      int extraModifiers = 0) {
            info.setInfo(name, description, "Session", 0);
            if (key != 0)
                info.addDefaultKeypress(key, juce::ModifierKeys::commandModifier | extraModifiers);
        };
        switch (id) {
        case newSession:
            describe("New", "Starts a session with one empty track", 'N');
            break;
        case openExample:
            describe("Open the example session", "Opens four example tracks", 0);
            break;
        case openSession:
            describe("Open...", "Opens a session file", 'O');
            break;
        case saveSessionFile:
            describe("Save", "Saves the session", 'S');
            break;
        case saveSessionAs:
            describe("Save as...", "Saves the session in a new file", 'S', juce::ModifierKeys::shiftModifier);
            break;
        case record: {
            const auto state = recording().state;
            describe(state == RecordingView::State::ready     ? "Record"
                     : state == RecordingView::State::waiting ? "Cancel recording"
                                                              : "Stop recording",
                     "Records full bars to a WAV file", 'R');
            info.setActive(state != RecordingView::State::ending && state != RecordingView::State::saving);
            break;
        }
        case chooseRecordingsFolder:
            describe("Folder for recordings...", "Selects the folder for the next recordings", 0);
            break;
        case audioSettings:
            describe("Audio settings...", "Selects the audio device, sample rate and buffer size", ',');
            break;
        case debugPanel:
            describe("Debug panel", "Shows the last requests to the model and their answers", 'D',
                     juce::ModifierKeys::shiftModifier);
            info.setTicked(debugWindow_ != nullptr);
            break;
        default:
            JUCEApplication::getCommandInfo(id, info);
            break;
        }
    }

    bool perform(const InvocationInfo& info) override {
        switch (info.commandID) {
        case newSession:
            document_->createNew();
            break;
        case openExample:
            document_->openExample();
            break;
        case openSession:
            document_->chooseAndOpen();
            break;
        case saveSessionFile:
            document_->save();
            break;
        case saveSessionAs:
            document_->saveAs();
            break;
        case record:
            toggleRecording();
            break;
        case chooseRecordingsFolder:
            chooseFolder();
            break;
        case audioSettings:
            holder_->showAudioSettingsDialog();
            break;
        case debugPanel:
            toggleDebugPanel();
            break;
        default:
            return JUCEApplication::perform(info);
        }
        return true;
    }

    // --- menus ---
    juce::StringArray getMenuBarNames() override { return {"File"}; }
    juce::PopupMenu getMenuForIndex(int, const juce::String&) override { return makeMenu(); }
    void menuItemSelected(int, int) override {} // each item has its own action

private:
    /// The processor uses the same connection, because it is the shared one. The server starts only when the
    /// user selects the agent tool.
    void serveAgentTool() {
        const auto server = std::make_shared<AgentServer>(defaultAgentSocket());
        connection_ = ModelConnection::shared([server] { return server->ensure(); });
#if JUCE_MAC
        stopSignals_ = std::make_unique<StopSignals>([] { quit(); });
#endif
    }

    juce::PopupMenu createSessionMenu() override { return makeMenu(); }
    RecordingView recording() const override {
        return recorder_ != nullptr ? recorder_->view() : RecordingView();
    }
    void toggleRecording() override {
        if (recorder_ != nullptr)
            recorder_->toggle();
    }

    void toggleDebugPanel() {
        if (debugWindow_ != nullptr) {
            debugWindow_ = nullptr;
        } else {
            debugWindow_ = std::make_unique<DebugWindow>(requestLog_, *properties_.getUserSettings());
            debugWindow_->onClose = [this] { toggleDebugPanel(); };
            debugWindow_->addKeyListener(commands_.getKeyMappings());
            debugWindow_->setVisible(true);
            debugWindow_->toFront(true);
        }
        commands_.commandStatusChanged(); // the tick
    }

    void chooseFolder() {
        chooser_ =
            std::make_unique<juce::FileChooser>("Select the folder for recordings", recorder_->folder());
        chooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [this](const juce::FileChooser& chooser) {
                if (chooser.getResult() != juce::File() && recorder_ != nullptr)
                    recorder_->setFolder(chooser.getResult());
            });
    }

    juce::PopupMenu makeMenu() {
        juce::PopupMenu menu;
        menu.addCommandItem(&commands_, newSession);
        menu.addCommandItem(&commands_, openExample);
        menu.addCommandItem(&commands_, openSession);
        menu.addSubMenu("Open a recent session", makeRecentMenu());
        menu.addSeparator();
        menu.addCommandItem(&commands_, saveSessionFile);
        menu.addCommandItem(&commands_, saveSessionAs);
        menu.addSeparator();
        menu.addCommandItem(&commands_, record);
        menu.addCommandItem(&commands_, chooseRecordingsFolder);
        menu.addSeparator();
        menu.addCommandItem(&commands_, audioSettings);
        menu.addCommandItem(&commands_, debugPanel);
        return menu;
    }

    juce::PopupMenu makeRecentMenu() {
        juce::PopupMenu menu;
        const auto& recent = document_->recentFiles();
        for (int i = 0; i < recent.getNumFiles(); ++i) {
            const auto file = recent.getFile(i);
            juce::PopupMenu::Item item(file.getFileNameWithoutExtension());
            item.setID(kRecentMenuBase + i);
            item.setAction([this, file] {
                if (document_ != nullptr)
                    document_->open(file);
            });
            menu.addItem(std::move(item));
        }
        if (recent.getNumFiles() == 0)
            menu.addItem("No recent sessions", false, false, nullptr);
        return menu;
    }

    void timerCallback() override { updateTitle(); }

    void updateTitle() {
        if (window_ == nullptr)
            return;
        window_->setName("GrooveLM - " + document_->name() +
                         (document_->hasUnsavedChanges() ? " (not saved)" : ""));
    }

    juce::ApplicationProperties properties_;
    juce::ApplicationCommandManager commands_;
    std::shared_ptr<ModelConnection> connection_; // with the server for the agent tool
#if JUCE_MAC
    std::unique_ptr<StopSignals> stopSignals_;
#endif
    std::unique_ptr<juce::StandalonePluginHolder> holder_;
    PluginProcessor* processor_ = nullptr; // owned by holder_
    std::unique_ptr<Recorder> recorder_;
    std::unique_ptr<SessionDocument> document_;
    std::unique_ptr<juce::FileChooser> chooser_; // for the folder of the recordings
    std::unique_ptr<MainWindow> window_;
    const std::shared_ptr<RequestLog> requestLog_ = std::make_shared<RequestLog>();
    std::unique_ptr<DebugWindow> debugWindow_; // null: the debug panel is closed
    std::unique_ptr<SelfTest> selfTest_;
};

} // namespace octet

JUCE_CREATE_APPLICATION_DEFINE(octet::StandaloneApp)
