// octet_ui_snapshot: writes pictures of the editor to PNG files, without a window or a host.
//
//     octet_ui_snapshot folder [session.groovelm | scene]
//
// Without a session file, the pictures show the example session. With the start of the name of a scene, for
// example "knob-pages", the program writes only these pictures. The pictures with a name show the states of
// the model. The connection to the model is a fake: the program never uses the network, the keychain or the
// settings of the user.
#include "FakeConnection.h"
#include "FakeWindow.h"
#include "octet/core/SessionCodec.h"
#include "plugin/PluginProcessor.h"
#include "standalone/Splash.h"
#include "ui/DebugPanel.h"
#include "ui/KnobPageText.h"
#include "ui/PluginEditor.h"
#include "ui/ReadOnlyText.h"
#include "ui/SidePanel.h"
#include "ui/Theme.h"
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cmath>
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
const std::vector<juce::Point<int>> kDebugSizes{
    {octet::DebugPanel::kMinimumWidth, octet::DebugPanel::kMinimumHeight},
    {octet::DebugPanel::kDefaultWidth, octet::DebugPanel::kDefaultHeight},
    kLargest};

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

/// An answer for the register "Explanation" with the usual length (F12). It tells about "Gilded Harp".
const std::string kExplanationAnswer = R"json({"soundDesign":")json"
    "Plaits makes the tone with its model of a plucked string. A small filter then adds warmth, as the "
    "wooden body of a harp does. Low strings are more to the left, and high strings are more to the right. "
    "Clouds cuts the sound into short grains and plays them one octave higher, which gives a fine shine "
    "above the strings. At the end, Rings puts everything into a long room. Turn Fingers up, and each pluck "
    "becomes brighter and harder. Turn Ring down, and the strings stop early. Shimmer brings the high cloud "
    "nearer."
    R"json(","composition":")json"
    "The harp plays slow broken chords: one note after the other, from low to high. Each bar starts with a "
    "low note that stays, so you always hear which chord it is. The upper notes become louder until the top, "
    "and this makes each bar feel like one breath. All notes are from D major, so the chords change without "
    "tension. The last notes come a little late, as from the hands of a player. The part leaves the strong "
    "beats to the drums and fills the space between them, so both stay clear."
    R"json("})json";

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
    /// The first track gets each form of a step (F6), and it ends after 12 steps of its second page.
    void showAllSteps() {
        using octet::StepCondition;
        auto current = session();
        auto& part = current.tracks.front().versions.front().part;
        part.pitched = true; // for the keyboard of the page "Step"
        part.scale = current.scale;
        part.bars = 2;
        part.steps = 28;
        part.notes.clear();
        const auto add = [&](int step, int pitch, double velocity) {
            part.notes.push_back({step * 0.25, 0.25, pitch, velocity});
        };
        add(0, 48, 1.0);
        for (const int pitch : {48, 51, 55})
            add(2, pitch, 0.9);
        for (const int step : {4, 5, 7, 8, 9, 10, 11, 14, 17, 20, 22, 25, 28, 30})
            add(step, 48, 0.3 + 0.7 * (step % 8) / 7.0);
        part.mutedSteps = {5, 9, 13, 30};
        const octet::Retrig retrig;
        const StepCondition condition;
        const auto set = [&](int step, double shift, bool hasRetrig, bool hasCondition, bool hasValue) {
            octet::StepSettings settings{step, shift, {}, {}, {}};
            if (hasRetrig)
                settings.retrig = retrig;
            if (hasCondition)
                settings.condition = condition;
            if (hasValue)
                settings.values[0] = part.knobs[0].max;
            part.stepSettings.push_back(settings);
        };
        part.stepSettings.clear();
        set(2, 0.25, true, true, true);
        set(6, 0.0, false, false, true);
        set(7, 0.0, true, false, false);
        set(8, -0.25, false, false, false);
        set(9, 0.0, false, true, true);
        set(10, 0.5, false, false, false);
        set(28, 0.0, true, false, true);
        hasFailed |= !processor->loadSessionText(octet::saveSession(current));
        editor();
        waitForPhase(TrackPhase::ready);
        runTimers(0.1);
    }
    /// Changes the first track in a session with the sound and the checkboxes of adapt().
    void changePart(const std::function<void(octet::Part&)>& change) {
        auto current = session();
        auto& track = current.tracks.front();
        track.adapt = true;
        track.keepComposition = true;
        change(track.versions.front().part);
        hasFailed |= !processor->loadSessionText(octet::saveSession(current));
        editor();
        waitForPhase(TrackPhase::ready);
        runTimers(0.1);
    }
    void showStepWithManyNotes() {
        changePart([scale = session().scale](octet::Part& part) {
            part.pitched = true;
            part.scale = scale;
            for (int i = 0; i < 9; ++i)
                part.notes.push_back({1.0, 0.25 * i + 0.1, 41 + 3 * i, 0.2 + 0.1 * i});
            std::stable_sort(part.notes.begin(), part.notes.end(),
                             [](const octet::Note& a, const octet::Note& b) { return a.start < b.start; });
            octet::StepSettings settings;
            settings.step = 4;
            settings.condition = octet::StepCondition{octet::StepCondition::Kind::ratio, 50, 3, 4, true};
            settings.values[1] = part.knobs[1].min;
            part.stepSettings = {settings};
        });
    }
    /// A part with the usual drums and some others.
    void showDrums() {
        changePart([](octet::Part& part) {
            part.pitched = false;
            part.notes = {{0.0, 0.25, 36, 1.0}, {0.0, 0.1, 42, 0.5}, {0.0, 0.5, 56, 0.8}};
            for (const int pitch : {41, 60, 61, 62, 63, 64})
                part.notes.push_back({1.0, 0.25, pitch, 0.7});
            octet::StepSettings settings;
            settings.condition = octet::StepCondition{octet::StepCondition::Kind::first};
            part.stepSettings = {settings};
        });
    }
    octet::TrackActions& actions() { return dynamic_cast<octet::PluginEditor&>(editor()).actions(); }
    void selectStep(int step) { actions().selectStep(step); }
    // --- the knob pages (F7) ---

    static std::string readSource(const juce::String& path) {
        return juce::File(OCTET_SOURCE_DIR).getChildFile(path).loadFileAsString().toStdString();
    }
    /// The first four tracks get the parts of the tests with 16 knobs, as pasted text.
    void pasteNewSounds() {
        constexpr std::array names{"bass", "drums", "pad", "glide"};
        const auto tracks = session().tracks;
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto text = readSource("tests/csound/knob-pages/" + juce::String(names[i]) + ".json");
            processor->editSession([&, id = tracks[i].id](auto& c) { c.importPart(id, text); });
            waitFor([&] { return session().tracks[i].versions.size() > tracks[i].versions.size(); });
        }
        waitUntilIdle();
        editor();
        runTimers(0.1);
    }
    void waitUntilIdle() {
        waitFor([&] {
            bool isBusy = true;
            processor->gate().edit([&](auto& c) { isBusy = c.isBusy(); });
            return !isBusy;
        });
    }
    /// The step gets a value for the knob.
    static void addStepValue(octet::Part& part, int step, std::size_t knob) {
        auto& list = part.stepSettings;
        const auto place =
            std::find_if(list.begin(), list.end(), [step](const auto& s) { return s.step >= step; });
        if (place != list.end() && place->step == step) {
            place->values[knob] = part.knobs[knob].max;
            return;
        }
        octet::StepSettings settings;
        settings.step = step;
        settings.values[knob] = part.knobs[knob].max;
        list.insert(place, settings);
    }
    /// Locks and step values on the knob pages that the first two tracks do not show, and on the others.
    void addMarks() {
        auto current = session();
        for (std::size_t track = 0; track < 2; ++track) {
            auto& part = current.tracks[track].versions.back().part;
            for (const std::size_t knob : {5, 6, 13})
                part.knobs[knob].locked = true;
            for (const int step : {0, 4, 6})
                addStepValue(part, step, 12);
            addStepValue(part, 4, 13);
            addStepValue(part, 4, 9);
        }
        hasFailed |= !processor->loadSessionText(octet::saveSession(current));
        waitUntilIdle();
        runTimers(0.1);
    }
    void showKnobPage(std::size_t track, octet::KnobPage page) {
        actions().selectKnobPage(session().tracks[track].id, page);
    }
    /// 16 tracks with all knob pages, long names of knobs, an old sound and an empty track.
    void fillSession() {
        auto current = session();
        const auto oldSound = octet::loadSession(readSource("tests/integration/session-v2.octet"))
                                  .session->tracks.front()
                                  .versions.front();
        const auto sources = current.tracks;
        while (current.tracks.size() < octet::kMaxTracks) {
            const auto number = static_cast<int>(current.tracks.size());
            auto track = sources[current.tracks.size() % sources.size()];
            track.id = current.tracks.back().id + 1;
            track.slot = number;
            if (number == 6)
                track.versions = {oldSound};
            if (number == 7)
                track.versions.clear();
            track.currentVersion = static_cast<int>(track.versions.size()) - 1;
            if (number == 5)
                for (auto& knob : track.versions.back().part.knobs)
                    knob.label = "Wide " + knob.label.substr(0, 7);
            current.tracks.push_back(std::move(track));
        }
        hasFailed |= !processor->loadSessionText(octet::saveSession(current));
        waitUntilIdle();
        runTimers(0.1);
        for (std::size_t i = 0; i < current.tracks.size(); ++i)
            showKnobPage(i, octet::kKnobPages[i / 4]);
    }

    /// The user holds the mouse button and moves a step of the shown page to a different one.
    void startStepDrag(int from, int to) {
        auto& strip = *findPart<octet::SequencerStrip>(editor());
        const auto placeOf = [&](int cell) {
            const auto width = static_cast<float>(strip.getWidth()) / octet::kStepsPerBar;
            return juce::Point<float>((static_cast<float>(cell) + 0.5f) * width, 10.0f);
        };
        const auto now = juce::Time::getCurrentTime();
        const auto eventAt = [&](juce::Point<float> place) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), place,
                                    juce::ModifierKeys::leftButtonModifier, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f,
                                    &strip, &strip, now, placeOf(from), now, 1, true);
        };
        strip.mouseDown(eventAt(placeOf(from)));
        strip.mouseDrag(eventAt(placeOf(to)));
    }
    template <typename C> C* findPart(juce::Component& root) {
        if (auto* match = dynamic_cast<C*>(&root))
            return match;
        for (auto* child : root.getChildren())
            if (auto* match = findPart<C>(*child))
                return match;
        return nullptr;
    }
    /// Opens the window for the name of a preset (F3). `proposal` is the name in its field.
    void openPresetName(const juce::String& proposal) {
        actions().onPresetSave(octet::makePreset(*session().tracks.front().current(),
                                               octet::PresetContent::patchAndComposition),
                             proposal, "Patch and composition of track 1");
        focusNameField();
    }
    /// A second program saves a preset of the second track with this name.
    void storePreset(const juce::String& name, octet::PresetContent content) {
        const auto preset = octet::makePreset(*session().tracks[1].current(), content);
        hasFailed |= !processor->presets().save(name, octet::writePreset(preset));
    }
    // --- the audio file in the prompt (F5). No file exists: the scenes give the results of the jobs. ---

    /// The first track gets a new file, and GrooveLM measures it.
    void startAudio(const std::string& name = "Night drive, main loop.wav") {
        processor->gate().edit([&, id = firstTrack()](octet::SessionController& c) {
            audioJob_ = c.startAudio(id, {"/not used/" + name, name, 0.0, 0.0, {}}, true);
        });
    }
    /// The job ends, with this error or with a clip that starts at 62.5 s.
    void finishAudio(const std::string& error = {}) {
        processor->gate().edit([&, id = firstTrack()](octet::SessionController& c) {
            octet::AudioResult result;
            result.error = error;
            if (error.empty()) {
                result.source = c.audio(id)->pending->source;
                result.source.duration = 205.0;
                result.source.start = 62.5;
                for (int i = 0; i < 400; ++i)
                    result.source.overview.push_back(static_cast<float>(
                        std::abs(std::sin(i * 0.9)) * (0.25 + 0.45 * std::abs(std::sin(i * 0.016)))));
                result.clip = std::make_shared<octet::AudioClip>();
            }
            c.finishAudio(id, audioJob_, std::move(result));
        });
    }
    /// The model of the agent tool accepts audio, or GrooveLM does not know it.
    void useAgentModel(const std::string& name, octet::AudioInput audio) {
        fake.agent->setModels({{"fake-model", name, true, false, audio}});
    }
    /// The name of the model gives the longest text for the destination.
    void useRouterModel(const std::string& name) {
        fake.router->setModels({{"company/model", name, false, false, octet::AudioInput::supported}});
        fake.routerKeys->write(FakeRouter::kGoodKey);
        fake.connection->chooseRoute(Route::openRouter);
        fake.connection->chooseModel("company/model");
        editor();
        waitFor([&] { return modelState() == ConnectionState::connected; });
    }
    /// The question is the answer to Generate.
    void askBeforeUpload() {
        startAudio();
        finishAudio();
        editor();
        runTimers(0.1);
        click("Generate again");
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

    // --- the explanation (F12) ---

    /// The first track gets a sound with the modules Plaits, Clouds and Rings.
    void loadHarp() {
        const auto preset = octet::parsePreset(readSource("app/factory/Chords - Gilded Harp.groovelmpreset"));
        processor->editSession([&, id = firstTrack()](auto& c) { c.loadPreset(id, *preset.preset); });
        waitUntilIdle();
        editor();
        runTimers(0.1);
    }
    void explain() {
        processor->explain(firstTrack());
        const auto works = [&] {
            bool isExplaining = false;
            processor->gate().edit([&](auto& c) { isExplaining = c.status(firstTrack()).isExplaining; });
            return isExplaining;
        };
        waitFor([&] { return !works(); });
    }
    /// The harp has an explanation, and the panel shows it.
    void showExplanation() {
        loadHarp();
        fake.agent->answer(kExplanationAnswer, "fake-model-2");
        explain();
        scrollSidePanelToEnd();
    }

    // --- the debug panel (F13) ---

    /// The next requests go to the log of the panel.
    void startRequestLog() {
        processor->gate().edit([this](octet::SessionController& c) { c.setRequestLog(requestLog_); });
    }
    /// Requests of the tracks 9 to 16, so that the list has long rows and a scroll bar.
    void addOldRequests() {
        constexpr octet::RequestStep kSteps[] = {octet::RequestStep::names, octet::RequestStep::write,
                                                 octet::RequestStep::repair, octet::RequestStep::explain};
        for (int track = 9; track <= octet::kMaxTracks; ++track) {
            const auto number = requestLog_->begin({kSteps[track % 4], track, "Old track"}, *fake.agent, {});
            requestLog_->finish(number, *fake.agent, {"{}", {}, "fake-model"}, track % 3 == 0);
        }
    }
    /// A generation with a repair, and one that works now.
    void askModel() {
        startRequestLog();
        setPrompt("warm pad");
        answerNames("warm pad", false);
        fake.agent->answer("This is not a track.");
        answerPart();
        generate();
        waitFor([&] { return session().tracks.front().versions.size() == 2; });
        waitForPhase(TrackPhase::ready);
        setPrompt("a darker pad");
        generate();
        waitFor([&] { return fake.agent->requests().size() == 4; });
    }
    /// The pictures show this panel and not the editor.
    octet::DebugPanel& openDebugPanel() {
        debugPanel_ = std::make_unique<octet::DebugPanel>(requestLog_);
        return *debugPanel_;
    }
    void clickInDebugPanel(const juce::String& name) {
        auto* button = findButton(*debugPanel_, name);
        hasFailed |= button == nullptr;
        if (button != nullptr)
            button->onClick();
    }
    void findInDebugPanel(const juce::String& text) {
        for (auto* part : findPart<juce::ListBox>(*debugPanel_)->getParentComponent()->getChildren())
            if (auto* field = dynamic_cast<juce::TextEditor*>(part); field != nullptr && !field->isReadOnly())
                field->setText(text, true);
    }
    juce::Component& shownPart() {
        return debugPanel_ != nullptr ? static_cast<juce::Component&>(*debugPanel_) : editor();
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
    /// In the smallest window, the version list and the settings of a step are below the visible part.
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
    const std::shared_ptr<octet::RequestLog> requestLog_ = std::make_shared<octet::RequestLog>();
    std::unique_ptr<octet::DebugPanel> debugPanel_;
    std::uint64_t audioJob_ = 0;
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
    "No program starts the agent tool now. Open the newest version of the GrooveLM app, select Antigravity "
    "there, then try again.";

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
        {"sequencer", true, // step 3 is selected and has the focus of the keyboard
         [](Stage& stage) {
             stage.showAllSteps();
             stage.selectStep(2);
             stage.runTimers(0.1);
             auto& strip = *stage.findPart<octet::SequencerStrip>(stage.editor());
             stage.focus("Hide sequencer"); // makes the window
             strip.grabKeyboardFocus();
         },
         kAllSizes},
        {"sequencer-end", true, // the page with the end of the track
         [](Stage& stage) {
             stage.showAllSteps();
             stage.selectStep(28);
         },
         kAllSizes},
        {"sequencer-drag", true, // step 3 moves to step 7
         [](Stage& stage) {
             stage.showAllSteps();
             stage.startStepDrag(2, 6);
         },
         kAllSizes},
        {"sequencer-values", true, // no step is selected: the diamonds on the knobs of the track
         [](Stage& stage) { stage.showAllSteps(); }, kAllSizes},
        {"sequencer-step", true, // a step with all settings
         [](Stage& stage) {
             stage.showAllSteps();
             stage.selectStep(2);
         },
         kAllSizes},
        {"sequencer-step-settings", true, // below the knobs, in the smallest window
         [](Stage& stage) {
             stage.showAllSteps();
             stage.selectStep(2);
             stage.runTimers(0.1);
             stage.scrollSidePanelToEnd();
         },
         {kSmallest}},
        {"sequencer-step-ratio", true, // more notes than rows, and the checkboxes of F4
         [](Stage& stage) {
             stage.showStepWithManyNotes();
             stage.selectStep(4);
             stage.runTimers(0.1);
             stage.focus("Back to the track"); // makes the window
             stage.findPart<octet::NoteKeyboard>(stage.editor())->grabKeyboardFocus();
         },
         kAllSizes},
        {"sequencer-step-empty", true,
         [](Stage& stage) {
             stage.showAllSteps();
             stage.selectStep(3);
         },
         kAllSizes},
        {"sequencer-drums", true,
         [](Stage& stage) {
             stage.showDrums();
             stage.selectStep(0);
         },
         kAllSizes},
        {"sequencer-step-message", true, // the message moves the knobs of both pages
         [](Stage& stage) {
             stage.adapt();
             stage.click("Keep composition");
             stage.answerNewNotes();
             stage.generate();
             stage.waitForPhase(TrackPhase::ready);
             stage.runTimers(0.1);
             stage.selectStep(0);
         },
         kAllSizes},
        {"sequencer-old-session", true,
         [](Stage& stage) {
             auto session = stage.session();
             session.bars = octet::kLegacyBars;
             auto& part = session.tracks.front().versions.front().part;
             part.bars = octet::kLegacyBars;
             part.steps = octet::kMaxStoredSteps;
             stage.hasFailed |= !stage.processor->loadSessionText(octet::saveSession(session));
             stage.editor();
         },
         {kSmallest, kDefault}},
        {"sequencer-hidden", true, [](Stage& stage) { stage.click("Hide sequencer"); }, kAllSizes},
        {"sequencer-empty", true,
         [](Stage& stage) {
             stage.editor();
             stage.runTimers(0.1);
             stage.click("Add track");
         },
         kAllSizes},
        {"audio-measuring", true,
         [](Stage& stage) {
             stage.useAgentModel("Gemini 3.1 Pro", octet::AudioInput::supported);
             stage.startAudio();
         },
         kAllSizes},
        {"audio-ready", true,
         [](Stage& stage) {
             stage.useAgentModel("Gemini 3.1 Pro", octet::AudioInput::supported);
             stage.startAudio();
             stage.finishAudio();
         },
         kAllSizes},
        {"audio-error", true,
         [](Stage& stage) {
             stage.startAudio("Notes.pdf");
             stage.finishAudio(
                 "GrooveLM cannot read this file. Use a WAV, AIFF, FLAC, MP3 or M4A file without "
                 "copy protection.");
         },
         kAllSizes},
        {"audio-error-old-clip", true, // the clip from before can still go out
         [](Stage& stage) {
             stage.useAgentModel("Default of Antigravity", octet::AudioInput::unknown);
             stage.startAudio();
             stage.finishAudio();
             stage.startAudio();
             stage.finishAudio("This part of the file is silent. Select a different start.");
         },
         kAllSizes},
        {"audio-refused", true,
         [](Stage& stage) {
             stage.useAgentModel("Gemini 3.1 Pro", octet::AudioInput::supported);
             stage.startAudio();
             stage.finishAudio();
             stage.processor->gate().edit(
                 [id = stage.firstTrack()](auto& c) { c.refuseAudioUpload(id); });
         },
         kAllSizes},
        {"audio-long-texts", true, // the name of the file and the destination
         [](Stage& stage) {
             stage.useRouterModel(kLongModelName);
             stage.startAudio("A recording with a very long name, second take, 2026-12-25 14.30.05.flac");
             stage.finishAudio();
         },
         kAllSizes},
        {"audio-adapt", true, // with all rows and an empty prompt
         [](Stage& stage) {
             stage.adapt();
             stage.setPrompt("");
             stage.useAgentModel("Gemini 3.1 Pro", octet::AudioInput::none);
             stage.startAudio();
             stage.finishAudio();
             stage.runTimers(0.1);
             stage.click("Imitate");
             stage.focus("Imitate"); // makes the window
             stage.findPart<octet::AudioStrip>(stage.editor())->grabKeyboardFocus();
         },
         kAllSizes},
        {"audio-question", true,
         [](Stage& stage) {
             stage.useRouterModel("Google: Gemini 3.1 Pro Preview");
             stage.askBeforeUpload();
         },
         kAllSizes},
        {"audio-question-long", true,
         [](Stage& stage) {
             stage.useRouterModel(kLongModelName);
             stage.askBeforeUpload();
         },
         kAllSizes},
        {"knob-page-filter", true,
         [](Stage& stage) {
             stage.pasteNewSounds();
             stage.showKnobPage(0, octet::KnobPage::filter);
             stage.showKnobPage(1, octet::KnobPage::shape);
             stage.showKnobPage(2, octet::KnobPage::effects);
             stage.focus("Knob page Filter, track 1");
         },
         kAllSizes},
        {"knob-pages-marks", true,
         [](Stage& stage) {
             stage.pasteNewSounds();
             stage.addMarks();
             stage.showKnobPage(1, octet::KnobPage::filter);
             stage.focus("Hide sequencer"); // makes the window
             stage.findPart<octet::KnobPageStrip>(stage.editor())->grabKeyboardFocus();
         },
         kAllSizes},
        {"four-knob-track", true, // the first track has an old sound
         [](Stage& stage) {
             stage.hasFailed |= !stage.processor->loadSessionText(
                 Stage::readSource("tests/integration/session-v2.octet"));
             stage.pasteNewSounds();
             const auto track = stage.session().tracks.front();
             stage.processor->editSession([&](auto& c) { c.selectVersion(track.id, 0); });
             stage.waitUntilIdle();
         },
         kAllSizes},
        {"knob-pages-step", true,
         [](Stage& stage) {
             stage.pasteNewSounds();
             stage.addMarks();
             stage.showKnobPage(0, octet::KnobPage::filter);
             stage.selectStep(4);
         },
         kAllSizes},
        {"knob-pages-audio", true, // with all rows of the prompt
         [](Stage& stage) {
             stage.pasteNewSounds();
             stage.addMarks();
             stage.processor->editSession([id = stage.firstTrack()](auto& c) {
                 c.setAdapt(id, true);
                 c.setKeepComposition(id, true);
             });
             stage.useAgentModel("Gemini 3.1 Pro", octet::AudioInput::supported);
             stage.startAudio();
             stage.finishAudio();
         },
         kAllSizes},
        {"knob-pages-full", true, // 16 tracks during a recording
         [](Stage& stage) {
             stage.pasteNewSounds();
             stage.addMarks();
             stage.fillSession();
             stage.shell.view = {octet::RecordingView::State::recording, 12};
         },
         kAllSizes},
        {"explain-none", true,
         [](Stage& stage) {
             stage.loadHarp();
             stage.scrollSidePanelToEnd();
         },
         kAllSizes},
        {"explain-no-sound", true,
         [](Stage& stage) {
             stage.editor();
             stage.runTimers(0.1);
             stage.click("Add track");
             stage.scrollSidePanelToEnd();
         },
         kAllSizes},
        {"explain-no-model", true,
         [](Stage& stage) {
             stage.fake.connection->chooseRoute(Route::none);
             stage.scrollSidePanelToEnd();
         },
         kAllSizes},
        {"explain-works", true,
         [](Stage& stage) {
             stage.loadHarp();
             stage.click("Explain sound design and composition");
             stage.scrollSidePanelToEnd();
             stage.focus("Cancel the explanation");
         },
         kAllSizes},
        {"explain-ready", true, [](Stage& stage) { stage.showExplanation(); }, kAllSizes},
        {"explain-ready-focus", true, // the keys move through the text
         [](Stage& stage) {
             stage.showExplanation();
             stage.focus("Copy"); // makes the window
             stage.findPart<octet::ReadOnlyText>(stage.editor())->grabKeyboardFocus();
             stage.findPart<octet::ReadOnlyText>(stage.editor())->moveCaretToEnd(false);
         },
         kAllSizes},
        {"explain-outdated", true,
         [](Stage& stage) {
             stage.showExplanation();
             stage.processor->editSession([id = stage.firstTrack()](auto& c) { c.toggleStep(id, 0); });
         },
         kAllSizes},
        {"explain-other-version", true, // the user selected a different version during the work
         [](Stage& stage) {
             stage.loadHarp();
             stage.click("Explain sound design and composition");
             stage.processor->editSession([id = stage.firstTrack()](auto& c) { c.selectVersion(id, 0); });
             stage.waitUntilIdle();
             stage.scrollSidePanelToEnd();
         },
         kAllSizes},
        {"explain-failure", true,
         [](Stage& stage) {
             stage.fake.agent->answerError(kLongError);
             stage.editor();
             stage.explain();
             stage.scrollSidePanelToEnd();
         },
         kAllSizes},
        {"explain-failure-old-text", true,
         [](Stage& stage) {
             stage.showExplanation();
             stage.fake.agent->answerError(kLongError);
             stage.explain();
         },
         kAllSizes},
        {"explain-code", true,
         [](Stage& stage) {
             stage.showExplanation();
             stage.click("Code");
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
                 "GrooveLM cannot write in the folder /Users/me/Music/Recordings. Allow it in System "
                 "Settings, "
                 "Privacy & Security, Files and Folders, or select a different folder in the Session menu.");
         }},
        {"debug-empty", true, [](Stage& stage) { stage.openDebugPanel(); }, kDebugSizes},
        {"debug-requests", true,
         [](Stage& stage) {
             stage.addOldRequests();
             stage.askModel();
             stage.openDebugPanel();
         },
         kDebugSizes},
        {"debug-answer", true,
         [](Stage& stage) {
             stage.startRequestLog();
             stage.answerPart(kLongModelId);
             stage.generate();
             stage.waitFor([&] { return stage.session().tracks.front().versions.size() == 2; });
             stage.openDebugPanel();
             stage.clickInDebugPanel("Answer");
             stage.findInDebugPanel("knob");
         },
         kDebugSizes},
        {"debug-error", true,
         [](Stage& stage) {
             stage.startRequestLog();
             stage.fake.agent->answerError(kLongError);
             stage.generate();
             stage.waitForPhase(TrackPhase::ready);
             stage.openDebugPanel();
             stage.clickInDebugPanel("Error");
         },
         kDebugSizes},
    };
}

