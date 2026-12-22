#pragma once

namespace juce {
class AudioProcessor;
class File;
class String;
class PropertySet;
} // namespace juce

namespace u220 {
void restoreResume(juce::AudioProcessor&, const juce::String&);
void saveResume(juce::AudioProcessor&, juce::PropertySet&);
bool allowStandaloneReset(juce::AudioProcessor&);
bool loadStandaloneStateFile(juce::AudioProcessor&, const juce::File&);
}
