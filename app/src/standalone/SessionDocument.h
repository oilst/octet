// The session file of the standalone app: new, open, save and recent files (requirement A3).
#pragma once
#include "plugin/PluginProcessor.h"
#include <functional>
#include <juce_gui_extra/juce_gui_extra.h>
#include <memory>

namespace octet {

class SessionDocument {
public:
    SessionDocument(PluginProcessor&, juce::PropertiesFile& settings);

    /// Opens the session of the last run. If there is none, the example session stays (G12).
    void restoreLastSession();

    // Each of these functions asks first if changes would be lost.
    void createNew();
    void openExample();
    void chooseAndOpen();
    void open(const juce::File&);

    void save() { save({}); }
    void saveAs() { saveAs({}); }

    /// Calls `next` directly, or after the user saved or refused to save. Cancel does not call it.
    void askToSaveThen(std::function<void()> next);

    bool hasUnsavedChanges();
    juce::String name() const;

    /// Shows a question or a message, and calls `onAnswer` with the value of the button. Tests replace it.
    std::function<void(const juce::MessageBoxOptions&, std::function<void(int)> onAnswer)> showMessageBox;

    /// The app calls it directly before a different session replaces the current one (A4).
    std::function<void()> beforeSessionChange;

    const juce::RecentlyOpenedFilesList& recentFiles() const noexcept { return recent_; }

private:
    void save(std::function<void()> next);
    void saveAs(std::function<void()> next);
    void startUntitled(std::function<void(SessionController&)> fill);
    void openNow(const juce::File&);
    bool writeTo(const juce::File&);
    void rememberFile(const juce::File&);
    void markSaved(std::string text);
    std::uint64_t revision() const;
    bool hasPendingChange();
    void tellSessionChange();
    void showError(const juce::String& title, const juce::String& message);

    PluginProcessor& processor_;
    juce::PropertiesFile& settings_;
    juce::RecentlyOpenedFilesList recent_;
    juce::File file_; // empty for a session without a file
    std::string savedText_;
    std::uint64_t checkedRevision_ = 0; // the last answer of hasUnsavedChanges() is for this revision
    bool hasChanges_ = false;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::ScopedMessageBox messageBox_;

    JUCE_DECLARE_WEAK_REFERENCEABLE(SessionDocument)
};

} // namespace octet
