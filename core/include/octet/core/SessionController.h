// Connects the session data, the backend and the engine. The interface and the plugin use only this class.
//
// All functions belong to the message thread. Slow work (check, load) runs on one worker thread; its results
// arrive in update(), which the owner calls from a timer (about 30 times each second).
#pragma once
#include "octet/core/AudioReference.h"
#include "octet/core/Backend.h"
#include "octet/core/Engine.h"
#include "octet/core/ModelProvider.h"
#include "octet/core/PartJson.h"
#include "octet/core/PatternEdit.h"
#include "octet/core/Preset.h"
#include "octet/core/RequestLog.h"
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
    bool isExplaining = false; // F12: a model writes an explanation. The phase does not change
    int explainedVersion = 0;  // the number of its version, or 0. The user can select a different one
    /// Why the last explanation of the current version failed, or empty.
    std::string explanationProblem = {};
};

/// The version that the interface shows. An edit of a version that is not current any more does nothing.
struct PatternTarget {
    std::uint64_t trackId = 0;
    int version = 0; // TrackVersion::number
};
/// Changes the data with the functions of PatternEdit.h. It can call several of them.
using PatternAction = std::function<PatternResult(PatternData&, const Scale& sessionScale)>;

class SessionController {
public:
    /// registry and engine must live longer than the controller. Tests can give their own clock.
    SessionController(BackendRegistry& registry, Engine& engine, Engine::Clock = nullptr);
    ~SessionController(); // cancels all work and joins the threads

    const Session& session() const noexcept;
    /// Increases with each change of session or status, so the interface knows when to draw.
    std::uint64_t revision() const noexcept;
    /// Increases when a different session opens. The ids of the tracks and the numbers of the versions start
    /// again in each session, so they do not tell the interface that a track is a different one.
    std::uint64_t sessionNumber() const noexcept;
    TrackStatus status(std::uint64_t trackId) const;
    /// True while a track waits for a version that is not in the session yet: a new part, an example or a
    /// version from the list. A save at this time does not have the change. isBusy() is not the same, because
    /// it is also true while the instruments of an opened session load. An explanation does not count.
    bool hasPendingChange() const noexcept;
    /// Increases when such a change arrives in the session. The host must then know that its project changed.
    /// revision() is not the same, because automation, the tempo and messages also increase it.
    std::uint64_t versionChanges() const noexcept;

    /// Called for each value that belongs to a host parameter after the controller changed it by itself
    /// (new part, version change, load, undo). The plugin copies the value to its host parameter.
    /// The knobs are at the end and in their order, so `knob1` plus the index gives the parameter of a knob.
    enum class Param {
        volume,
        pan,
        mute,
        solo,
        knob1,
        knob2,
        knob3,
        knob4,
        knob5,
        knob6,
        knob7,
        knob8,
        knob9,
        knob10,
        knob11,
        knob12,
        knob13,
        knob14,
        knob15,
        knob16
    };
    std::function<void(int slot, Param, float value)> onParameterChanged; // knobs: position 0..1

    /// In a plugin, the host can have automation of the knobs. A track then tells when it moves different
    /// knobs (F7). The default is false.
    void setPlugin(bool isPlugin);

    // --- session ---
    void newSession();
    /// Four example tracks of the backend (G12, first run).
    void loadExampleSession();
    void replaceSession(Session);
    void setTempo(double);
    void setScale(Scale);
    /// The global length: 1 to 4 bars. It does not accept the 8 bars of an old session.
    void setBars(int);
    /// S3, S4: keeps every version; tracks without a version for that backend need generation.
    void setBackend(const std::string& id);

    // --- tracks ---
    std::optional<std::uint64_t> addTrack(); // empty at 16 tracks (T1)
    std::optional<std::uint64_t> duplicateTrack(std::uint64_t id);
    void removeTrack(std::uint64_t id);
    /// The last removed track comes back, also if the history has newer changes. undoRemove() restores the
    /// position, the slot and all versions. If the slot is taken, it uses a free slot.
    bool canUndoRemove() const;
    void undoRemove();
    void moveTrack(std::uint64_t id, int newIndex); // slots do not change (T2)
    void setPrompt(std::uint64_t id, std::string);
    /// If it is on, the next requests have the notes of the other tracks that the user hears (F2).
    void setMatchHarmony(std::uint64_t id, bool);
    /// If it is on, the next generations change the current version and do not write a new sound (F4). The
    /// first sound of a track that is not an example sets it to on, if the user did not choose before.
    void setAdapt(std::uint64_t id, bool);
    /// If it is on, such a change keeps the notes and the settings of the steps.
    void setKeepComposition(std::uint64_t id, bool);
    void toggleStep(std::uint64_t id, int step); // T8, as an edit of the current version
    /// Changes the notes or the steps of the current version. If the action changes nothing, nothing occurs.
    /// Before the first change of a note, the version stores its notes for resetNotes(). The instrument
    /// stays, and the edit acts at the next block. Edits with the same `gesture` number, except 0, are one
    /// change for undo(). A drag thus needs its own number. The load is measured 2 seconds after the last
    /// edit.
    PatternResult editPattern(PatternTarget, std::uint64_t gesture, const PatternAction&);

