// Drawn styling adapted from U110 FrontPanel.cpp.
// See references/reuse.json for the frozen source and hashes.
#include "EditorSettings.h"
#include "PanelLayout.h"
#include <cmath>

namespace {
using namespace u220::panel;
const juce::Colour background(0xff11171c), ink(0xffbac6c9), cyan(0xff55b9e9), accent(0xff9ccfc2);
constexpr int brandingX = 33, modelX = 159, descriptorX = 257;
constexpr int phonesX = 127, volumeX = 251, leftControlsY = 93;
constexpr int cardWidth = 157, cardCentre = buttonsLeft + 446, cardLeft = cardCentre - cardWidth / 2;
constexpr std::array<unsigned, 12> panelBits{0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13};
constexpr unsigned markBit = 8, jumpBit = 9;
void text(juce::Graphics& g, juce::String s, int x, int y, int w, int h, float size = 10) {
    g.setColour(ink);
    g.setFont(juce::FontOptions(size));
    g.drawText(s, x, y, w, h, juce::Justification::centred);
}
void gradient(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour a, juce::Colour b, float radius = 3) {
    g.setGradientFill(juce::ColourGradient(a, r.getX(), r.getY(), b, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, radius);
}

void panelArrow(juce::Graphics& g, float x, float y, float angle, bool outlined = false) {
    juce::Path arrow;
    arrow.addTriangle(x - 4, y - 3, x + 4, y, x - 4, y + 3);
    arrow.applyTransform(juce::AffineTransform::rotation(angle, x, y));
    g.setColour(ink);
    if (outlined)
        g.strokePath(arrow, juce::PathStrokeType(.8f));
    else
        g.fillPath(arrow);
}
} // namespace
class Volume final : public juce::Slider {
public:
    void paint(juce::Graphics& g) override {
        const auto c = getLocalBounds().toFloat().getCentre();
        g.setColour(ink.withAlpha(.64f));
        for (int tick = 0; tick <= 10; ++tick) {
            const auto angle = float(tick * 27 - 135) * juce::MathConstants<float>::pi / 180.f;
            const juce::Point<float> direction{std::sin(angle), -std::cos(angle)};
            g.drawLine({c + direction * 26.f, c + direction * 30.f}, 1.f);
        }
        g.setColour(juce::Colour(0xff080d10));
        g.fillEllipse(c.x - 23, c.y - 22, 46, 46);
        gradient(g, {c.x - 20, c.y - 21, 40, 40}, juce::Colour(0xff454f54), juce::Colour(0xff121c22), 20);
        g.setColour(juce::Colour(0xff66757c));
        g.drawEllipse(c.x - 20, c.y - 21, 40, 40, .8f);
        float angle = float((getValue() * 270 - 135) * juce::MathConstants<double>::pi / 180);
        g.setColour(ink);
        g.drawLine(c.x + std::sin(angle) * 11, c.y - std::cos(angle) * 11, c.x + std::sin(angle) * 18,
                   c.y - std::cos(angle) * 18, 2);
    }
};
class PanelKey final : public juce::Button {
public:
    explicit PanelKey(const juce::String& name) : Button(name) {}
    std::function<void()> onCommandClick;

    void cancelGesture() {
        gesture = Gesture::none;
        if (isDown()) setState(buttonNormal);
    }

    void setLatched(bool held) {
        if (latched == held) return;
        latched = held;
        repaint();
    }

