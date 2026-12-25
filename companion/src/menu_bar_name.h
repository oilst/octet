// JUCE gives the icon in the menu bar no name, so a screen reader cannot tell what it is (U6).
#pragma once

namespace octet {

/// `statusItem` is the NSStatusItem of the icon, or null.
void nameMenuBarItem(void* statusItem, const char* name);

} // namespace octet
