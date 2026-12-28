#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#ifndef VSTHOST_VERSION
 #define VSTHOST_VERSION "0.0.0"
#endif
#ifndef VSTHOST_BUILD_FLAVOUR
 #define VSTHOST_BUILD_FLAVOUR "development"
#endif

namespace AppInfo
{
    inline const juce::String name { "VST3 Host" };
    juce::File dataFolder();        // settings, plugin cache, logs
    juce::File logFolder();
    juce::File sessionFile();
    juce::File pluginCacheFile();
    juce::File loadSentinelFile();  // exists only while a plugin is being instantiated
    juce::File runSentinelFile();   // exists only while the app is running
    juce::String describeSystem();
}
