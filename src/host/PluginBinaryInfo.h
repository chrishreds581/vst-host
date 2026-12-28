#pragma once
#include "../Common.h"

/** Reads a VST3's binary headers and Info.plist without running any of its code, so that an
    incompatible plugin can be explained instead of just failing to load. */
struct PluginBinaryInfo
{
    enum class Platform { unknown, mac, windows, linux };

    juce::StringArray macArchs, windowsArchs, linuxArchs;   // "x86_64", "arm64", "x86", "arm64ec"
    juce::String minimumMacOS;                              // from Info.plist, e.g. "14.0"

    static PluginBinaryInfo read (const juce::File& vst3, juce::Array<juce::File>* binariesForThisPlatform = nullptr);
    static juce::StringArray architecturesInBinary (const juce::File&, Platform&);

    /** Empty when nothing rules the plugin out on the given system. */
    juce::String findProblem (Platform, const juce::String& hostArch, int osMajor, int osMinor) const;
    juce::String findProblemOnThisMachine() const;
    juce::String describe() const;

    static Platform currentPlatform();
    static juce::String currentArch();

    /** Accepts a bundle or anything inside one, and returns the bundle itself. */
    static juce::File resolveBundle (juce::File);

    /** The vendor's published minimum OS where it is known. Advice only, it never blocks loading. */
    static juce::String knownRequirementNote (const juce::String& pluginName);
};
