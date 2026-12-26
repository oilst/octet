// The audio file in the prompt of a track (F5). "File" is the audio file of the user, and "clip" is the
// selected part of 30 seconds or less. Data only: no file access and no analysis. The saved session never has
// this data.
#pragma once
#include "octet/core/ModelProvider.h"
#include "octet/core/Scale.h"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

inline constexpr double kMaxClipSeconds = 30.0;
inline constexpr double kMinClipSeconds = 0.2;
/// The lowest level that the measured values can have, for example the RMS of silence.
inline constexpr double kLowestDecibels = -120.0;

/// Match: a new part that fits with the clip. Imitate: a part that is as near to the clip as possible.
enum class AudioMode { match, imitate };

/// How much the model can trust a measured value. `none`: the value was not found, and the member with it has
/// no meaning.
enum class Confidence { none, low, medium, high };
/// "none", "low", "medium" or "high".
std::string_view name(Confidence);

struct ClipNote {
    double start = 0.0;    // seconds from the start of the clip
    double length = 0.0;   // seconds
    int note = 60;         // MIDI number
    double velocity = 0.8; // 0..1
    bool operator==(const ClipNote&) const = default;
};

/// What GrooveLM measured in the clip. All numbers are finite for each clip. The members without a confidence
/// are always reliable.
struct ClipMeasurements {
    double length = 0.0;               // seconds
    double loudness = kLowestDecibels; // dBFS, RMS
    double peak = kLowestDecibels;     // dBFS, the highest sample

    double tempo = 0.0; // beats per minute. The true tempo can also be the half or the double
    Confidence tempoConfidence = Confidence::none;
    /// For the tempo above, and with its confidence: the accents on the 16 sixteenth notes of a bar, 0 to 9,
    /// below 200 Hz, from 200 to 2000 Hz, and above.
    std::array<std::array<int, 16>, 3> accents{};

    Scale key; // minor or major
    Confidence keyConfidence = Confidence::none;
    std::array<int, 12> pitchClasses{}; // with the confidence of the key: 0 to 9, C first

    std::vector<ClipNote> notes; // ascending by start. Empty without a confidence
    Confidence notesConfidence = Confidence::none;

    double attack = 0.0; // milliseconds
    double decay = 0.0;  // milliseconds
    Confidence envelopeConfidence = Confidence::none;

    double brightness = 0.0; // Hz, the middle one of all frames
    double lowestBrightness = 0.0;
    double highestBrightness = 0.0;
    double noiseShare = 0.0; // percent. Its confidence is always medium
    /// dB, the loudest band is 0: 20-60, 60-200, 200-600, 600-2000, 2000-6000 and 6000-20000 Hz.
    std::array<double, 6> bands{};
    std::array<double, 8> harmonics{}; // dB, the strongest one is 0. With the confidence of the notes
    double stereoWidth = 0.0;          // percent

    bool operator==(const ClipMeasurements&) const = default;
};

/// The file for the interface. No request, session or log gets it.
struct AudioSource {
    std::string path;
    std::string name;            // of the file
    double duration = 0.0;       // seconds, of the file
    double start = 0.0;          // seconds, of the clip in the file
    std::vector<float> overview; // 400 peaks of the file, 0..1
    // Of the file with this overview. A different program can write a new file with the same path.
    std::int64_t size = 0;       // bytes
    std::int64_t changeTime = 0; // nanoseconds since 1970
    bool operator==(const AudioSource&) const = default;
};

/// The end of a job that reads the file and measures the clip.
struct AudioResult {
    AudioSource source; // complete, also if only the start changed
    std::shared_ptr<const AudioClip> clip; // null if the job failed
    ClipMeasurements values;
    std::string error; // why the job failed, for the user, in full sentences
    /// The job failed because this part of the file is silent. The user can then select a different start.
    bool isSilent = false;
};

/// The audio file of one track. It belongs to the SessionController and not to the session.
struct TrackAudio {
    struct Pending {
        AudioSource source;
        bool isNewFile = false;
    };

    /// Of the last good job. Without a good job, it is the file of the last job, so that the interface has
    /// its name.
    AudioSource source;
    std::optional<Pending> pending; // of the last startAudio() until finishAudio()
    AudioMode mode = AudioMode::match;
    std::shared_ptr<const AudioClip> clip; // null: no part of the file is ready
    ClipMeasurements values;               // of the clip
    bool isUploadRefused = false;          // the user selected "Only measured values" for this file
    bool needsMeasure = false;             // no result yet. With `job` 0, the owner must start a job
    std::uint64_t job = 0;                 // 0: no job runs
    std::string problem;                   // of the last job, or empty
};

} // namespace octet