    void paintButton(juce::Graphics& g, bool, bool down) override {
        if (!latched && !down) return;
        const auto cap = getLocalBounds().toFloat().reduced(1.f);
        g.setColour(accent.withAlpha(latched ? .28f : .16f));
        g.fillRoundedRectangle(cap, 2.f);
        if (latched) {
            g.setColour(accent);
            g.drawRoundedRectangle(cap, 2.f, 1.f);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override {
        if (!isEnabled() || !event.mods.isLeftButtonDown()) return;
        // A host may detach the view before the previous mouse-up arrives.
        cancelGesture();
        gesture = event.mods.isCommandDown() ? Gesture::command : Gesture::press;
        if (gesture == Gesture::press) setState(buttonDown);
    }

    void mouseUp(const juce::MouseEvent& event) override {
        const auto released = std::exchange(gesture, Gesture::none);
        const bool inside = getLocalBounds().contains(event.getPosition());
        if (released == Gesture::press) setState(inside ? buttonOver : buttonNormal);
        if (released == Gesture::command && inside && isEnabled() && onCommandClick) onCommandClick();
    }

    void mouseEnter(const juce::MouseEvent& event) override {
        if (gesture == Gesture::none) Button::mouseEnter(event);
    }
    void mouseExit(const juce::MouseEvent& event) override {
        if (gesture == Gesture::none) Button::mouseExit(event);
    }
    void mouseDrag(const juce::MouseEvent&) override {}

private:
    enum class Gesture { none, press, command };
    Gesture gesture = Gesture::none;
    bool latched = false;
};
class PanelCardSlot final : public juce::Button {
public:
    PanelCardSlot() : juce::Button({}) {}
    void update(unsigned slot, const u220::PcmCardSlot& card) {
        auto label = "Slot " + juce::String(slot + 1) + "   " + EditorSettings::cardDescription(card);
        setButtonText(label);
        setTooltip(card.path.empty() ? label : label + "\n" + juce::String(card.path));
        number = card.mounted ? EditorSettings::cardNumber(card.number) : juce::String{};
        repaint();
    }
    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto slot = getLocalBounds().toFloat().reduced(.5f);
        g.setColour(juce::Colour(0xff070c10));
        g.fillRoundedRectangle(slot, 2);
        g.setColour(juce::Colour(0xff59676e));
        g.drawRoundedRectangle(slot, 2, .8f);
        if (number.isEmpty()) return;
        const auto card = slot.reduced(5.f, 3.f);
        gradient(g, card, juce::Colour(0xff596c75), juce::Colour(0xff34464e), 2);
        g.setColour(cyan);
        g.fillRoundedRectangle(card.withWidth(3.f), 1);
        g.setColour(juce::Colours::whitesmoke);
        g.setFont(juce::FontOptions(10.f));
        g.drawText(number, card.toNearestInt(), juce::Justification::centred);
    }
    void mouseDown(const juce::MouseEvent& event) override {
        contextClick = event.mods.isPopupMenu();
        if (!contextClick) juce::Button::mouseDown(event);
    }
    void mouseUp(const juce::MouseEvent& event) override {
        if (!std::exchange(contextClick, false)) {
            juce::Button::mouseUp(event);
        } else if (getLocalBounds().contains(event.getPosition()) && onClick) {
            onClick();
        }
    }

private:
    juce::String number;
    bool contextClick = false;
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit Editor(Processor& p)
        : AudioProcessorEditor(p), processor(p),
          settings(p, [this] { closeSettings(); }, [this] { updateZoom(); }, [this] { timerCallback(); }) {

        for (auto* b : {&config, &sysex, &audition, &tools})
            addAndMakeVisible(*b);
        config.setBounds(rackWidth - 565, 12, 125, 30);
        sysex.setBounds(rackWidth - 430, 12, 125, 30);
        audition.setBounds(rackWidth - 295, 12, 125, 30);
        tools.setBounds(rackWidth - 160, 12, 140, 30);
        config.setComponentID("menu.config");
        sysex.setComponentID("menu.sysex");
        tools.setComponentID("menu.tools");
        config.onClick = [this] { showSettings(0); };
        sysex.onClick = [this] { showSettings(1); };
        tools.onClick = [this] { showSettings(2); };
        audition.setComponentID("panel.audition");
        audition.onClick = [this] { processor.requestAudition(); };
        audition.setTooltip("Audition native MIDI C4");
        report.setComponentID("status");
        addAndMakeVisible(report);
        report.setBounds(20, footerTop, rackWidth - 140, 22);
        report.setFont(juce::FontOptions(12));
        report.setBorderSize(juce::BorderSize<int>(0));
        report.setMinimumHorizontalScale(1);
        report.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(volume);
        volume.setBounds(volumeX - 32, faceplateTop + leftControlsY - 32, 64, 64);
        volume.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        volume.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        volume.setRange(0, 1);
        volume.setValue(processor.gain.load(), juce::dontSendNotification);
        volume.setComponentID("panel.volume");
        volume.setTooltip("Master mix volume");
        volume.onValueChange = [this] { processor.gain.store(float(volume.getValue())); };
        const char* names[]{"EDIT", "DATA", "EXIT",        "ENTER",        "PART left",  "PART right",
                            "MARK", "JUMP", "CURSOR left", "CURSOR right", "VALUE down", "VALUE up"};
        for (unsigned i = 0; i < keys.size(); ++i) {
            auto& key = keys[i];
            key = std::make_unique<PanelKey>(names[i]);
            const bool isModifier = panelBits[i] == markBit || panelBits[i] == jumpBit;
            key->setTooltip(juce::String(names[i]) + (isModifier ? " (Command-click to hold)" : ""));
            key->setComponentID("panel.key." + juce::String(panelBits[i]));
            key->setBounds(buttonColumns[i % 6], faceplateTop + (i < 6 ? topRow : bottomRow), keyWidth,
                           keyHeight);
            const auto mask = std::uint16_t(1u << panelBits[i]);
            if (isModifier)
                key->onCommandClick = [this, i, mask] {
                    const auto previous = latchedKey;
                    releaseLatchedKey();
                    if (previous != mask) {
                        latchedKey = mask;
                        keys[i]->setLatched(true);
                    }
                    processor.session.setPanelButtons(latchedKey | pressedKeys, false, previous);
                };
            key->onStateChange = [this, i, mask] { updatePanelKey(mask, keys[i]->isDown()); };
            addAndMakeVisible(*key);
        }
        for (unsigned slot = 0; slot < cards.size(); ++slot) {
            auto& card = cards[slot];
            card.setComponentID("panel.card." + juce::String(slot + 1));
            card.setBounds(cardLeft, faceplateTop + (slot == 0 ? topRow : bottomRow), cardWidth, keyHeight);
            card.onClick = [this, slot] { settings.showCardMenu(slot, cards[slot]); };
            addAndMakeVisible(card);
        }
        addChildComponent(settings);
        updateZoom();
        startTimerHz(30);
        timerCallback();
    }
    ~Editor() override {
        stopTimer();
        clearPanelInput();
        settings.close();
    }
    void visibilityChanged() override {
        if (!isShowing()) clearPanelInput();
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::escapeKey || !latchedKey) return false;
        clearPanelInput();
        return true;
    }
    void resized() override {
        settings.setBounds(0, 0, rackWidth, settingsHeight);
        const auto scale = juce::AffineTransform::scale(float(processor.editorZoom) / 100.f);
        for (int i = 0; i < getNumChildComponents(); ++i)
            getChildComponent(i)->setTransform(scale);
    }
    void paint(juce::Graphics& graphics) override {
        graphics.fillAll(background);
        const auto zoom = float(processor.editorZoom) / 100.f;
        const auto pixelScale = zoom * graphics.getInternalContext().getPhysicalPixelScaleFactor();
        graphics.addTransform(juce::AffineTransform::scale(zoom));
        paintPanelBackground(graphics, pixelScale);

        const auto clip = graphics.getClipBounds();
        if (!clip.intersects(lcdBounds) && !clip.intersects(ledBounds)) return;
        PanelDisplay frame = lastDisplay;
        processor.session.display(frame);
        if (clip.intersects(lcdBounds)) {
            if (lastNotice.isNotEmpty()) {
                // A transient UI notice never alters the firmware display or registers.
                frame.lcd.displayKnown = frame.lcd.displayEnabled = frame.lcd.twoLines = true;
                frame.lcd.cursor = false;
                frame.lcd.shift = 0;
                frame.lcd.ddram.fill(' ');
                frame.lcd.ddramKnown.fill(true);
                std::copy_n(lastNotice.toRawUTF8(), lastNotice.length(), frame.lcd.ddram.begin());
            }
            paintLcd(graphics, frame.lcd);
        }
        if (clip.intersects(ledBounds)) {
            graphics.setColour(juce::Colour(frame.midiLed ? 0xff62ea54 : 0xff101a12));
            graphics.fillRect(ledBounds);
        }
    }

private:
    inline static const juce::Rectangle<int> lcdBounds{lcdLeft, faceplateTop + lcdTop, lcdWidth, lcdHeight};
    inline static const juce::Rectangle<int> ledBounds{midiLedX, midiLedY, 24, 5};

