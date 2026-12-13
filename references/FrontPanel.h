#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "probe.h"
#include "machine.h"
#include "MidiActivity.h"
#include <memory>
#include <atomic>

// Drawn rack panel in the D20 visual style. Physical controls remain inert until
// their board/firmware paths exist. Rendering never writes emulated state.
class U110FrontPanel final : public juce::Component {
public:
    U110FrontPanel();
    void update(std::shared_ptr<const u110::ProbeResult>);
    void bindVolume(std::atomic<float>&);
    void syncVolume(float);
    void bindButtons(std::function<void(unsigned,bool)>);
    void setPanelEnabled(bool);
    void updateLive(const u110::PanelFrame&);
    void setMidiActivity(const MidiActivityDisplay::Lights&);
    void paint(juce::Graphics&) override;
    // Approved base aspect ratio; future Config zoom must scale uniformly.
    static constexpr int panelWidth=1440,panelHeight=148;
private:
    class Cap final : public juce::TextButton {
    public:
        explicit Cap(const juce::String& name):TextButton(name) {}
        void paintButton(juce::Graphics&,bool,bool) override;
        void setLamp(bool value){if(lit!=value){lit=value;repaint();}}
    private:
        bool lit=false;
    };
    class Volume final : public juce::Slider {
    public:
        Volume();
        void paint(juce::Graphics&) override;
    } volume;
    class CardSlot final : public juce::Component {
    public:
        void paint(juce::Graphics&) override;
    };
    std::array<std::unique_ptr<Cap>,6> buttons;
    std::array<CardSlot,4> cards;
    std::shared_ptr<const u110::ProbeResult> boot;
    u110::PanelFrame live;
    bool hasLive=false;
    MidiActivityDisplay::Lights midiLights;
    void updateLamps(const u110::PanelLeds&);
    std::array<bool,6> physicalDown{};
    std::function<void(unsigned,bool)> buttonCallback;
};
