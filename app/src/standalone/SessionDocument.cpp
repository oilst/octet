#include "standalone/SessionDocument.h"
#include "octet/core/SessionCodec.h"
#include "plugin/UserFile.h"

namespace octet {
namespace {

constexpr const char* kExtension = ".groovelm";
constexpr const char* kOpenPattern =
    "*.groovelm;*.octet"; // the second one is from the earlier name of the app
constexpr const char* kLastSessionKey = "lastSession";
constexpr const char* kRecentKey = "recentSessions";
constexpr int kMaximumRecentFiles = 10;

enum SaveAnswer { cancelAnswer = 0, saveAnswer = 1, discardAnswer = 2 };

} // namespace

SessionDocument::SessionDocument(PluginProcessor& processor, juce::PropertiesFile& settings)
    : processor_(processor), settings_(settings) {
    showMessageBox = [this](const juce::MessageBoxOptions& options, std::function<void(int)> onAnswer) {
        messageBox_ = juce::NativeMessageBox::showScopedAsync(options, std::move(onAnswer));
    };
    markSaved(processor.saveSessionText());
    recent_.setMaxNumberOfItems(kMaximumRecentFiles);
    recent_.restoreFromString(settings.getValue(kRecentKey));
    recent_.removeNonExistentFiles();
}

void SessionDocument::restoreLastSession() {
    const auto path = settings_.getValue(kLastSessionKey);
    if (juce::File::isAbsolutePath(path) && juce::File(path).existsAsFile())
        openNow(juce::File(path));
}

juce::String SessionDocument::name() const {
    return file_ == juce::File() ? juce::String("Untitled") : file_.getFileNameWithoutExtension();
}

std::uint64_t SessionDocument::revision() const {
    auto result = checkedRevision_;
    processor_.gate().tryRead([&](const SessionController& controller) { result = controller.revision(); });
    return result;
}

void SessionDocument::markSaved(std::string text) {
    savedText_ = std::move(text);
    checkedRevision_ = revision();
    hasChanges_ = false;
}

bool SessionDocument::hasUnsavedChanges() {
    const auto now = revision();
    if (std::exchange(checkedRevision_, now) != now)
        hasChanges_ = processor_.saveSessionText() != savedText_;
    return hasChanges_;
}

void SessionDocument::tellSessionChange() {
    if (beforeSessionChange)
        beforeSessionChange();
}

void SessionDocument::startUntitled(std::function<void(SessionController&)> fill) {
    askToSaveThen([this, fill = std::move(fill)] {
        tellSessionChange();
        processor_.transport().stop();
        processor_.editSession(fill);
        processor_.setNotice({});
        file_ = juce::File();
        settings_.removeValue(kLastSessionKey);
        markSaved(processor_.saveSessionText());
    });
}

void SessionDocument::createNew() {
    startUntitled([](SessionController& controller) { controller.newSession(); });
}

void SessionDocument::openExample() {
    startUntitled([](SessionController& controller) { controller.loadExampleSession(); });
}

void SessionDocument::chooseAndOpen() {
    askToSaveThen([this] {
        const auto folder = file_ == juce::File()
                                ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                : file_.getParentDirectory();
        chooser_ = std::make_unique<juce::FileChooser>("Open a session", folder, kOpenPattern);
        chooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [self = juce::WeakReference<SessionDocument>(this)](const juce::FileChooser& chooser) {
                if (self != nullptr && chooser.getResult() != juce::File())
                    self->openNow(chooser.getResult());
            });
    });
}

void SessionDocument::open(const juce::File& file) {
    askToSaveThen([this, file] { openNow(file); });
}

void SessionDocument::openNow(const juce::File& file) {
    const auto text = readUserFile(file, kMaxSessionTextBytes); // loadSession() refuses the byte after it
    if (!text) {
        recent_.removeFile(file);
        showError("The session did not open",
                  "GrooveLM could not read the file " + file.getFullPathName() + ".");
        return;
    }
    tellSessionChange();
    if (!processor_.loadSessionText(*text)) {
        const auto reason = processor_.notice();
        processor_.setNotice({});
        showError("The session did not open", reason);
        return;
    }
    processor_.transport().stop();
    file_ = file;
    rememberFile(file);
    markSaved(processor_.saveSessionText());
}

bool SessionDocument::writeTo(const juce::File& file) {
    const auto text = processor_.saveSessionText();
    if (text.size() > kMaxSessionTextBytes) { // GrooveLM could not open this file again
        showError("The session is not saved",
                  "The session is too large. Remove tracks, and then save it again.");
        return false;
    }
    if (!replaceUserFile(file, text)) {
        showError("The session is not saved",
                  "GrooveLM could not write the file " + file.getFullPathName() + ".");
        return false;
    }
    file_ = file;
    markSaved(text);
    rememberFile(file);
    return true;
}

void SessionDocument::save(std::function<void()> next) {
    if (file_ == juce::File())
        saveAs(std::move(next));
    else if (writeTo(file_) && next)
        next();
}

void SessionDocument::saveAs(std::function<void()> next) {
    const auto start = file_ != juce::File()
                           ? file_.withFileExtension(kExtension)
                           : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                 .getChildFile(name() + kExtension);
    chooser_ = std::make_unique<juce::FileChooser>("Save the session", start, juce::String("*") + kExtension);
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting,
                          [self = juce::WeakReference<SessionDocument>(this),
                           next = std::move(next)](const juce::FileChooser& chooser) {
                              if (self == nullptr || chooser.getResult() == juce::File())
                                  return;
                              if (self->writeTo(chooser.getResult().withFileExtension(kExtension)) && next)
                                  next();
                          });
}

bool SessionDocument::hasPendingChange() {
    bool result = false;
    processor_.gate().edit([&](SessionController& controller) { result = controller.hasPendingChange(); });
    return result;
}

void SessionDocument::askToSaveThen(std::function<void()> next) {
    const bool isPending = hasPendingChange();
    if (!isPending && processor_.saveSessionText() == savedText_) {
        next();
        return;
    }
    juce::String message = "If you do not save, the changes are lost.";
    if (isPending)
        message
            << " A track waits for a new version. If you save before the version is ready, the file does not "
               "have it. Select Cancel to wait for it.";
    const auto options =
        juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle("Save the changes to \"" + name() + "\"?")
            .withMessage(message)
            .withButton(juce::MessageBoxButtonOptions("Save", saveAnswer).withPreferredAction())
            .withButton(juce::MessageBoxButtonOptions("Do not save", discardAnswer)
                            .withRole(juce::MessageBoxButtonRole::destroy))
            .withButton(juce::MessageBoxButtonOptions("Cancel", cancelAnswer)
                            .withRole(juce::MessageBoxButtonRole::cancel));
    showMessageBox(options,
                   [self = juce::WeakReference<SessionDocument>(this), next = std::move(next)](int answer) {
                       if (self == nullptr)
                           return;
                       if (answer == saveAnswer)
                           self->save(next);
                       else if (answer == discardAnswer)
                           next();
                   });
}

void SessionDocument::rememberFile(const juce::File& file) {
    recent_.addFile(file);
    settings_.setValue(kRecentKey, recent_.toString());
    settings_.setValue(kLastSessionKey, file.getFullPathName());
    settings_.saveIfNeeded();
}

void SessionDocument::showError(const juce::String& title, const juce::String& message) {
    showMessageBox(
        juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::WarningIcon, title, message), {});
}

} // namespace octet
