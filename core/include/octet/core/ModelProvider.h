// The provider contract (requirements M1 to M8): send a request, receive a structured answer, cancel.
//
// The generation code uses only this interface, so it is the same for a model API and for an agent tool.
#pragma once
#include "octet/core/CancelToken.h"
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

/// M8. The state "working" is not here: the controller knows which tracks wait for an answer.
enum class ConnectionState {
    notConnected, // no provider, or a provider without a key
    notSignedIn,  // the agent tool needs a sign-in, or the API refuses the key
    connected,
    rateLimited,
    error // for example no network, or the app with the agent tool is not open
};
std::string_view name(ConnectionState); // in the core library

struct ConnectionStatus {
    ConnectionState state = ConnectionState::notConnected;
    /// What is wrong and what the user can do, in full sentences. Empty if the state is `connected`.
    std::string message;
    bool operator==(const ConnectionStatus&) const = default;
};

/// Can the model hear audio (F5)? `unknown`: the provider selects the model, and GrooveLM cannot see which
/// one.
enum class AudioInput { none, unknown, supported };

/// The selected part of an audio file as a WAV file: PCM, 16 bits, mono, 44.1 kHz, without a name or tags.
struct AudioClip {
    std::string wav;
};
/// Only a provider that attaches the clip adds this text, after the prompt. Thus a request without the audio
/// never says that there is audio. It is here, because the providers do not link the core library.
inline std::string_view attachedClipNote() {
    return "The clip is attached as audio. Listen to it. If it does not agree with a measured value, trust "
           "the value only if its confidence is high.";
}
/// ModelAnswer::error if the service refused a request because of its clip.
inline constexpr const char* kClipRefused =
    "The provider did not accept the audio. Select a different model, or remove the audio file.";

struct ModelChoice {
    std::string id;   // empty: the provider selects the model
    std::string name; // for the user
    /// False: nobody measured the quality of its tracks. The interface shows such a model only if the user
    /// asks for all models.
    bool isTested = true;
    /// The interface shows it also if the user does not ask for all models.
    bool isInShortList = false;
    AudioInput audio = AudioInput::none;
    bool operator==(const ModelChoice&) const = default;
};

struct ModelRequest {
    /// Instructions that are the same for many requests. A provider can keep them in a cache.
    std::string system;
    std::string prompt;
    /// JSON Schema of the answer. It has only standard keywords, and no limits for numbers or lengths.
    std::string schema;
    std::string model; // ModelChoice::id
    /// A small task that needs a fast answer and little thought. The provider can use a small model for it,
    /// and not `model`.
    bool isSimple = false;
    /// F5. Null: no audio. The user permitted the upload. A provider that sends the clip adds
    /// attachedClipNote() after the prompt, and sets ModelAnswer::usedAudio. It never writes the clip into a
    /// file or into an error.
    std::shared_ptr<const AudioClip> clip = nullptr;
};

struct ModelAnswer {
    /// The JSON text of the answer. Empty if the request failed.
    std::string text;
    /// Why the request failed, for the user, in full sentences. Empty if there is an answer.
    std::string error;
    /// The model that wrote the answer, if the provider tells it (M6). If not, the model of the request.
    std::string model;
    /// The model wrote more than one answer, because the first one had a format that cannot be used. The
    /// measurement counts it as a failure of the first try.
    bool isRepeated = false;
    /// The model got the clip of the request (F5).
    bool usedAudio = false;
};

class ModelProvider {
public:
    virtual ~ModelProvider() = default;
    virtual std::string id() const = 0;   // stable, for the settings
    virtual std::string name() const = 0; // for the version list, for example "Claude API"

    // Any thread. These functions return at once: no network, no file and no wait for a request.
    virtual ConnectionStatus status() const = 0;
    /// The first one is the default. The list can change after refresh().
    virtual std::vector<ModelChoice> models() const = 0;

    // Request threads only, never the message thread or the audio thread (M7). Different threads can call
    // them at the same time. Both return soon after token.cancel(), and both update status().
    /// Finds out if the provider can take a request, without a request to a model.
    virtual void refresh(CancelToken&) = 0;
    virtual ModelAnswer send(const ModelRequest&, CancelToken&) = 0;
};

} // namespace octet
