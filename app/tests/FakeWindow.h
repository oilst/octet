// A window that exists only for JUCE. Nothing comes on the screen, but its components can have the keyboard
// focus, and a key goes the same way as in a real window.
#pragma once
#include "RunMessages.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet::test {

/// The parent of the editor, as the window of a DAW or of its plug-in wrapper.
class FakeWindow final : public juce::Component {
public:
    explicit FakeWindow(juce::Component& content) {
        setBounds(content.getLocalBounds());
        addAndMakeVisible(content);
        setVisible(true);
        addToDesktop(0);
    }
    ~FakeWindow() override {
        removeAllChildren();
        removeFromDesktop();
    }

    /// The user starts to use this window.
    void activate() { getPeer()->handleFocusGain(); }
    void press(int keyCode, juce::ModifierKeys modifiers = {}) {
        getPeer()->handleKeyPress(juce::KeyPress(keyCode, modifiers, 0));
        runMessages(0.1);
    }
    /// A mouse button gives the focus to the component before the click acts.
    void clickWithMouse(juce::Button& button) {
        button.grabKeyboardFocus();
        button.triggerClick();
        runMessages(0.1);
    }

    /// The parts of the window that need a new picture. A test can clear it.
    juce::RectangleList<int> repainted;

private:
    class Peer final : public juce::ComponentPeer {
    public:
        using ComponentPeer::ComponentPeer;
        void* getNativeHandle() const override { return nullptr; }
        void setVisible(bool) override {}
        void setTitle(const juce::String&) override {}
        void setBounds(const juce::Rectangle<int>&, bool) override {}
        juce::Rectangle<int> getBounds() const override { return component.getBounds(); }
        juce::Point<float> localToGlobal(juce::Point<float> point) override { return point; }
        juce::Point<float> globalToLocal(juce::Point<float> point) override { return point; }
        void setMinimised(bool) override {}
        bool isMinimised() const override { return false; }
        bool isShowing() const override { return true; }
        void setFullScreen(bool) override {}
        bool isFullScreen() const override { return false; }
        void setIcon(const juce::Image&) override {}
        bool contains(juce::Point<int> point, bool) const override {
            return component.getLocalBounds().contains(point);
        }
        OptionalBorderSize getFrameSizeIfPresent() const override { return {}; }
        juce::BorderSize<int> getFrameSize() const override { return {}; }
        bool setAlwaysOnTop(bool) override { return true; }
        void toFront(bool) override {}
        void toBehind(ComponentPeer*) override {}
        bool isFocused() const override { return true; }
        void grabFocus() override {}
        void repaint(const juce::Rectangle<int>& area) override {
            static_cast<FakeWindow&>(component).repainted.add(area);
        }
        void performAnyPendingRepaintsNow() override {}
        void setAlpha(float) override {}
        juce::StringArray getAvailableRenderingEngines() override { return {"none"}; }
        void textInputRequired(juce::Point<int>, juce::TextInputTarget&) override {}
    };
    juce::ComponentPeer* createNewPeer(const juce::DesktopWindowOptions& options) override {
        return new Peer(*this, options.getStyleFlags(), nullptr);
    }
};

} // namespace octet::test
