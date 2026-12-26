#include "standalone/RecordingWriter.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <system_error>
#include <utility>

namespace octet {
namespace {

constexpr int kWaitMilliseconds = 50;
constexpr int kMaximumFrames = 8192; // of one write call

std::filesystem::path systemPath(const juce::File& file) {
    return file.getFullPathName().toStdString();
}

} // namespace

RecordingWriter::RecordingWriter(BarCapture& capture, Job job)
    : Thread("GrooveLM recording writer"), capture_(capture), job_(std::move(job)) {
    if (!startThread())
        failToStart(EAGAIN);
}

std::optional<CaptureEnd> RecordingWriter::failure() const noexcept {
    const auto cause = failure_.load();
    return cause == CaptureEnd::pressed ? std::nullopt : std::optional(cause);
}

bool RecordingWriter::close(int milliseconds) {
    signalThreadShouldExit();
    notify();
    return waitForThreadToExit(milliseconds);
}

bool RecordingWriter::mustEnd() const {
    return threadShouldExit() || isAbandoned_;
}

void RecordingWriter::failToStart(int systemError) {
    startError_ = systemError == EACCES || systemError == EPERM ? StartError::noAccess
                  : systemError == ENOENT                       ? StartError::folderMissing
                                                                : StartError::other;
    startErrorText_ = juce::String::fromUTF8(std::generic_category().message(systemError).c_str());
}

/// Makes a file that did not exist, so that two copies of the app never use the same one.
bool RecordingWriter::makeFile() {
    // Not getChildFile, because a name can start with "~".
    const auto start = juce::File::addTrailingSeparator(job_.folder.getFullPathName()) + job_.name;
    for (int number = 1; !mustEnd(); ++number) {
        const auto suffix = number == 1 ? juce::String() : " (" + juce::String(number) + ")";
        file_ = juce::File(start + suffix + ".wav");
        if (auto* file = std::fopen(file_.getFullPathName().toRawUTF8(), "wbx")) {
            std::fclose(file);
            return true;
        }
        if (errno != EEXIST) {
            failToStart(errno);
            return false;
        }
    }
    return false;
}

void RecordingWriter::run() {
    if (!makeFile())
        return;
    {
        WavFile file(systemPath(file_), juce::roundToInt(job_.sampleRate), WavFile::SampleFormat::pcm24);
        if (file.saveHeader()) {
            isOpen_ = true;
            writeBars(file);
        } else {
            failToStart(errno);
        }
    }
    if (savedFrames_ == 0)
        file_.deleteFile();
}

void RecordingWriter::writeBars(WavFile& file) {
    for (bool isLast = false; !isLast;) {
        // Before the read of the ready frames: after `done`, there are no more.
        isLast = mustEnd() || capture_.phase() == BarCapture::Phase::done;
        if (!writeReadyFrames(file))
            return;
        if (!isLast)
            wait(kWaitMilliseconds);
    }
}

/// The ready frames end at a bar line, so each saved header is for full bars.
bool RecordingWriter::writeReadyFrames(WavFile& file) {
    const auto ready = capture_.readyFrames();
    if (ready == savedFrames_)
        return true;
    if (ready > job_.maxFrames) {
        fail(CaptureEnd::tooLong);
        return false;
    }
    for (auto written = savedFrames_; written < ready;) {
        int count = 0;
        const auto frames = capture_.peek(count);
        count = static_cast<int>(std::min<std::int64_t>({count, kMaximumFrames, ready - written}));
        file.write(frames.left, frames.right, count);
        capture_.consume(count);
        written += count;
    }
    if (!file.saveHeader()) {
        file.cutTo(savedFrames_);
        fail(CaptureEnd::writeFailed);
        return false;
    }
    savedFrames_ = ready;
    return true;
}

} // namespace octet
