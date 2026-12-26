#include "model/ModelConnection.h"
#include "octet/agent/AgentProvider.h"
#include "octet/agent/CompanionAddress.h"
#include "octet/claude/ClaudeProvider.h"
#include "octet/macos/Keychain.h"
#include "octet/macos/UrlSessionTransport.h"
#include "octet/openrouter/OpenRouterProvider.h"
#include "plugin/UserFile.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

using Clock = std::chrono::steady_clock;

constexpr auto kLookInterval = std::chrono::milliseconds(1000); // M8: the state is less than 2 s old
/// An API is on the internet, and each generation also updates the state. So GrooveLM asks it only while
/// there is a problem, to find the end of the problem.
constexpr auto kApiRetryInterval = std::chrono::seconds(15);

juce::String toText(const std::string& text) {
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

/// The names in the settings file. They must not change.
constexpr std::pair<ModelConnection::Route, const char*> kRouteNames[] = {
    {ModelConnection::Route::none, "none"},
    {ModelConnection::Route::agent, AgentProvider::kId},
    {ModelConnection::Route::claudeApi, ClaudeProvider::kId},
    {ModelConnection::Route::openRouter, OpenRouterProvider::kId}};

const char* routeName(ModelConnection::Route route) {
    return std::find_if(std::begin(kRouteNames), std::end(kRouteNames),
                        [&](const auto& entry) { return entry.first == route; })
        ->second;
}

/// A name that is not known, for example from a later version of GrooveLM, means no provider.
ModelConnection::Route routeFromName(const juce::String& name) {
    const auto* found = std::find_if(std::begin(kRouteNames), std::end(kRouteNames),
                                     [&](const auto& entry) { return name == entry.second; });
    return found != std::end(kRouteNames) ? found->first : ModelConnection::Route::none;
}

/// A pasted key often has a line end.
std::string trimmed(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\r\n");
    return start == std::string::npos ? std::string()
                                      : text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}

template <typename Provider>
ModelConnection::Api makeApi(const std::shared_ptr<HttpTransport>& transport, const char* service,
                             const char* label) {
    auto keys = std::make_shared<Keychain>(service, label);
    return {std::make_shared<Provider>(transport, [keys] { return keys->read(); }), keys};
}

ModelConnection::Parts makeRealParts(AgentProvider::ServerStarter startServer) {
    using Route = ModelConnection::Route;
    const auto transport = std::make_shared<UrlSessionTransport>();
    ModelConnection::Parts parts;
    parts.startsAgentTool = startServer != nullptr;
    const auto agent = std::make_shared<AgentProvider>(defaultCompanionSocket(), std::move(startServer));
    parts.agent = agent;
    parts.lookAgainAtAgent = [agent] { agent->lookAgain(); };
    parts.apis[Route::claudeApi] =
        makeApi<ClaudeProvider>(transport, "claude-api", "GrooveLM: Claude API key");
    parts.apis[Route::openRouter] =
        makeApi<OpenRouterProvider>(transport, "openrouter", "GrooveLM: OpenRouter key");
    parts.settingsFile = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                             .getChildFile("Application Support/GrooveLM/model.json");
    parts.isAgentInstalled = [] { return !findInstalledAgentTool().empty(); };
    return parts;
}

} // namespace

ModelConnection::ModelConnection(Parts parts) : parts_(std::move(parts)) {
    {
        const std::lock_guard lock(mutex_);
        for (const auto& [route, api] : parts_.apis)
            keys_[route];
        readSettings();
        isAgentInstalled_ = parts_.isAgentInstalled();
    }
    thread_ = std::thread([this] { run(); });
}

ModelConnection::~ModelConnection() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
        cancelLook();
    }
    wake_.notify_all();
    thread_.join();
}

std::shared_ptr<ModelConnection> ModelConnection::shared(AgentProvider::ServerStarter startServer) {
    static std::mutex mutex;
    static std::weak_ptr<ModelConnection> current;
    const std::lock_guard lock(mutex);
    auto connection = current.lock();
    if (connection == nullptr)
        current = connection = std::make_shared<ModelConnection>(makeRealParts(std::move(startServer)));
    return connection;
}

// --- the choice ---

std::shared_ptr<ModelProvider> ModelConnection::chosenProvider() const {
    if (!choice_.isSetUp)
        return nullptr;
    if (choice_.route == Route::agent)
        return parts_.agent;
    const auto api = parts_.apis.find(choice_.route);
    return api != parts_.apis.end() ? api->second.provider : nullptr;
}

/// The model that the user chose, or else the default of the provider. A model that is not in the list stays:
/// the list of the agent tool is empty while no server for it runs.
std::string ModelConnection::chosenModel() const {
    const auto provider = chosenProvider();
    if (provider == nullptr)
        return {};
    const auto found = choice_.models.find(provider->id());
    if (found != choice_.models.end())
        return found->second;
    const auto models = provider->models();
    return models.empty() ? std::string() : models.front().id;
}

