#pragma once
#include "../engine/DeviceController.h"
#include "PluginHost.h"

/** Everything needed to get back to a sound: plugin, its full state, routing, levels and interface.
    Used for the automatic session and for the user's own .vsthost files. */
namespace Configuration
{
    std::unique_ptr<juce::XmlElement> capture (const AudioEngine&, const PluginHost&, const DeviceController&);
    bool isValid (const juce::XmlElement*);

    void applyLevels (const juce::XmlElement&, AudioEngine&);
    const juce::XmlElement* audioDevice (const juce::XmlElement&);

    /** False if no plugin was stored. */
    bool readPlugin (const juce::XmlElement&, juce::PluginDescription&, juce::MemoryBlock& state);
    /** Call after the plugin has loaded: mappings refer to its parameters. */
    void applyControllerMap (const juce::XmlElement&, AudioEngine&);

    inline const char* const fileExtension = ".vsthost";
}
