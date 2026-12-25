#include "menu_bar_name.h"
#import <AppKit/AppKit.h>

namespace octet {

void nameMenuBarItem(void* statusItem, const char* name) {
    if (statusItem == nullptr)
        return;
    NSStatusBarButton* button = static_cast<NSStatusItem*>(statusItem).button;
    NSString* text = [NSString stringWithUTF8String:name];
    button.accessibilityLabel = text;
    button.toolTip = text;
}

} // namespace octet
