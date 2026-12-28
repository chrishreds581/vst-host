// Misbehaves on purpose as soon as a host creates it.
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstdlib>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { for (;;) juce::Thread::sleep (100); }
