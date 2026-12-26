// The connection to the model: the choice of the user, the providers and their state (M1 to M8).
//
// All instances of the plugin in one program share one object. Slow work (the keychain, the network, the
// companion app) runs on one thread of this object, or on the request threads of the controllers.
#pragma once
#include "octet/agent/AgentProvider.h"
#include "octet/core/ModelProvider.h"
#include "octet/http/ApiProvider.h"
#include "octet/http/KeyStore.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace octet {

class ModelConnection {
public:
    enum class Route {
        none,      // the user works without a model (G12)
        agent,     // M2: an agent tool, which the companion app or the standalone app starts
        claudeApi, // M3: the Claude API with a key
        openRouter // M3: OpenRouter with a key
    };

    /// A route that uses a model API with a key of the user (M3).
    struct Api {
        std::shared_ptr<ApiProvider> provider;
        std::shared_ptr<KeyStore> keys;
    };

    /// Tests give their own parts, so that they never use the keychain, the network or the settings of the
    /// user.
    struct Parts {
        std::shared_ptr<ModelProvider> agent;
        std::map<Route, Api> apis;
        juce::File settingsFile;
        std::function<bool()> isAgentInstalled; // looks for files only
        /// The next refresh() of `agent` starts the tool for a new look and forgets a limit of the plan. So
        /// only the user asks for it. Returns at once.
        std::function<void()> lookAgainAtAgent;
        bool startsAgentTool = false; // this program needs no other one for the agent tool
    };
    explicit ModelConnection(Parts);
    /// Waits for the thread. If the system asks the user for permission to use the keychain at this moment,
    /// it waits for the answer.
    ~ModelConnection();

    /// The object with the real parts, for all instances in this program. The standalone app calls it first,
    /// with the server for the agent tool. A plugin gives none.
    static std::shared_ptr<ModelConnection> shared(AgentProvider::ServerStarter = {});

    /// What the interface shows about the key of one API route.
    struct KeyView {
        bool isBusy = false;          // the key is on its way to or from the keychain
        juce::String problem;         // of the last saveKey() or removeKey()
        std::optional<bool> isStored; // empty: not known, because GrooveLM did not use this key yet
        int finishedTasks = 0;        // increases also if the result is the same as before
        bool operator==(const KeyView&) const = default;
    };

    /// What the interface shows. It is a copy.
    struct View {
        bool isSetUp = false; // false: show the first-run screen (M4, Q8)
        Route route = Route::none;
        ConnectionStatus status;
        juce::String providerName;       // empty without a route
        std::vector<ModelChoice> models; // empty without a route
        std::string model;               // of the next generation; a ModelChoice::id
        bool isChecking = false;         // `status` can be out of date, and the new one comes soon
        bool isAgentInstalled = false;
        bool startsAgentTool = false;  // see Parts
        std::map<Route, KeyView> keys; // one for each API route
        bool operator==(const View&) const = default;
        /// Does `model` accept audio (F5)? Empty if the provider does not offer the model now.
        std::optional<AudioInput> audioInput() const;
    };

    // --- any thread, returns at once ---
    View view() const;
    /// Null if there is no route, or before the user finished the first-run screen: no text goes to a
    /// provider before the user knows about it (Q8).
    std::shared_ptr<ModelProvider> provider() const;
    /// Increases when provider() or View::model changes.
    std::uint64_t choiceRevision() const noexcept { return choiceRevision_.load(); }

    /// The user chose a route. This also ends the first run.
    void chooseRoute(Route);
    void chooseModel(const std::string& id); // of the current route
    /// The user permits that the audio of a prompt goes to a provider (F5). This is for all routes and all
    /// programs with GrooveLM, and it stays for the next start.
    bool mayUploadAudio() const;
    /// `isAsked` tells if the question of the user was about this view. If not, for example because a
    /// different program changed the route, GrooveLM stores no permission and returns false.
    bool permitAudio(const std::function<bool(const View&)>& isAsked);
    // For an API route, which does not have to be the current one. The text goes to the keychain only (M5).
    void saveKey(Route, std::string key);
    void removeKey(Route);
    /// Looks at the provider again now.
    void checkNow();

    /// The state is only up to date while a Watcher exists, for example an open editor (M8). Without one,
    /// the connection sends nothing.
    class Watcher {
    public:
        explicit Watcher(ModelConnection& connection) : connection_(connection) { connection_.watch(1); }
        ~Watcher() { connection_.watch(-1); }
        Watcher(const Watcher&) = delete;
        Watcher& operator=(const Watcher&) = delete;

    private:
        ModelConnection& connection_;
    };

private:
    struct Choice { // in the settings file
        bool isSetUp = false;
        Route route = Route::none;
        std::map<std::string, std::string> models; // by the id of the provider
        bool operator==(const Choice&) const = default;
    };
    /// A new random text for each new or removed key. It is in the settings file, so that the other programs
    /// with GrooveLM read the keychain again. It tells nothing about the key (M5).
    using KeyRevisions = std::map<Route, juce::String>;

    enum class KeyAction { save, remove };
    struct KeyTask {
        Route route;
        KeyAction action;
        std::string key;
    };
    using Lock = std::unique_lock<std::mutex>;

    void watch(int change);
    void run();
    // With mutex_. Before each change of the settings, readSettings() gets the changes of other programs.
    void readSettings(); // does nothing if the file did not change
    void changeChoice(Choice);
    void changeKeyRevisions(KeyRevisions);
    void writeSettings();
    std::shared_ptr<ModelProvider> chosenProvider() const; // with mutex_
    View makeView() const;                                 // with mutex_
    std::string chosenModel() const;                       // with mutex_
    void checkAgain();                                     // with mutex_
    void cancelLook();                                     // with mutex_
    void startKeyTask(KeyTask);
    // On the thread, with mutex_. They open the lock during the slow work.
    void runKeyTask(Lock&);
    void refresh(ModelProvider&, Lock&);
    bool isRefreshDue(const ModelProvider&) const;
    void learnFromStatus(const ModelProvider&);

    const Parts parts_;
    std::atomic<std::uint64_t> choiceRevision_{1};
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    Choice choice_;
    KeyRevisions keyRevisions_;
    bool isAudioPermitted_ = false; // in the settings file
    juce::String settingsText_; // the last content of the file
    bool isAgentInstalled_ = false;
    std::map<Route, KeyView> keys_;
    std::deque<KeyTask> keyTasks_;
    bool mustCheck_ = false;
    bool isChecking_ = false; // the refresh that mustCheck_ started runs now
    std::optional<std::chrono::steady_clock::time_point> lastRefresh_;
    int watchers_ = 0;
    CancelToken* look_ = nullptr; // of the refresh that runs now
    bool stop_ = false;
    std::thread thread_; // last: it uses all other members
};

} // namespace octet
