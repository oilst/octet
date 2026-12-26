#include "octet/core/RequestLog.h"
#include "json_io.h"
#include <algorithm>
#include <chrono>
#include <set>
#include <utility>

namespace octet {
namespace {

constexpr std::string_view kJsonSpace = " \t\r\n";

std::int64_t steadyNanoseconds() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

std::int64_t millisecondsSince1970() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

/// The name for the user, or the id of a model that is not in the list of the provider.
std::string modelName(const ModelProvider& provider, const std::string& id) {
    for (const ModelChoice& choice : provider.models())
        if (choice.id == id)
            return choice.name;
    return id.empty() ? "Default model" : id;
}

double secondsOf(const AudioClip& clip) {
    constexpr std::size_t kHeaderBytes = 44;
    constexpr double kBytesPerSecond = 44100.0 * 2.0; // see AudioClip
    return static_cast<double>(clip.wav.size() - std::min(clip.wav.size(), kHeaderBytes)) / kBytesPerSecond;
}

} // namespace

std::string_view name(RequestStep step) {
    switch (step) {
    case RequestStep::names:
        return "Names";
    case RequestStep::write:
        return "Write";
    case RequestStep::repair:
        return "Repair";
    case RequestStep::explain:
        return "Explain";
    }
    return "Write";
}

std::string_view name(RequestState state) {
    switch (state) {
    case RequestState::working:
        return "Working";
    case RequestState::answer:
        return "Answer";
    case RequestState::error:
        return "Error";
    case RequestState::cancelled:
        return "Cancelled";
    }
    return "Error";
}

RequestLog::RequestLog(Clock clock) : clock_(clock != nullptr ? clock : steadyNanoseconds) {}

std::uint64_t RequestLog::begin(RequestSource source, const ModelProvider& provider,
                                const ModelRequest& request) {
    auto entry = std::make_shared<LoggedRequest>();
    entry->source = std::move(source);
    entry->startedAt = millisecondsSince1970();
    entry->provider = provider.name();
    entry->model = modelName(provider, request.model);
    entry->prompt = std::make_shared<const std::string>(request.prompt);
    if (request.clip != nullptr)
        entry->clipSeconds = secondsOf(*request.clip);

    const std::lock_guard lock(mutex_);
    entry->number = ++lastNumber_;
    entry->instructions = share(request.system, &LoggedRequest::instructions);
    entry->schema = share(request.schema, &LoggedRequest::schema);
    entries_.push_back({std::move(entry), clock_()});
    removeOldEntries();
    ++revision_;
    return lastNumber_;
}

void RequestLog::finish(std::uint64_t number, const ModelProvider& provider, const ModelAnswer& answer,
                        bool isCancelled) {
    // Before the lock, because the list of the models can be long.
    const std::string model = answer.model.empty() ? std::string() : modelName(provider, answer.model);

    const std::lock_guard lock(mutex_);
    const auto place = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const Entry& entry) { return entry.request->number == number; });
    if (place == entries_.end())
        return;
    auto finished = std::make_shared<LoggedRequest>(*place->request);
    finished->seconds = static_cast<double>(clock_() - place->start) * 1e-9;
    finished->state = isCancelled             ? RequestState::cancelled
                      : answer.error.empty() ? RequestState::answer
                                             : RequestState::error;
    if (!model.empty())
        finished->model = model;
    finished->answer = answer.text;
    finished->error = answer.error;
    place->request = std::move(finished);
    removeOldEntries();
    ++revision_;
}

void RequestLog::clear() {
    const std::lock_guard lock(mutex_);
    std::erase_if(entries_,
                  [](const Entry& entry) { return entry.request->state != RequestState::working; });
    ++revision_;
}

RequestLog::Entries RequestLog::entries() const {
    const std::lock_guard lock(mutex_);
    Entries result;
    result.reserve(entries_.size());
    for (const Entry& entry : entries_)
        result.push_back(entry.request);
    return result;
}

double RequestLog::seconds(const LoggedRequest& request) const {
    if (request.state != RequestState::working)
        return request.seconds;
    const std::lock_guard lock(mutex_);
    for (const Entry& entry : entries_)
        if (entry.request->number == request.number)
            return static_cast<double>(clock_() - entry.start) * 1e-9;
    return request.seconds;
}

std::uint64_t RequestLog::revision() const {
    const std::lock_guard lock(mutex_);
    return revision_;
}

/// The text of an entry that has the same one, or a copy.
LoggedRequest::Text RequestLog::share(const std::string& text,
                                      LoggedRequest::Text LoggedRequest::* place) const {
    for (const Entry& entry : entries_)
        if (const auto& known = (*entry.request).*place; *known == text)
            return known;
    return std::make_shared<const std::string>(text);
}

/// A text that entries share counts one time.
std::size_t RequestLog::textBytes() const {
    std::set<const std::string*> texts;
    std::size_t bytes = 0;
    for (const Entry& entry : entries_) {
        const LoggedRequest& request = *entry.request;
        for (const auto* text : {request.instructions.get(), request.schema.get(), request.prompt.get(),
                                 &request.answer, &request.error})
            if (texts.insert(text).second)
                bytes += text->size();
    }
    return bytes;
}

void RequestLog::removeOldEntries() {
    while (entries_.size() > kMaxEntries || textBytes() > kMaxTextBytes)
        entries_.pop_front();
}

// --- JSON ---

/// Changes only the space between the values. A text that is read and written again can lose digits and
/// members.
std::string indentedJson(const std::string& text) {
    constexpr std::size_t kMaxIndentedDepth = 16; // hostile text must not become much longer
    if (text.size() > kMaxIndentedBytes || !Json::accept(text))
        return text;
    std::string result;
    std::size_t depth = 0;
    bool isInString = false;
    const auto startLine = [&] {
        result += '\n';
        result.append(2 * std::min(depth, kMaxIndentedDepth), ' ');
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (result.size() > kMaxIndentedBytes)
            return text;
        const char c = text[i];
        if (isInString) {
            result += c;
            if (c == '\\')
                result += text[++i]; // a string of a JSON text never ends here
            isInString = c != '"';
        } else if (c == '"') {
            result += c;
            isInString = true;
        } else if (c == '{' || c == '[') {
            result += c;
            ++depth;
            if (const char next = text[text.find_first_not_of(kJsonSpace, i + 1)]; next != '}' && next != ']')
                startLine();
        } else if (c == '}' || c == ']') {
            --depth;
            if (result.back() != '{' && result.back() != '[')
                startLine();
            result += c;
        } else if (c == ',') {
            result += c;
            startLine();
        } else if (c == ':') {
            result += ": ";
        } else if (kJsonSpace.find(c) == std::string_view::npos) {
            result += c;
        }
    }
    return result;
}

} // namespace octet
