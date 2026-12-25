// The list of the models of a provider (requirement M6). The list of OpenRouter can have some hundred models,
// so it has a filter, and only the rows on the screen have a component.
#pragma once
#include "ui/ModelState.h"
#include "ui/TextBlock.h"
#include <functional>
#include <string>
#include <vector>

namespace octet {

struct ModelFilter {
    bool withNotTested = false; // the button "Show all"
    juce::String text;          // each word must be in the name or in the id
};
/// The models for the list: the tested ones in the order of the provider, then the others of the short
/// list by name, then the rest by name. Only the rest needs "Show all", but not the selected model.
std::vector<ModelChoice> filterModels(const std::vector<ModelChoice>&, const std::string& selected,
                                      const ModelFilter&);

class ModelPicker final : public juce::Component, private juce::ListBoxModel {
public:
    ModelPicker();

    void setModels(const std::vector<ModelChoice>&, const std::string& selected);
    /// Shows the list without a filter text and gives the keyboard focus to the filter field.
    void open();
    void close();
    std::function<void(const std::string& id)> onChoose;
    std::function<void(bool hadFocus)> onClose; // also after a choice

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    /// The arrow keys move through the list, so the user does not have to leave the field.
    class FilterField final : public juce::TextEditor {
    public:
        bool keyPressed(const juce::KeyPress&) override;
        std::function<bool(const juce::KeyPress&)> onListKey;
    };

    void showModels();
    void choose(int row);
    void showNote();
    int hiddenCount() const;
    juce::String markOf(const ModelChoice&) const;

    int getNumRows() override { return static_cast<int>(shown_.size()); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool isRowSelected) override;
    juce::String getNameForRow(int row) override;
    juce::String getTooltipForRow(int row) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override { choose(row); }
    void returnKeyPressed(int row) override { choose(row); }

    std::vector<ModelChoice> offered_; // by the provider
    std::vector<ModelChoice> models_;  // with the selected model in each case
    std::string selected_;
    bool isSelectedOffered_ = true;
    std::vector<ModelChoice> shown_;

    TextBlock title_{theme::typeTitle};
    juce::TextButton close_{"Back"};
    FilterField filter_;
    juce::TextButton showAll_{"Show all"};
    juce::ListBox list_;
    TextBlock empty_{theme::typeBody};
    TextBlock note_;
};

} // namespace octet