    // --- history ---
    /// The history has the last 100 changes: the edits of all tracks, the global length and the removal of
    /// tracks. An edit of a version that is not current waits until the user selects this version. A
    /// different session clears the history.
    bool canUndo() const;
    bool canRedo() const;
    /// Take back the last change, or do it again. They return the track that changed, if it is in the
    /// session.
    std::optional<std::uint64_t> undo();
    std::optional<std::uint64_t> redo();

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
    /// The next requests to a model and their answers go to this log (F13). Null, the default: no log.
    void setRequestLog(std::shared_ptr<RequestLog>);
    /// Writes a new version from the prompt of the track, with the model (G1 to G7, G10, G11). The steps are:
    /// 1. The model replaces names in the prompt (G2). A text without a change since the last time does not
    ///    need this step. The track then shows the new text.
    /// 2. The model writes the part. If isAdaptOn() is true at this call, it changes the version that is
    ///    current now (F4). If the notes stay, the new version also gets the edits that the user makes until
    ///    it plays.
    /// 3. The part goes through the same steps as in importPart(). If it fails, the model gets the reason and
    ///    corrects the part one time (G6).
    /// 4. If a knob of the first part does nothing (K7), the part plays and the model repairs it at the same
    ///    time. The repaired part takes over when the track starts again. If the user selected a different
    ///    version or changed a knob, a note or a step, it goes only into the list. If it is not better, it is
    ///    dropped.
    /// Different tracks can do this at the same time. Only cancelWork(), a new generation, a different
    /// session or backend, the removal of the track, and setProvider(nullptr) stop a generation.
    ///
    /// If the track has an audio clip (F5), the request of step 2 has its measured values, and the prompt
    /// can be blank. The new version then has an empty prompt. With `sendsAudio`, the first request of step
    /// 2 also has the audio. A change of the clip does not change a generation that runs. While GrooveLM
    /// measures the clip, and if the file gave no clip, there is no request, and status() has the reason.
    void generate(std::uint64_t id, bool sendsAudio = false);
    /// The number of tracks that wait for an answer of a model (M8: "working"), also for an explanation.
    int waitingForModel() const noexcept;
    static constexpr double kGenerationTimeoutSeconds = 150.0; // G10, for all steps together

    // --- the explanation (F12) ---
    /// The sound modules of the current version as one line for the user, from its present code. Empty if the
    /// track has no sound of the session backend.
    std::string modulesLine(std::uint64_t id) const;
    /// The model of setProvider() explains the current version. The result goes to this version, also if the
    /// user selects a different one, and versionChanges() then increases. status() has the reason of a
    /// failure, and an old explanation stays. A change of the version by the user marks its explanation as
    /// out of date, also during the request. The lock of a knob does not. Does nothing if modulesLine() is
    /// empty.
    ///
    /// The track plays on, and a generation can run at the same time. Only cancelExplanation(), a new
    /// request for the track, a different session, the removal of the track, and setProvider(nullptr) stop
    /// it. The time limit is kGenerationTimeoutSeconds.
    void explain(std::uint64_t id);
    void cancelExplanation(std::uint64_t id);

    // --- the audio file in the prompt (F5) ---
    // The controller stores what the owner reads and measures. The session does not change, so
    // versionChanges() stays. A duplicate has the same file. A removed track keeps it, and a different
    // session clears it.
    /// The audio file of the track, or null. The pointer is valid until the next call of a function that can
    /// change the session or the file.
    const TrackAudio* audio(std::uint64_t id) const;
    /// The owner starts a job that reads and measures this part of the file, and calls finishAudio() with
    /// the result. Returns the number of the job, which is unique in the program, or 0 without such a track.
    /// The job before is then out of date. `isNewFile` is true for a file from the dialog, also if it has
    /// the same path, and false for a different start in the present file.
    ///
    /// A track with `needsMeasure` and without a job (a duplicate, or a track that comes back) needs a new
    /// call with the values of `pending`.
    std::uint64_t startAudio(std::uint64_t id, AudioSource, bool isNewFile);
    /// The result of the job. It has no effect if a different job started, or if the track or its file is
    /// gone. After a failure, the file and the clip from before stay. A new file replaces them only if its
    /// clip is silent, because the user can then select a different start. If there is no clip from before,
    /// the new file always becomes TrackAudio::source.
    void finishAudio(std::uint64_t id, std::uint64_t job, AudioResult);
    void setAudioMode(std::uint64_t id, AudioMode);
    /// The user selected "Only measured values" for this file. The next good file clears it.
    void refuseAudioUpload(std::uint64_t id);
    void removeAudio(std::uint64_t id);

    // --- parts and versions ---
    /// Reads a part in the JSON answer format, checks it on the worker and, if it passes, adds a version and
    /// plays it. If it fails, the current version continues and status() has the reason (G5, G7). If the user
    /// locks a knob before the part plays, the part gets this knob and a new check (K4). A knob that the user
    /// unlocks in this time stays in the part, without the lock.
    void importPart(std::uint64_t id, std::string json, VersionOrigin origin = VersionOrigin::imported);
    void loadExample(std::uint64_t id, int exampleIndex);
    /// Joins the preset with the current version of the track (joinPreset), checks the result on the worker
    /// and, if it passes, adds a version and plays it (F3). If the preset has only one half, the new version
    /// also has the edits that the user makes in the other half until it plays. The locked knobs of the
    /// track do not replace the knobs of a patch. status() has the reason if the preset cannot load: it has
    /// only a composition and the track has no sound, or its patch needs a different backend.
    void loadPreset(std::uint64_t id, Preset);
    void cancelWork(std::uint64_t id);                      // G10
    void selectVersion(std::uint64_t id, int versionIndex); // G9: other tracks do not stop

    // --- lifecycle ---
    /// Loads all instruments again for new playback settings. Blocks until they are ready, because the host
    /// must not start a bounce before (H3). Call it while audio is stopped, after Engine::prepare. A version
    /// that did not load with this sample rate stays without sound until the user selects it again. A
    /// repaired part that waits for the start of the track plays at once.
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
