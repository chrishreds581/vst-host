#include "PluginHost.h"
using namespace juce;

PluginHost::PluginHost (AudioEngine& e) : engine (e)
{
    formats.addFormat (std::make_unique<VST3PluginFormat>());
}

PluginHost::~PluginHost()   { unload(); }

String PluginHost::takeCrashedLoad()
{
    const auto f = AppInfo::loadSentinelFile();
    const auto name = f.loadFileAsString().trim();
    f.deleteFile();
    return name;
}

void PluginHost::load (const PluginDescription& d, const MemoryBlock& state, Callback done)
{
    if (loading)
        return done ("Another plugin is still loading.");

    const auto info = PluginBinaryInfo::read (File (d.fileOrIdentifier));
    if (const auto problem = info.findProblemOnThisMachine(); problem.isNotEmpty())
        return done (problem);

    loading = true;
    sendChangeMessage();
    Logger::writeToLog ("Loading " + d.name + " " + d.version + " from " + d.fileOrIdentifier + " (" + info.describe() + ")");
    AppInfo::loadSentinelFile().replaceWithText (d.name);

    const double rate = engine.getSampleRate() > 0 ? engine.getSampleRate() : 48000.0;
    const int block = engine.getBlockSize() > 0 ? engine.getBlockSize() : 512;

    formats.createPluginInstanceAsync (d, rate, block,
        [ref = WeakReference<PluginHost> (this), d, state, done] (std::unique_ptr<AudioPluginInstance> instance, const String& error)
    {
        auto* self = ref.get();
        if (self == nullptr) return;

        String message;
        if (instance == nullptr)
        {
            message = error.isNotEmpty() ? error : String ("The plugin could not be created.");
            if (const auto note = PluginBinaryInfo::knownRequirementNote (d.name); note.isNotEmpty()) message << "\n" << note;
            Logger::writeToLog ("Load failed: " + message);
        }
        else
        {
            AudioEngine::chooseLayout (*instance);
            if (! state.isEmpty())
                instance->setStateInformation (state.getData(), (int) state.getSize());

            self->unload();
            self->plugin = std::move (instance);
            self->description = d;
            self->engine.setPlugin (self->plugin.get());
            Logger::writeToLog ("Loaded " + d.name + ": " + String (self->plugin->getTotalNumInputChannels()) + " in, "
                                + String (self->plugin->getTotalNumOutputChannels()) + " out, "
                                + String (self->plugin->getParameters().size()) + " parameters");
        }

        AppInfo::loadSentinelFile().deleteFile();
        self->loading = false;
        self->sendChangeMessage();
        done (message);
    });
}

void PluginHost::unload()
{
    if (plugin == nullptr) return;
    if (beforeUnload) beforeUnload();
    engine.setPlugin (nullptr);
    engine.clearAllMappings();      // indexes belong to the plugin that is going away
    engine.learnParam = -1;
    Logger::writeToLog ("Unloading " + description.name);
    plugin.reset();
    description = {};
    sendChangeMessage();
}

MemoryBlock PluginHost::getState() const
{
    MemoryBlock m;
    if (plugin != nullptr) plugin->getStateInformation (m);
    return m;
}

void PluginHost::setState (const MemoryBlock& m)
{
    if (plugin != nullptr && ! m.isEmpty()) plugin->setStateInformation (m.getData(), (int) m.getSize());
}

bool PluginHost::savePreset (const File& file) const
{
    auto* client = plugin != nullptr ? plugin->getVST3Client() : nullptr;
    if (client == nullptr) return false;
    const auto data = client->getPreset();
    return ! data.isEmpty() && file.replaceWithData (data.getData(), data.getSize());
}

bool PluginHost::loadPreset (const File& file)
{
    auto* client = plugin != nullptr ? plugin->getVST3Client() : nullptr;
    MemoryBlock data;
    return client != nullptr && file.loadFileAsData (data) && client->setPreset (data);
}
