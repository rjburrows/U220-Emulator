#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "../src/engine.h"
inline constexpr int maxSavedStateBytes = 112 * 1024;

struct SavedSound {
    juce::String folder;
    unsigned revision = 2;
    float gain = .75f;
    std::shared_ptr<const u220::BatteryImage> memory;
    juce::int64 savedAtMs = 0;
    u220::PcmCardSlots cards;
};
juce::MemoryBlock encodeSound(const SavedSound&);
bool decodeSound(const void*, int, SavedSound&, juce::String& error);
