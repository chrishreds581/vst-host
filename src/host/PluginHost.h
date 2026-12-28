#pragma once
#include "../engine/AudioEngine.h"
#include "PluginBinaryInfo.h"

/** Owns the one hosted plugin and its life cycle. Message thread only. */
class PluginHost final : public juce::ChangeBroadcaster
{
public:
    explicit PluginHost (AudioEngine&);
    ~PluginHost() override;

    /** Called with an empty string on success. The current plugin keeps running until its
        replacement has been created, and stays loaded if that fails. */
    using Callback = std::function<void (const juce::String& error)>;
    void load (const juce::PluginDescription&, const juce::MemoryBlock& state, Callback);
    void unload();

    juce::AudioPluginInstance* getPlugin() const    { return plugin.get(); }
    juce::PluginDescription getDescription() const  { return description; }
    bool isLoading() const                          { return loading; }

    /** Runs just before a plugin is destroyed: every editor must be closed here. */
    std::function<void()> beforeUnload;

    juce::MemoryBlock getState() const;
    void setState (const juce::MemoryBlock&);
    bool savePreset (const juce::File& vstpreset) const;    // standard .vstpreset files
    bool loadPreset (const juce::File& vstpreset);

    /** The plugin that was being created when the app last died, if any. */
    static juce::String takeCrashedLoad();

private:
    AudioEngine& engine;
    juce::AudioPluginFormatManager formats;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::PluginDescription description;
    bool loading = false;
    JUCE_DECLARE_WEAK_REFERENCEABLE (PluginHost)
};