ModelConnection::View ModelConnection::view() const {
    const std::lock_guard lock(mutex_);
    return makeView();
}

ModelConnection::View ModelConnection::makeView() const {
    View view;
    view.isSetUp = choice_.isSetUp;
    view.route = choice_.route;
    view.isAgentInstalled = isAgentInstalled_;
    view.startsAgentTool = parts_.startsAgentTool;
    view.keys = keys_;
    if (const auto provider = chosenProvider()) {
        view.status = provider->status();
        view.isChecking = isChecking_ || (mustCheck_ && watchers_ > 0);
        view.providerName = toText(provider->name());
        view.models = provider->models();
        view.model = chosenModel();
    }
    return view;
}

std::optional<AudioInput> ModelConnection::View::audioInput() const {
    const auto offered = std::find_if(models.begin(), models.end(),
                                      [&](const ModelChoice& choice) { return choice.id == model; });
    return offered != models.end() ? std::optional(offered->audio) : std::nullopt;
}

std::shared_ptr<ModelProvider> ModelConnection::provider() const {
    const std::lock_guard lock(mutex_);
    return chosenProvider();
}

void ModelConnection::changeChoice(Choice choice) {
    if (choice == choice_)
        return;
    const bool isNewRoute = choice.route != choice_.route || choice.isSetUp != choice_.isSetUp;
    choice_ = std::move(choice);
    ++choiceRevision_;
    if (!isNewRoute) // a different model has the same connection
        return;
    checkAgain();
}

/// The providers keep a key in memory. They must not use it after a different program changed it.
void ModelConnection::changeKeyRevisions(KeyRevisions revisions) {
    for (const auto& [route, api] : parts_.apis) {
        if (revisions[route] == keyRevisions_[route])
            continue;
        api.provider->forgetKey();
        keys_.at(route).isStored.reset();
        if (chosenProvider() == api.provider)
            checkAgain();
    }
    keyRevisions_ = std::move(revisions);
}

void ModelConnection::chooseRoute(Route route) {
    {
        const std::lock_guard lock(mutex_);
        readSettings();
        Choice choice = choice_;
        choice.isSetUp = true;
        choice.route = route;
        changeChoice(std::move(choice));
        writeSettings();
    }
    wake_.notify_all();
}

void ModelConnection::chooseModel(const std::string& id) {
    const std::lock_guard lock(mutex_);
    const auto provider = chosenProvider();
    if (provider == nullptr)
        return;
    readSettings(); // the route can change here, but the model is for the provider before
    Choice choice = choice_;
    choice.models[provider->id()] = id;
    changeChoice(std::move(choice));
    writeSettings();
}

bool ModelConnection::mayUploadAudio() const {
    const std::lock_guard lock(mutex_);
    return isAudioPermitted_;
}

bool ModelConnection::permitAudio(const std::function<bool(const View&)>& isAsked) {
    const std::lock_guard lock(mutex_);
    readSettings();
    if (!isAsked(makeView()))
        return false;
    isAudioPermitted_ = true;
    writeSettings();
    return true;
}

/// Other programs with GrooveLM change the file also. A file with an error counts as no file.
void ModelConnection::readSettings() {
    const auto text = parts_.settingsFile.loadFileAsString();
    if (text == settingsText_)
        return;
    settingsText_ = text;
    const auto json = juce::JSON::parse(text);
    Choice choice;
    choice.isSetUp = json.getProperty("setUp", false);
    choice.route = routeFromName(json.getProperty("provider", {}).toString());
    if (const auto* models = json.getProperty("models", {}).getDynamicObject())
        for (const auto& [provider, model] : models->getProperties())
            choice.models[provider.toString().toStdString()] = model.toString().toStdString();
    // Each other value than `true` is no permission. An old file does not have the member (F5).
    const juce::var isPermitted = json.getProperty("isAudioPermitted", {});
    isAudioPermitted_ = isPermitted.isBool() && static_cast<bool>(isPermitted);
    const auto fileRevisions = json.getProperty("keyRevisions", {});
    KeyRevisions revisions;
    for (const auto& [route, api] : parts_.apis)
        revisions[route] = fileRevisions.getProperty(routeName(route), {}).toString();
    changeKeyRevisions(std::move(revisions));
    changeChoice(std::move(choice));
}

/// The file never has the key (M5). If the disk refuses it, the choice stays until the program ends.
void ModelConnection::writeSettings() {
    auto* models = new juce::DynamicObject();
    for (const auto& [provider, model] : choice_.models)
        models->setProperty(toText(provider), toText(model));
    auto* revisions = new juce::DynamicObject();
    for (const auto& [route, revision] : keyRevisions_)
        revisions->setProperty(routeName(route), revision);
    auto* object = new juce::DynamicObject();
    object->setProperty("setUp", choice_.isSetUp);
    object->setProperty("provider", routeName(choice_.route));
    object->setProperty("models", models);
    object->setProperty("keyRevisions", revisions);
    object->setProperty("isAudioPermitted", isAudioPermitted_);
    const auto text = juce::JSON::toString(juce::var(object));
    if (parts_.settingsFile.getParentDirectory().createDirectory().wasOk() &&
        replaceUserFile(parts_.settingsFile, text.toStdString()))
        settingsText_ = text;
}

