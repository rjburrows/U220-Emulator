#pragma once

namespace juce {
class AudioProcessor;
class File;
} // namespace juce

namespace u220 {
bool loadStandaloneStateFile(juce::AudioProcessor&, const juce::File&);
}
