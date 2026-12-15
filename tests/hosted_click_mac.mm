#import <Cocoa/Cocoa.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <stdexcept>
#include "../plugin/Processor.h"

// Headless macOS runners report zero for both window numbers. Force a
// distinct host identity even when no WindowServer connection is available.
@interface U220TestWindow : NSWindow
@end
@implementation U220TestWindow
- (NSInteger)windowNumber { return -12345; }
@end

void checkHostedClick() {
    @autoreleasepool {
        // An unordered host window deterministically fails the global window-number
        // check, even though AppKit can deliver an event directly to its child view.
        auto* window = [[[U220TestWindow alloc] initWithContentRect:NSMakeRect(50, 50, 200, 100)
                                                  styleMask:NSWindowStyleMaskBorderless
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO] autorelease];
        auto* hostField = [[[NSTextField alloc] initWithFrame:NSMakeRect(120, 5, 60, 20)] autorelease];
        [window.contentView addSubview:hostField];
        if (![window makeFirstResponder:hostField] || !window.firstResponder)
            throw std::runtime_error("host responder unavailable");
        juce::Component editor;
        juce::TextButton button("Config");
        int clicks = 0;
        button.onClick = [&] { ++clicks; };
        editor.setSize(200, 100);
        editor.addAndMakeVisible(button);
        button.setBounds(10, 10, 80, 80);
        editor.setVisible(true);
        // The AU constructs its editor before Logic attaches the container.
        // Keep the host responder in place through attachment and reattachment.
        auto* container = [[[NSView alloc] initWithFrame:window.contentView.bounds] autorelease];
        editor.addToDesktop(0, container);
        auto attach = [&] {
            auto* responder = window.firstResponder;
            [window.contentView addSubview:container];
            if (window.firstResponder != responder || !editor.isShowing())
                throw std::runtime_error("hosted editor changed focus or remained hidden on attachment");
        };
        attach();
        auto* view = static_cast<NSView*>(editor.getPeer()->getNativeHandle());
        if (editor.contains(juce::Point<int>(40, 50)))
            throw std::runtime_error("global window check must reject ordinary hover");
        const auto click = [&](int x, NSInteger windowOffset = 0) {
            for (auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
                auto* event = [NSEvent mouseEventWithType:type location:NSMakePoint(x, 50)
                    modifierFlags:0 timestamp:[NSProcessInfo processInfo].systemUptime
                    windowNumber:window.windowNumber + windowOffset context:nil eventNumber:1 clickCount:1 pressure:1];
                if (type == NSEventTypeLeftMouseDown) [view mouseDown:event];
                else [view mouseUp:event];
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
            }
        };
        click(40);
        if (clicks != 1) throw std::runtime_error("first hosted click lost");
        [container removeFromSuperview];
        attach();
        click(40);
        if (clicks != 2) throw std::runtime_error("embedded host lost repeated clicks");
        if (editor.contains(juce::Point<int>(40, 50)))
            throw std::runtime_error("window exception leaked past click dispatch");
        click(40, 1);
        click(160);
        button.setEnabled(false);
        click(40);
        if (clicks != 2) throw std::runtime_error("foreign, outside or disabled button fired");
        button.setEnabled(true);
        click(40);
        if (clicks != 3) throw std::runtime_error("embedded button failed after re-enable");

        // Exercise the real rack key and menu at the same native coordinates.
        // No firmware is loaded, so enable VALUE+ explicitly for this input test.
        button.setVisible(false);
        Processor processor;
        std::unique_ptr<juce::AudioProcessorEditor> rack(processor.createEditorAndMakeActive());
        editor.addAndMakeVisible(*rack);
        const auto positionControl = [&](const char* id) {
            auto* control = dynamic_cast<juce::Button*>(rack->findChildWithID(id));
            if (!control) throw std::runtime_error(id);
            const auto centre = control->getBounds().getCentre();
            rack->setTopLeftPosition(40 - centre.x, 50 - centre.y);
            return control;
        };
        auto* value = positionControl("panel.key.13");
        value->setEnabled(true);
        int presses = 0, releases = 0;
        bool down = false;
        const auto original = value->onStateChange;
        value->onStateChange = [&] {
            original();
            if (down != value->isDown()) {
                down = value->isDown();
                ++(down ? presses : releases);
            }
        };
        click(40);
        [container removeFromSuperview];
        attach();
        click(40);
        click(40, 1);
        value->setEnabled(false);
        click(40);
        value->setEnabled(true);
        click(40);
        value->onStateChange = original;
        if (presses != 3 || releases != 3)
            throw std::runtime_error("hosted VALUE+ press/release count mismatch");

        auto* config = positionControl("menu.config");
        int opens = 0;
        config->onClick = [&] { ++opens; };
        click(40);
        [container removeFromSuperview];
        attach();
        click(40);
        if (opens != 2) throw std::runtime_error("hosted Config lost a click");
        processor.editorBeingDeleted(rack.get());
    }
}