void play(octet::PluginProcessor& processor) {
    processor.transport().play();
    juce::AudioBuffer<float> audio(processor.getTotalNumOutputChannels(), kBlockSize);
    juce::MidiBuffer midi;
    for (int i = 0; i < kBlocks; ++i)
        processor.processBlock(audio, midi);
}

bool writeImage(const juce::Image& image, const juce::File& file) {
    file.deleteFile();
    juce::FileOutputStream stream(file);
    const bool isWritten = stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
    std::cout << (isWritten ? "Written: " : "Not written: ") << file.getFullPathName() << "\n";
    return isWritten;
}

bool writePicture(Stage& stage, juce::Point<int> size, const juce::File& file) {
    auto& part = stage.shownPart();
    part.setSize(size.x, size.y);
    play(*stage.processor);
    part.createComponentSnapshot(part.getLocalBounds()); // a button stays pressed until it is painted
    stage.runTimers(0.3);                                // the timers update the views
    const auto image = part.createComponentSnapshot(part.getLocalBounds(), true, 2.0f);
    return writeImage(image, file);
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

bool writeSplash(const juce::File& folder) {
    octet::SplashContent splash("Version " JucePlugin_VersionString);
    const auto image = splash.createComponentSnapshot(splash.getLocalBounds(), true, 2.0f);
    return writeImage(image, folder.getChildFile("splash.png"));
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) {
        std::cerr << "Use: octet_ui_snapshot folder [session.groovelm | scene]\n";
        return 2;
    }
    const juce::ScopedJuceInitialiser_GUI juceIsRunning;
    const auto current = juce::File::getCurrentWorkingDirectory();
    const auto folder = current.getChildFile(juce::String::fromUTF8(argv[1]));
    const auto choice = juce::String::fromUTF8(argc == 3 ? argv[2] : "");
    const bool isFile = choice.endsWith(".groovelm") || choice.endsWith(".octet");
    const auto session = isFile ? current.getChildFile(choice) : juce::File();
    if (!folder.createDirectory()) {
        std::cerr << "Cannot make the folder.\n";
        return 1;
    }
    if (session != juce::File())
        return writeSession(folder, session) ? 0 : 1;
    bool isGood = choice.isNotEmpty() || (writeSession(folder, session) && writeSplash(folder));
    bool isFound = choice.isEmpty();
    for (const auto& scene : makeScenes()) {
        if (!juce::String(scene.name).startsWith(choice))
            continue;
        isFound = true;
        isGood &= writeScene(folder, scene);
    }
    if (!isFound)
        std::cerr << "No scene has this name.\n";
    return isGood && isFound ? 0 : 1;
}
