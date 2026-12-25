// The notes of a step: each row has the name, the velocity, the length and the button "Remove" (F6).
#pragma once
#include "octet/core/Model.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace octet {

class NoteList final : public juce::Component {
public:
    NoteList();
    ~NoteList() override;

    /// Gives the note the velocity and the length of `wanted`, and writes the new values into `note`. False:
    /// nothing changed. All changes of one drag have the same gesture number.
    std::function<bool(Note& note, const Note& wanted, std::uint64_t gesture)> onChange;
    std::function<void(const Note&)> onRemove;

    void setNotes(const std::vector<Note>&, bool pitched);
    /// Ends the drags and the value fields.
    void cancelInteraction();
    /// 0 without notes.
    int preferredHeight() const;

    void resized() override;

private:
    class Row;

    std::vector<std::unique_ptr<Row>> rows_;
};

} // namespace octet
