// Design tokens: all colours, type sizes and distances of the interface. Components use no other values.
#pragma once
#include "octet/core/Model.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet::theme {

// Colours
inline const juce::Colour background{0xff0e0a1d};
inline const juce::Colour panel{0xff171130};
inline const juce::Colour pad{0xff1b1538};
inline const juce::Colour field{0xff0f0a22};
inline const juce::Colour button{0xff120d27};
inline const juce::Colour groove{0xff0a0716};
inline const juce::Colour line{0xff2f2658};
inline const juce::Colour text{0xffedeafc};
inline const juce::Colour code{0xffd7cffa};
inline const juce::Colour dim{0xffa097c9};
inline const juce::Colour onLight{0xff150d2e};
inline const juce::Colour accent{0xffb79cff};
inline const juce::Colour bad{0xffff8a8a};
inline const juce::Colour good{0xff5fe0a0};
inline const juce::Colour busy{0xff9cc0ff};
inline const juce::Colour warning{0xffffcf7a};
inline const juce::Colour solo{0xffffe066};
inline const juce::Colour errorFill{0xff3a1626};
inline const juce::Colour errorLine{0xff6a2b40};
inline const juce::Colour infoFill{0xff1b2646};
inline const juce::Colour infoLine{0xff2e4580};

/// One colour for each slot. A track keeps it when it moves.
inline juce::Colour slotColour(int slot) {
    static constexpr juce::uint32 colours[kMaxTracks] = {
        0xffff7a7a, 0xffffb14d, 0xffffe066, 0xff5fe0a0, 0xff6bc5ff, 0xffb79cff, 0xffff8fd0, 0xffa5e36b,
        0xff4fd8d8, 0xffff9d80, 0xffd6c17a, 0xff8fa8ff, 0xffe58cff, 0xff86e8c4, 0xfff2a65e, 0xffb8c4d9};
    return juce::Colour(colours[static_cast<std::size_t>(slot) % kMaxTracks]);
}

// Type sizes: the em size, as in CSS
inline constexpr float typeTiny = 9.5f;
inline constexpr float typeSmall = 11.0f;
inline constexpr float typeBody = 12.5f;
inline constexpr float typeTitle = 15.0f;
inline constexpr float typeHeading = 18.0f;
inline constexpr float typeBrand = 22.0f;

/// Avenir Next is part of macOS and is near the font of the design (Outfit). If a system does not have it,
/// JUCE uses the default font.
inline juce::Font font(float size, bool strong = false) {
    return juce::Font(
        juce::FontOptions("Avenir Next", strong ? "Demi Bold" : "Medium", size).withPointHeight(size));
}
/// For values and code.
inline juce::Font mono(float size, bool strong = false) {
    return juce::Font(juce::FontOptions("Menlo", strong ? "Bold" : "Regular", size).withPointHeight(size));
}

// Distances
inline constexpr int spaceXs = 2;
inline constexpr int spaceS = 4;
inline constexpr int spaceM = 8;
inline constexpr int spaceL = 12;

inline constexpr float radiusS = 3.0f;
inline constexpr float radiusM = 7.0f;
inline constexpr float radiusL = 12.0f;
inline constexpr float strokeFocus = 2.0f;

// Controls
inline constexpr int controlHeight = 28;
inline constexpr int smallControlHeight = 20;
inline constexpr int labelHeight = 14;
inline constexpr int scrollBarWidth = 8;

// Window (U8)
inline constexpr int minimumWidth = 800;
inline constexpr int minimumHeight = 512;
inline constexpr int defaultWidth = 1180;
inline constexpr int defaultHeight = 756;
inline constexpr int maximumWidth = 1600;
inline constexpr int maximumHeight = 1024;

} // namespace octet::theme