// --- the key ---

void ModelConnection::startKeyTask(KeyTask task) {
    {
        const std::lock_guard lock(mutex_);
        KeyView& view = keys_.at(task.route);
        view.isBusy = true;
        view.problem.clear();
        keyTasks_.push_back(std::move(task));
        cancelLook();
    }
    wake_.notify_all();
}

void ModelConnection::saveKey(Route route, std::string key) {
    startKeyTask({route, KeyAction::save, trimmed(key)});
}

void ModelConnection::removeKey(Route route) {
    startKeyTask({route, KeyAction::remove, {}});
}

void ModelConnection::runKeyTask(Lock& lock) {
    const KeyTask task = std::move(keyTasks_.front());
    keyTasks_.pop_front();
    const Api& api = parts_.apis.at(task.route);
    lock.unlock();
    std::string problem;
    if (task.action == KeyAction::remove)
        problem = api.keys->remove();
    else
        problem = task.key.empty() ? "The key is empty." : api.keys->write(task.key);
    api.provider->forgetKey();
    lock.lock();
    KeyView& view = keys_.at(task.route);
    view.problem = toText(problem);
    if (problem.empty()) {
        readSettings();
        keyRevisions_[task.route] = juce::Uuid().toString();
        writeSettings();
        view.isStored = task.action == KeyAction::save;
    }
    view.isBusy = std::any_of(keyTasks_.begin(), keyTasks_.end(),
                              [&](const KeyTask& next) { return next.route == task.route; });
    ++view.finishedTasks;
    mustCheck_ = true;
}

// --- the thread ---

void ModelConnection::checkAgain() {
    mustCheck_ = true;
    cancelLook();
}

/// A slow server must not stop the other work of the thread. The look starts again after that work.
void ModelConnection::cancelLook() {
    if (look_ == nullptr)
        return;
    look_->cancel();
    mustCheck_ = true;
}

void ModelConnection::checkNow() {
    // The key can be the problem, for example if the user refused the access. So read it again.
    for (const auto& [route, api] : parts_.apis)
        api.provider->forgetKey();
    {
        const std::lock_guard lock(mutex_);
        isAgentInstalled_ = parts_.isAgentInstalled();
        parts_.lookAgainAtAgent();
        checkAgain();
    }
    wake_.notify_all();
}

void ModelConnection::watch(int change) {
    {
        const std::lock_guard lock(mutex_);
        watchers_ += change;
        mustCheck_ |= change > 0;
    }
    wake_.notify_all();
}

bool ModelConnection::isRefreshDue(const ModelProvider& provider) const {
    if (&provider == parts_.agent.get())
        return true;
    const auto state = provider.status().state;
    const bool hasProblem = state == ConnectionState::error || state == ConnectionState::rateLimited;
    return hasProblem && (!lastRefresh_ || Clock::now() - *lastRefresh_ >= kApiRetryInterval);
}

/// The interface can thus tell if there is a key, and GrooveLM does not have to ask the keychain only for
/// this: macOS could show a question to the user.
void ModelConnection::learnFromStatus(const ModelProvider& provider) {
    const auto state = provider.status().state;
    if (state == ConnectionState::error) // for example no network, or no access to the keychain
        return;
    for (const auto& [route, api] : parts_.apis)
        if (api.provider.get() == &provider)
            keys_.at(route).isStored = state != ConnectionState::notConnected;
}

void ModelConnection::refresh(ModelProvider& provider, Lock& lock) {
    CancelToken token;
    look_ = &token;
    lock.unlock();
    provider.refresh(token);
    lock.lock();
    look_ = nullptr;
    lastRefresh_ = Clock::now();
    if (keyTasks_.empty() && !mustCheck_) // if not, the status can be about an old key
        learnFromStatus(provider);
}

void ModelConnection::run() {
    Lock lock(mutex_);
    for (;;) {
        wake_.wait_for(lock, kLookInterval,
                       [&] { return stop_ || !keyTasks_.empty() || (mustCheck_ && watchers_ > 0); });
        if (stop_)
            return;
        if (!keyTasks_.empty()) {
            runKeyTask(lock);
            continue;
        }
        readSettings();
        const bool mustCheck = std::exchange(mustCheck_, false); // a new Watcher sets it again
        const auto provider = watchers_ > 0 ? chosenProvider() : nullptr;
        if (provider == nullptr || !(mustCheck || isRefreshDue(*provider)))
            continue;
        isChecking_ = mustCheck;
        refresh(*provider, lock);
        isChecking_ = false;
    }
}

} // namespace octet