    void paintPanelBackground(juce::Graphics& graphics, float pixelScale) {
        // Keep the cache bounded at high Retina zoom levels and draw at full
        // resolution when the required raster would exceed that bound.
        if (pixelScale > 2.f) {
            panelBackground = {};
            paintStaticPanel(graphics);
            return;
        }
        if (!panelBackground.isValid() || cachedScale != pixelScale) {
            panelBackground = juce::Image(juce::Image::RGB, int(std::ceil(rackWidth * pixelScale)),
                                          int(std::ceil(closedHeight * pixelScale)), false);
            cachedScale = pixelScale;
            juce::Graphics cached(panelBackground);
            cached.fillAll(background);
            cached.addTransform(juce::AffineTransform::scale(pixelScale));
            paintStaticPanel(cached);
        }
        graphics.drawImageTransformed(panelBackground, juce::AffineTransform::scale(1.f / cachedScale));
    }

    static void paintStaticPanel(juce::Graphics& g) {
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff252c32), 0, 0, background, 0, 53, false));
        g.fillRect(0, 0, rackWidth, 53);
        g.setColour(juce::Colour(0xff657078).withAlpha(.35f));
        g.drawHorizontalLine(53, 0, float(rackWidth));
        g.setColour(juce::Colours::whitesmoke);
        g.setFont(juce::FontOptions(22.f));
        g.drawText("U-220 Emulator", 20, 10, 700, 30, juce::Justification::centredLeft);
        g.setColour(juce::Colours::lightgrey);
        g.setFont(juce::FontOptions(12.f));
        g.drawText(JucePlugin_VersionString, rackWidth - 100, footerTop, 80, 22,
                   juce::Justification::centredRight);
        g.saveState();
        g.addTransform(juce::AffineTransform::translation(0, faceplateTop));
        gradient(g, {1, 1, float(rackWidth - 2), float(faceplateHeight - 2)}, juce::Colour(0xff363e43),
                 juce::Colour(0xff182229), 5);
        for (float x : {14.f, float(rackWidth - 14)}) {
            g.setColour(juce::Colour(0xff090f13));
            g.fillEllipse(x - 5, 69, 10, 10);
            g.setColour(ink);
            g.drawLine(x - 2, 74, x + 2, 74, .8f);
        }

        // Match the U-110 wordmarks and leave room for the two-line legend above the bezel.
        g.setColour(ink);
        g.setFont(juce::Font(juce::FontOptions(27)).withHorizontalScale(1.4f));
        g.drawText("Roland", brandingX, 0, 122, 27, juce::Justification::centredLeft);
        g.setColour(cyan);
        g.setFont(juce::Font(juce::FontOptions(28, juce::Font::bold)).withHorizontalScale(1.1f));
        g.drawText("U-220", modelX, 1, 96, 27, juce::Justification::centredLeft);
        g.setFont(juce::Font(juce::FontOptions(9)).withHorizontalScale(2.35f));
        g.drawText("RS-PCM", descriptorX, 2, 110, 12, juce::Justification::centredLeft);
        g.drawText("SOUND MODULE", descriptorX, 13, 190, 12, juce::Justification::centredLeft);
        text(g, "PHONES", phonesX - 35, 48, 70, 16);
        text(g, "VOLUME", volumeX - 38, 48, 76, 16);
        text(g, "MIN", volumeX - 43, 119, 30, 14, 8);
        text(g, "MAX", volumeX + 13, 119, 30, 14, 8);
        g.setColour(juce::Colour(0xff10171b));
        g.fillEllipse(phonesX - 18, leftControlsY - 18, 36, 36);
        g.setColour(ink);
        g.fillEllipse(phonesX - 14, leftControlsY - 14, 28, 28);
        g.setColour(juce::Colours::black);
        g.fillEllipse(phonesX - 10, leftControlsY - 10, 20, 20);
        gradient(g, {float(lcdLeft), float(lcdTop), float(lcdWidth), float(lcdHeight)},
                 juce::Colour(0xff121b21), juce::Colour(0xff4b595d));
        for (int x : buttonColumns) {
            for (int y : {topRow, bottomRow})
                gradient(g, {float(x), float(y), keyWidth, keyHeight}, juce::Colour(0xff41484c),
                         juce::Colour(0xff1e2428), 2);
        }
        constexpr const char* upper[]{"EDIT", "DATA", "EXIT", "ENTER"};
        for (unsigned col = 0; col < 4; ++col)
            text(g, upper[col], buttonColumns[col], topRow - 20, keyWidth, 16, 8);

        const auto pairLabel = [&](const char* label, unsigned col, int y) {
            text(g, label, buttonColumns[col], y, buttonColumns[col + 1] + keyWidth - buttonColumns[col], 12,
                 8);
        };
        const auto arrows = [&](unsigned col, int y, float first, float second, bool outlined = false) {
            panelArrow(g, float(buttonColumns[col] + keyWidth / 2), float(y), first, outlined);
            panelArrow(g, float(buttonColumns[col + 1] + keyWidth / 2), float(y), second, outlined);
        };
        constexpr auto pi = juce::MathConstants<float>::pi;
        pairLabel("PART / INST", 4, topRow - 26);
        arrows(4, topRow - 6, pi, 0.f);
        pairLabel("CURSOR", 2, bottomRow - 26);
        arrows(2, bottomRow - 6, pi, 0.f);
        pairLabel("VALUE", 4, bottomRow - 26);
        arrows(4, bottomRow - 6, pi / 2, -pi / 2, true);

        text(g, "CHORUS", buttonColumns[0], topRow + keyHeight, keyWidth, 12, 8);
        text(g, "REVERB", buttonColumns[1], topRow + keyHeight, keyWidth, 12, 8);
        const float chorusX = float(buttonColumns[0] + keyWidth / 2),
                    reverbX = float(buttonColumns[1] + keyWidth / 2);
        g.setColour(ink);
        constexpr int effectsBracketY = bottomRow - 15;
        g.drawHorizontalLine(effectsBracketY, chorusX, reverbX);
        g.drawVerticalLine(int(chorusX), effectsBracketY - 3.f, float(effectsBracketY));
        g.drawVerticalLine(int(reverbX), effectsBracketY - 3.f, float(effectsBracketY));
        text(g, "MARK", buttonColumns[0], bottomRow - 13, keyWidth, 12, 8);
        text(g, "JUMP", buttonColumns[1], bottomRow - 13, keyWidth, 12, 8);

        text(g, "PCM CARD", cardLeft, topRow - 28, cardWidth, 18, 10);
        text(g, "MIDI MESSAGE", rackWidth - 100, midiLabelTop, 80, 22, 8);
        g.restoreState();
    }

    static void paintLcd(juce::Graphics& g, const u220::Lcd& display) {
        const juce::Graphics::ScopedSaveState scope(g);
        g.addTransform(juce::AffineTransform::translation(0, faceplateTop));
        const bool lcdOn = display.displayKnown && display.displayEnabled;
        gradient(g, {float(lcdLeft + 10), float(lcdTop + 11), float(lcdWidth - 20), 76},
                 juce::Colour(lcdOn ? 0xffb9cca0 : 0xff586655), juce::Colour(lcdOn ? 0xff879b6c : 0xff526044),
                 2);
        const auto cursorCell = display.visibleCursorCell();
        const auto heading = display.row(0);
        const auto editName = heading.compare(0, 5, "Edit/") == 0
                                  ? editNameStart(display.row(1)) : std::string::npos;

        // The wider bezel fits all 24 columns at the U-110's character pitch.
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 24; ++col) {
                float x = lcdTextLeft + float(col) * lcdCellPitch, y = lcdTop + 16.f + float(row) * 35.f;
                g.setColour(juce::Colour(0xff182b14).withAlpha(.045f));
                for (int py = 0; py < 8; ++py)
                    for (int px = 0; px < 5; ++px)
                        g.fillRect(x - 1 + float(px) * 2, y + float(py) * 3, 1.5f, 2.f);
                const auto code = display.visibleCell(row, col);
                // Empty sound names use NUL, also used for the MIDI activity glyph.
                const bool nameCell = row == 0
                                          ? playNameCell(heading, row, col)
                                          : editName != std::string::npos && std::size_t(col) >= editName;
                g.setColour(juce::Colour(0xff10230b).withAlpha(.9f));
                if (cursorCell == row * 24 + col)
                    g.fillRect(x + 1.f, y + 26.f, 11.f, 2.f);
                if (code == ' ' || (code == 0 && nameCell)) continue;
                if (code >= 32 && code < 127) {
                    g.setFont(
                        juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 21, juce::Font::plain));
                    g.drawText(juce::String::charToString(code), int(x), int(y), 15, 31,
                               juce::Justification::centredLeft);
                } else {
                    for (unsigned py = 0; py < 8; ++py) {
                        const auto dots = display.glyphRow(code, py);
                        for (unsigned px = 0; px < 5; ++px)
                            if (dots & (0x10 >> px))
                                g.fillRect(x + float(px) * 2.2f, y + 4.f + float(py) * 2.8f, 1.8f, 2.3f);
                    }
                }
            }
    }

    void updateDisplay() {
        const auto revision = processor.session.displayRevision();
        const bool fault = processor.session.fault.load();
        if (revision == lastDisplayRevision && fault == lastDisplayFault && lastNotice == settings.cardNotice())
            return;
        PanelDisplay frame;
        if (!processor.session.display(frame)) return;
        lastDisplayRevision = revision;
        lastDisplayFault = fault;
        const auto transform = juce::AffineTransform::scale(float(processor.editorZoom) / 100.f);
        if (lastNotice != settings.cardNotice() || !frame.lcd.samePanelContent(lastDisplay.lcd))
            repaint(lcdBounds.toFloat().transformedBy(transform).getSmallestIntegerContainer());
        if (frame.midiLed != lastDisplay.midiLed)
            repaint(ledBounds.toFloat().transformedBy(transform).getSmallestIntegerContainer());
        lastDisplay = frame;
        lastNotice = settings.cardNotice();
    }

    juce::Image panelBackground;
    float cachedScale = 0.f;
    PanelDisplay lastDisplay;
    std::uint64_t lastDisplayRevision = 0;
    bool lastDisplayFault = false;
    juce::String lastNotice;

    static constexpr int settingsHeight = 590;
    Processor& processor;
    juce::TextButton config{"Config"}, sysex{"SysEx"}, audition{"Audition"}, tools{"Tools"};
    juce::Label report;
    Volume volume;
    std::array<PanelCardSlot, u220::pcmCardSlotCount> cards;
    std::array<std::unique_ptr<PanelKey>, 12> keys;
    std::uint16_t latchedKey = 0, pressedKeys = 0;
    EditorSettings settings;
    void releaseLatchedKey() {
        latchedKey = 0;
        for (auto& key : keys)
            key->setLatched(false);
    }

    void clearPanelInput() {
        releaseLatchedKey();
        pressedKeys = 0;
        for (auto& key : keys)
            if (key) key->cancelGesture();
        processor.session.clearPanelButtons();
    }

    void updatePanelKey(std::uint16_t key, bool down) {
        if (down) {
            pressedKeys |= key;
            const bool chord = (latchedKey & ~key) != 0;
            processor.session.setPanelButtons(latchedKey | pressedKeys, chord, 0, chord ? 0 : key);
        } else if (pressedKeys & key) {
            pressedKeys &= std::uint16_t(~key);
            if (!pressedKeys && latchedKey) releaseLatchedKey();
            processor.session.setPanelButtons(latchedKey | pressedKeys);
        }
    }

    int previousControls = -1;
    std::uint64_t previousStatus = 0;
    juce::String statusText;
    bool showingFault = false;
    void timerCallback() override {
        const bool loaded = processor.session.loaded.load(), busy = processor.session.busy.load(),
                   fault = processor.session.fault.load();
        if (!volume.isMouseButtonDown()) volume.setValue(processor.gain.load(), juce::dontSendNotification);
        const int controls = loaded | (busy << 1) | (fault << 2) | (settings.isChoosing() << 3);
        if (controls != previousControls) {
            previousControls = controls;
            if (!loaded || fault) clearPanelInput();
            for (auto& key : keys)
                key->setEnabled(loaded && !fault);
            audition.setEnabled(loaded && !busy && !fault);
            for (auto* menu : {&config, &sysex, &tools})
                menu->setEnabled(!settings.isChoosing());
            report.setColour(juce::Label::textColourId, loaded ? accent : juce::Colours::lightgrey);
        }
        if ((!loaded || busy || fault) && latchedKey) clearPanelInput();
        const auto revision = processor.statusRevision();
        if (previousStatus != revision || showingFault != (fault && !busy)) {
            previousStatus = revision;
            showingFault = fault && !busy;
            statusText = showingFault ? "Native audio stopped. Open Config and choose Warm boot." : processor.status();
            report.setText(statusText, juce::dontSendNotification);
        }
        if (settings.updateCards())
            for (unsigned slot = 0; slot < cards.size(); ++slot)
                cards[slot].update(slot, settings.cardSlot(slot));
        settings.updateCardNotice();
        if (settings.isVisible()) settings.updateSettings(loaded, busy, fault, statusText);
        updateDisplay();
    }

    void updateZoom() {
        const auto scale = float(processor.editorZoom) / 100.f;
        const auto height = settings.isVisible() ? settingsHeight : closedHeight;
        setSize(juce::roundToInt(rackWidth * scale), juce::roundToInt(height * scale));
        resized();
        repaint();
    }
    void showSettings(unsigned page) {
        if (settings.isChoosing()) return;
        clearPanelInput();
        settings.open(page);
        updateZoom();
        timerCallback();
    }

    void closeSettings() {
        if (settings.isChoosing()) return;
        settings.close();
        updateZoom();
    }
};

juce::AudioProcessorEditor* Processor::createEditor() {
    standaloneStarting.store(false);
    return new Editor(*this);
}
