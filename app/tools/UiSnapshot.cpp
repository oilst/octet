// octet_ui_snapshot: writes pictures of the editor to PNG files, without a window or a host.
//
//     octet_ui_snapshot folder [session.octet]
//
// Without a session file, the pictures show the example session. The pictures with a name show the states of
// the model. The connection to the model is a fake: the program never uses the network, the keychain or the
// settings of the user.
#include "FakeConnection.h"
#include "FakeWindow.h"
#include "octet/core/SessionCodec.h"
#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"
#include "ui/SidePanel.h"
#include "ui/Theme.h"
#include <CoreFoundation/CoreFoundation.h>
#include <functional>
#include <iostream>
#include <juce_audio_utils/juce_audio_utils.h>

namespace {

using octet::ConnectionState;
using octet::TrackPhase;
using octet::test::FakeApi;
using octet::test::FakeConnection;
using octet::test::FakeRouter;
using octet::test::FakeWindow;
using Route = octet::ModelConnection::Route;

constexpr int kBlockSize = 512;
constexpr double kSampleRate = 48000.0;
constexpr int kBlocks = 330; // about 3.5 seconds, so that the play line and the meters show something
constexpr double kPatienceSeconds = 20.0;
constexpr juce::Point<int> kSmallest{800, 512};
constexpr juce::Point<int> kDefault{octet::theme::defaultWidth, octet::theme::defaultHeight};
constexpr juce::Point<int> kLargest{1600, 1024};

/// Without a shell, the editor hides the buttons "Session" and "Record" of the standalone app.
class FakeShell final : public octet::StandaloneShell {
public:
    octet::RecordingView view;

private:
    juce::PopupMenu createSessionMenu() override { return {}; }
    octet::RecordingView recording() const override { return view; }
    void toggleRecording() override {}
};

const std::string kLongModelId =
    "company-with-a-long-name/model-with-a-very-long-name-3.5-405b-instruct:free";
const std::string kLongModelName =
    "Company With a Long Name: Model With a Very Long Name 3.5 405B Instruct (free)";

/// One editor with a fake connection.
class Stage {
public:
    explicit Stage(bool isSetUp) : fake(isSetUp) {
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
        processor = std::make_unique<octet::PluginProcessor>(
            fake.connection, fake.folder.getFile().getChildFile("Presets")); // never the folder of the user
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        processor->setPlayConfigDetails(0, 2, kSampleRate, kBlockSize);
        processor->prepareToPlay(kSampleRate, kBlockSize);
        processor->setShell(&shell);
    }
    ~Stage() {
        window_ = nullptr;
        if (editor_ != nullptr)
            processor->editorBeingDeleted(editor_.get());
        editor_ = nullptr;
        processor->setShell(nullptr);
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    void runTimers(double seconds) const { octet::test::runMessages(seconds); }
    /// Runs the timers until the condition is true.
    template <typename Condition> void waitFor(Condition condition) {
        const double end = CFAbsoluteTimeGetCurrent() + kPatienceSeconds;
        while (!condition()) {
            if (CFAbsoluteTimeGetCurrent() > end) {
                hasFailed = true;
                return;
            }
            runTimers(0.01);
        }
    }

    octet::Session session() const { return *octet::loadSession(processor->saveSessionText()).session; }
    std::uint64_t firstTrack() const { return session().tracks.front().id; }
    TrackPhase phase() const {
        auto phase = TrackPhase::empty;
        processor->gate().edit([&](auto& c) { phase = c.status(c.session().tracks.front().id).phase; });
        return phase;
    }
    void waitForPhase(TrackPhase wanted) {
        waitFor([&] { return phase() == wanted; });
    }
    void setPrompt(const std::string& text) {
        processor->editSession([&, id = firstTrack()](auto& c) { c.setPrompt(id, text); });
    }
    void generate() { processor->generate(firstTrack()); }
    void answerNames(const std::string& prompt, bool replaced) {
        fake.agent->answer(R"({"prompt":")" + prompt + R"(","replaced":)" + (replaced ? "true}" : "false}"));
    }
    void answerPart(const std::string& model = "fake-model-2") {
        fake.agent->answer(octet::writePart(session().tracks.front().versions.front().part, ""), model);
    }
    /// The first track has a version of the model and a mute, and both checkboxes for Adapt have a tick (F4).
    void adapt() {
        answerPart();
        generate();
        waitFor([&] { return session().tracks.front().versions.size() == 2; });
        waitForPhase(TrackPhase::ready);
        setPrompt("darker, less reverb");
        processor->editSession([id = firstTrack()](auto& c) { c.toggleStep(id, 0); });
        editor();
        runTimers(0.1);
        click("Keep composition");
    }
    void answerNewNotes() {
        auto part = session().tracks.front().current()->part;
        part.notes.pop_back();
        answerNames("darker, less reverb", false);
        fake.agent->answer(octet::writePart(part, ""), "fake-model-2");
    }
    /// Knob 4 of the part does nothing (K7).
    void answerPartWithSilentKnob() {
        auto part = session().tracks.front().current()->part;
        for (auto& section : part.code)
            section.text = juce::String(section.text).replace("kK4", "0.3").toStdString();
        fake.agent->answer(octet::writePart(part, ""), "fake-model-2");
    }
    /// Opens the window for the name of a preset (F3). `proposal` is the name in its field.
    void openPresetName(const juce::String& proposal) {
        auto& actions = dynamic_cast<octet::PluginEditor&>(editor()).actions();
        actions.onPresetSave(octet::makePreset(*session().tracks.front().current(),
                                               octet::PresetContent::patchAndComposition),
                             proposal, "Patch and composition of track 1");
        focusNameField();
    }
    /// A second program saves a preset of the second track with this name.
    void storePreset(const juce::String& name, octet::PresetContent content) {
        const auto preset = octet::makePreset(*session().tracks[1].current(), content);
        hasFailed |= !processor->presets().save(name, octet::writePreset(preset));
    }
    octet::ConnectionState modelState() const { return fake.connection->view().status.state; }
    /// OpenRouter is active and has as many models as in December 2026.
    void useRouter() {
        std::vector<octet::ModelChoice> models{{"anthropic/claude-opus-5.6", "Claude Opus 5.6"},
                                               {"anthropic/claude-sonnet-5.6", "Claude Sonnet 5.6"},
                                               {"anthropic/claude-haiku-5.5", "Claude Haiku 5.5"},
                                               {"anthropic/claude-fable-5.2", "Claude Fable 5.2"},
                                               {kLongModelId, kLongModelName, false}};
        for (int i = 1; i < 400; ++i)
            models.push_back(
                {"company/model-" + std::to_string(i), "Company: Model " + std::to_string(i), false});
        fake.router->setModels(std::move(models));
        fake.routerKeys->write(FakeRouter::kGoodKey);
        fake.connection->chooseRoute(Route::openRouter);
        editor();
        waitFor([&] { return modelState() == ConnectionState::connected; });
        openModelScreen("OpenRouter");
    }

    juce::AudioProcessorEditor& editor() {
        if (editor_ == nullptr)
            editor_.reset(processor->createEditorAndMakeActive());
        return *editor_;
    }
    /// Clicks the button with this text or accessible name.
    void click(const juce::String& name) {
        auto* button = findButton(editor(), name);
        hasFailed |= button == nullptr;
        if (button != nullptr)
            button->triggerClick(); // and not onClick, because a button can have a state
        runTimers(0.2);
    }
    /// Gives the keyboard focus to the button with this text or accessible name.
    void focus(const juce::String& name) {
        auto* button = findButton(editor(), name);
        if (window_ == nullptr)
            window_ = std::make_unique<FakeWindow>(editor());
        window_->activate();
        if (button != nullptr)
            button->grabKeyboardFocus();
        hasFailed |= button == nullptr || !button->hasKeyboardFocus(false);
    }
    void focusNameField() {
        if (window_ == nullptr)
            window_ = std::make_unique<FakeWindow>(editor());
        window_->activate();
        for (auto* child : editor().getChildren())
            if (dynamic_cast<octet::PresetNameWindow*>(child) != nullptr)
                child->grabKeyboardFocus();
    }
    /// In the smallest window, the version list is below the visible part.
    void scrollSidePanelToEnd() {
        editor().setSize(kSmallest.x, kSmallest.y);
        runTimers(0.1);
        for (auto* child : editor().getChildren())
            if (dynamic_cast<octet::SidePanel*>(child) != nullptr)
                if (auto* viewport = dynamic_cast<juce::Viewport*>(child->getChildComponent(0)))
                    viewport->setViewPosition(0, viewport->getViewedComponent()->getHeight());
    }
    void openModelScreen(const juce::String& route) {
        runTimers(0.1); // the header shows the state
        for (const auto* state : {"connected", "not connected", "rate limited", "error", "sign-in needed"})
            if (findButton(editor(), "Model: " + juce::String(state)) != nullptr)
                click("Model: " + juce::String(state));
        click(route);
    }

    FakeConnection fake;
    FakeShell shell;
    std::unique_ptr<octet::PluginProcessor> processor;
    bool hasFailed = false;

private:
    static juce::Button* findButton(juce::Component& root, const juce::String& name) {
        for (auto* child : root.getChildren()) {
            if (!child->isVisible())
                continue;
            auto* button = dynamic_cast<juce::Button*>(child);
            if (button != nullptr && (button->getButtonText() == name || button->getTitle() == name))
                return button;
            if (auto* found = findButton(*child, name))
                return found;
        }
        return nullptr;
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor_;
    std::unique_ptr<FakeWindow> window_; // only for the keyboard focus
};

struct Scene {
    juce::String name;
    bool isSetUp;
    std::function<void(Stage&)> prepare;
    std::vector<juce::Point<int>> sizes{kSmallest, kLargest};
};

/// The widths at which the layout of the header changes, with one size on each side.
const std::vector<juce::Point<int>> kHeaderSizes{kSmallest,   {878, 512},  {880, 512}, kDefault,
                                                 {1420, 900}, {1539, 900}, {1540, 900}, kLargest};

const std::vector<juce::Point<int>> kAllSizes{kSmallest, kDefault, kLargest};

const std::string kLongError =
    "No program starts the agent tool now. Open Octet Companion or the Octet app, then try again.";

std::vector<Scene> makeScenes() {
    return {
        {"first-run", false, [](Stage& stage) { stage.editor(); }},
        {"first-run-openrouter", false, [](Stage& stage) { stage.click("OpenRouter"); }},
        {"first-run-antigravity", false,
         [](Stage& stage) {
             *stage.fake.isAgentInstalled = false;
             stage.click("Antigravity");
             stage.click("Check again");
             stage.runTimers(0.7); // the button has its usual text again
         }},
        {"first-run-none", false, [](Stage& stage) { stage.click("Work without a model"); }},
        {"model-agent", true,
         [](Stage& stage) {
             stage.fake.agent->setStatus({ConnectionState::error, kLongError});
             stage.fake.agent->setModels({{"", "Default of Antigravity"}, {"a", "Model A"}});
             stage.openModelScreen("Antigravity");
         }},
        {"model-claude", true,
         [](Stage& stage) {
             stage.fake.connection->chooseRoute(Route::claudeApi);
             stage.openModelScreen("Claude API");
             stage.fake.connection->saveKey(Route::claudeApi, FakeApi::kGoodKey);
             stage.waitFor([&] { return stage.modelState() == ConnectionState::connected; });
         }},
        {"model-claude-problems", true,
         [](Stage& stage) {
             stage.fake.connection->chooseRoute(Route::claudeApi);
             stage.fake.keys->setProblem("macOS did not permit the access to the API key in the keychain. "
                                         "Try again, and select Allow.");
             stage.openModelScreen("Claude API");
             stage.fake.connection->saveKey(Route::claudeApi, "a-key");
             stage.waitFor([&] {
                 return stage.fake.connection->view().keys.at(Route::claudeApi).problem.isNotEmpty();
             });
             stage.runTimers(0.5); // the state follows
         }},
        {"model-openrouter", true, [](Stage& stage) { stage.useRouter(); }},
        {"model-openrouter-not-tested", true,
         [](Stage& stage) {
             stage.useRouter();
             stage.fake.connection->chooseModel(kLongModelId);
         }},
        {"model-openrouter-checking", true,
         [](Stage& stage) {
             stage.useRouter();
             stage.fake.router->holdLooks(true);
             stage.click("Check again");
         }},
        {"model-list-tested", true,
         [](Stage& stage) {
             stage.useRouter();
             stage.click("Claude Opus 5.6");
         }},
        {"model-list-show-all", true,
         [](Stage& stage) {
             stage.useRouter();
             stage.fake.connection->chooseModel(kLongModelId);
             stage.runTimers(0.1);
             stage.click(kLongModelName);
             stage.click("Show all");
         }},
        {"model-none", true, [](Stage& stage) { stage.openModelScreen("Work without a model"); }},
        {"harmony-off", true,
         [](Stage& stage) {
             stage.click("Match harmony to existing tracks");
             stage.focus("Match harmony to existing tracks");
         },
         {kSmallest, kDefault, kLargest}},
        {"adapt", true, [](Stage& stage) { stage.adapt(); }, {kSmallest, kDefault, kLargest}},
        {"adapt-empty-prompt", true,
         [](Stage& stage) {
             stage.adapt();
             stage.setPrompt("");
             stage.focus("Adapt current sound");
         },
         {kSmallest, kDefault, kLargest}},
        {"adapt-off", true,
         [](Stage& stage) {
             stage.adapt();
             stage.click("Adapt current sound");
         },
         {kSmallest, kDefault}},
        {"adapt-lost-steps", true,
         [](Stage& stage) {
             stage.adapt();
             stage.click("Keep composition");
             stage.answerNewNotes();
             stage.generate();
             stage.waitForPhase(TrackPhase::ready);
         },
         {kSmallest, kDefault}},
        {"adapt-disabled", true,
         [](Stage& stage) {
             stage.editor();
             stage.runTimers(0.1);
             stage.click("Add track");
         },
         {kSmallest, kDefault, kLargest}},
        {"adapt-other-backend", true,
         [](Stage& stage) {
             auto session = stage.session();
             session.tracks.front().adapt = true;
             session.tracks.front().versions.front().backendId = "faust";
             stage.hasFailed |= !stage.processor->loadSessionText(octet::saveSession(session));
             stage.editor();
             stage.runTimers(0.1);
         },
         {kSmallest, kDefault}},
        {"preset-name", true, [](Stage& stage) { stage.openPresetName("Fat bass 2"); }, kAllSizes},
        {"preset-name-exists", true,
         [](Stage& stage) {
             stage.storePreset("Fat bass", octet::PresetContent::patch);
             stage.openPresetName("Fat bass");
             stage.click("Save");
         },
         kAllSizes},
        {"preset-name-empty", true, [](Stage& stage) { stage.openPresetName("???"); }, {kSmallest}},
        {"preset-name-failed", true,
         [](Stage& stage) {
             // A file has the name of the folder, so the write fails.
             stage.hasFailed |= !stage.fake.folder.getFile().getChildFile("Presets").create();
             stage.openPresetName("Fat bass");
             stage.click("Save");
         },
         {kSmallest}},
        {"preset-loaded", true,
         [](Stage& stage) {
             stage.storePreset("Dub", octet::PresetContent::patchAndComposition);
             const auto entry = stage.processor->presets().list().entries.at(0);
             stage.editor();
             stage.processor->editSession(
                 [&, id = stage.firstTrack()](auto& c) { c.loadPreset(id, *entry.preset); });
             stage.waitFor([&] { return stage.session().tracks.front().versions.size() == 2; });
             stage.waitForPhase(TrackPhase::ready);
         },
         kAllSizes},
        {"no-track", true,
         [](Stage& stage) {
             for (const auto& track : stage.session().tracks)
                 stage.processor->editSession([id = track.id](auto& c) { c.removeTrack(id); });
             stage.editor();
             stage.runTimers(0.1);
         },
         {kSmallest, kDefault}},
        {"reading", true,
         [](Stage& stage) {
             stage.setPrompt("bass like Somebody");
             stage.generate();
             stage.waitForPhase(TrackPhase::reading);
         }},
        {"writing", true,
         [](Stage& stage) {
             stage.generate();
             stage.waitForPhase(TrackPhase::writing);
         }},
        {"repairing", true,
         [](Stage& stage) {
             stage.fake.agent->answer("This is not a track.");
             stage.generate();
             stage.waitForPhase(TrackPhase::repairing);
         }},
        {"repairing-while-playing", true,
         [](Stage& stage) {
             stage.answerPartWithSilentKnob();
             stage.generate();
             stage.waitFor([&] {
                 return stage.session().tracks.front().versions.size() == 2 &&
                        stage.phase() == TrackPhase::repairing;
             });
         }},
        {"repairing-versions", true,
         [](Stage& stage) {
             stage.answerPartWithSilentKnob();
             stage.generate();
             stage.waitFor([&] { return stage.phase() == TrackPhase::repairing; });
             stage.scrollSidePanelToEnd();
         }},
        {"names-replaced", true,
         [](Stage& stage) {
             stage.setPrompt("bass like Somebody");
             stage.answerNames("round funk bass with short notes and a dry sound", true);
             stage.generate();
             stage.waitForPhase(TrackPhase::writing);
         }},
        {"failure", true,
         [](Stage& stage) {
             stage.fake.agent->setStatus({ConnectionState::error, kLongError});
             stage.fake.agent->answerError(kLongError);
             stage.generate();
             stage.waitForPhase(TrackPhase::ready);
         }},
        {"rate-limited", true,
         [](Stage& stage) {
             const std::string problem = "Your account is at a limit of the Claude API. Try again in 20 "
                                         "seconds. The Claude Console shows your limits.";
             stage.fake.agent->setStatus({ConnectionState::rateLimited, problem});
             stage.fake.agent->answerError(problem);
             stage.generate();
             stage.waitForPhase(TrackPhase::ready);
         }},
        {"versions", true,
         [](Stage& stage) {
             const auto count = [&] { return stage.session().tracks.front().versions.size(); };
             stage.answerPart();
             stage.generate();
             stage.waitFor([&] { return count() == 2; });
             stage.fake.agent->answer("This is not a track.");
             stage.answerPart(kLongModelId);
             stage.generate();
             stage.waitFor([&] { return count() == 3; });
             stage.scrollSidePanelToEnd();
         }},
        {"no-model", true, [](Stage& stage) { stage.fake.connection->chooseRoute(Route::none); }},
        {"recording-waiting", true,
         [](Stage& stage) { stage.shell.view = {octet::RecordingView::State::waiting}; }},
        {"recording", true,
         [](Stage& stage) { stage.shell.view = {octet::RecordingView::State::recording, 128}; },
         kHeaderSizes},
        {"recording-ending", true,
         [](Stage& stage) {
             stage.shell.view = {octet::RecordingView::State::ending};
             stage.processor->setNotice(
                 "The audio device gave no more audio, so the recording ended. Recorded 8 bars: \"My session "
                 "120bpm 2026-12-25 14.30.05.wav\". Folder: /Users/me/Downloads");
         }},
        {"recording-no-access", true,
         [](Stage& stage) {
             stage.processor->setNotice(
                 "Octet cannot write in the folder /Users/me/Music/Recordings. Allow it in System Settings, "
                 "Privacy & Security, Files and Folders, or select a different folder in the Session menu.");
         }},
    };
}

void play(octet::PluginProcessor& processor) {
    processor.transport().play();
    juce::AudioBuffer<float> audio(processor.getTotalNumOutputChannels(), kBlockSize);
    juce::MidiBuffer midi;
    for (int i = 0; i < kBlocks; ++i)
        processor.processBlock(audio, midi);
}

bool writePicture(Stage& stage, juce::Point<int> size, const juce::File& file) {
    auto& editor = stage.editor();
    editor.setSize(size.x, size.y);
    play(*stage.processor);
    editor.createComponentSnapshot(editor.getLocalBounds()); // a button stays pressed until it is painted
    stage.runTimers(0.3);                                    // the timers update the views
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream(file);
    const bool isWritten = stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
    std::cout << (isWritten ? "Written: " : "Not written: ") << file.getFullPathName() << "\n";
    return isWritten;
}

juce::String sizeName(juce::Point<int> size) {
    return juce::String(size.x) + "x" + juce::String(size.y) + ".png";
}

bool writeSession(const juce::File& folder, const juce::File& session) {
    Stage stage(true);
    if (session != juce::File() &&
        !stage.processor->loadSessionText(session.loadFileAsString().toStdString())) {
        std::cerr << stage.processor->notice() << "\n";
        return false;
    }
    bool isGood = true;
    for (const auto size : {kSmallest, kDefault, kLargest})
        isGood &= writePicture(stage, size, folder.getChildFile("octet-" + sizeName(size)));
    return isGood;
}

bool writeScene(const juce::File& folder, const Scene& scene) {
    Stage stage(scene.isSetUp);
    // The first track must have its sound, so that all pictures show the state of the generation only.
    stage.waitForPhase(TrackPhase::ready);
    scene.prepare(stage);
    if (stage.hasFailed)
        std::cerr << "The picture " << scene.name << " does not show its state.\n";
    bool isGood = !stage.hasFailed;
    for (const auto size : scene.sizes)
        isGood &= writePicture(stage, size, folder.getChildFile(scene.name + "-" + sizeName(size)));
    return isGood;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) {
        std::cerr << "Use: octet_ui_snapshot folder [session.octet]\n";
        return 2;
    }
    const juce::ScopedJuceInitialiser_GUI juceIsRunning;
    const auto current = juce::File::getCurrentWorkingDirectory();
    const auto folder = current.getChildFile(juce::String::fromUTF8(argv[1]));
    const auto session = argc == 3 ? current.getChildFile(juce::String::fromUTF8(argv[2])) : juce::File();
    if (!folder.createDirectory()) {
        std::cerr << "Cannot make the folder.\n";
        return 1;
    }
    bool isGood = writeSession(folder, session);
    if (session == juce::File())
        for (const auto& scene : makeScenes())
            isGood &= writeScene(folder, scene);
    return isGood ? 0 : 1;
}
