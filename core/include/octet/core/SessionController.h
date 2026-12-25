// Connects the session data, the backend and the engine. The interface and the plugin use only this class.
//
// All functions belong to the message thread. Slow work (check, load) runs on one worker thread; its results
// arrive in update(), which the owner calls from a timer (about 30 times each second).
#pragma once
#include "octet/core/Backend.h"
#include "octet/core/Engine.h"
#include "octet/core/ModelProvider.h"
#include "octet/core/PartJson.h"
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace octet {

enum class TrackPhase {
    empty,           // no version for this track
    ready,           // plays
    loading,         // the instrument is prepared
    reading,         // G11: the model reads the prompt and replaces names
    writing,         // G11: the model writes the track
    checking,        // G11
    repairing,       // G11: the model corrects the track
    needsGeneration, // S3: no version for the session backend
    unavailable      // S5: the backend is not installed
};
std::string_view name(TrackPhase);

struct TrackStatus {
    TrackPhase phase = TrackPhase::empty;
    /// Reason of the last failure, or information; empty if there is none (G7). If the tracks together need
    /// much processor time, each track that plays has this information.
    std::string message;
    bool failed = false;
};

class SessionController {
public:
    /// registry and engine must live longer than the controller. Tests can give their own clock.
    SessionController(BackendRegistry& registry, Engine& engine, Engine::Clock = nullptr);
    ~SessionController(); // cancels all work and joins the threads

    const Session& session() const noexcept;
    /// Increases with each change of session or status, so the interface knows when to draw.
    std::uint64_t revision() const noexcept;
    TrackStatus status(std::uint64_t trackId) const;
    /// True while a track waits for a version that is not in the session yet: a new part, an example or a
    /// version from the list. A save at this time does not have the change. isBusy() is not the same, because
    /// it is also true while the instruments of an opened session load.
    bool hasPendingChange() const noexcept;
    /// Increases when such a change arrives in the session. The host must then know that its project changed.
    /// revision() is not the same, because automation, the tempo and messages also increase it.
    std::uint64_t versionChanges() const noexcept;

    /// Called for each value that belongs to a host parameter after the controller changed it by itself
    /// (new part, version change, load, undo). The plugin copies the value to its host parameter.
    enum class Param { volume, pan, mute, solo, knob1, knob2, knob3, knob4 };
    std::function<void(int slot, Param, float value)> onParameterChanged; // knobs: position 0..1

    // --- session ---
    void newSession();
    /// Four example tracks of the backend (G12, first run).
    void loadExampleSession();
    void replaceSession(Session);
    void setTempo(double);
    void setScale(Scale);
    void setBars(int);
    /// S3, S4: keeps every version; tracks without a version for that backend need generation.
    void setBackend(const std::string& id);

    // --- tracks ---
    std::optional<std::uint64_t> addTrack(); // empty at 16 tracks (T1)
    std::optional<std::uint64_t> duplicateTrack(std::uint64_t id);
    void removeTrack(std::uint64_t id);
    bool canUndoRemove() const;
    void undoRemove(); // restores position, slot and all versions; if the slot is taken, uses a free slot
    void moveTrack(std::uint64_t id, int newIndex); // slots do not change (T2)
    void setPrompt(std::uint64_t id, std::string);
    void toggleStep(std::uint64_t id, int step); // T8

    // Values from the interface or from host automation. They do not call onParameterChanged.
    void setVolume(std::uint64_t id, double);
    void setPan(std::uint64_t id, double);
    void setMute(std::uint64_t id, bool);
    void setSolo(std::uint64_t id, bool);
    /// `byUser` locks the knob (K4). Host automation does not lock it.
    void setKnobPosition(std::uint64_t id, int knob, double position, bool byUser);
    void resetKnob(std::uint64_t id, int knob); // to the starting value (K3); calls onParameterChanged
    void setKnobLocked(std::uint64_t id, int knob, bool);

    // --- generation ---
    /// The provider and the model for the next generations (M1, M6). A generation that runs keeps its
    /// provider. Null: no provider. All generations then stop, so nothing more goes to a provider (Q8).
    void setProvider(std::shared_ptr<ModelProvider>, std::string model);
    /// Writes a new version from the prompt of the track, with the model (G1 to G7, G10, G11). The steps are:
    /// 1. The model replaces names in the prompt (G2). A text without a change since the last time does not
    ///    need this step. The track then shows the new text.
    /// 2. The model writes the part.
    /// 3. The part goes through the same steps as in importPart(). If it fails, the model gets the reason and
    ///    corrects the part one time (G6).
    /// 4. If a knob of the first part does nothing (K7), the part plays and the model repairs it at the same
    ///    time. The repaired part takes over when the loop starts again. If the user selected a different
    ///    version or changed a knob or a step, it goes only into the list. If it is not better, it is
    ///    dropped.
    /// Different tracks can do this at the same time. Only cancelWork(), a new generation, a different
    /// session or backend, the removal of the track, and setProvider(nullptr) stop a generation.
    void generate(std::uint64_t id);
    /// The number of tracks that wait for an answer of a model (M8: "working").
    int waitingForModel() const noexcept;
    static constexpr double kGenerationTimeoutSeconds = 150.0; // G10, for all steps together

    // --- parts and versions ---
    /// Reads a part in the JSON answer format, checks it on the worker and, if it passes, adds a version and
    /// plays it. If it fails, the current version continues and status() has the reason (G5, G7). If the user
    /// locks a knob before the part plays, the part gets this knob and a new check (K4). A knob that the user
    /// unlocks in this time stays in the part, without the lock.
    void importPart(std::uint64_t id, std::string json, VersionOrigin origin = VersionOrigin::imported);
    void loadExample(std::uint64_t id, int exampleIndex);
    void cancelWork(std::uint64_t id);                      // G10
    void selectVersion(std::uint64_t id, int versionIndex); // G9: other tracks do not stop

    // --- lifecycle ---
    /// Loads all instruments again for new playback settings. Blocks until they are ready, because the host
    /// must not start a bounce before (H3). Call it while audio is stopped, after Engine::prepare. A version
    /// that did not load with this sample rate stays without sound until the user selects it again. A
    /// repaired part that waits for the start of the loop plays at once.
    void prepare(const PlaybackSettings&);
    /// Takes results from the worker and frees engine garbage.
    void update();
    /// True while the worker has work. For tests and offline rendering. Requests to a model do not count: a
    /// bounce must not wait for them.
    bool isBusy() const;
    /// Blocks until the worker has no work, and applies the results. Does not wait for a model.
    void waitUntilIdle();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace octet
