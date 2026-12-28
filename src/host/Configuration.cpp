#include "Configuration.h"
using namespace juce;

static String parameterId (const AudioProcessorParameter& p)
{
    if (auto* h = dynamic_cast<const HostedAudioProcessorParameter*> (&p)) return h->getParameterID();
    return String (p.getParameterIndex());
}

std::unique_ptr<XmlElement> Configuration::capture (const AudioEngine& engine, const PluginHost& host, const DeviceController& devices)
{
    auto xml = std::make_unique<XmlElement> ("VST3HOST");
    xml->setAttribute ("version", 1);
    xml->setAttribute ("inputLeft", engine.getInputLeft());
    xml->setAttribute ("inputRight", engine.getInputRight());
    xml->setAttribute ("outputMono", engine.outputMono.load());
    xml->setAttribute ("masterGain", engine.masterGain.load());
    xml->setAttribute ("muted", engine.muted.load());
    xml->setAttribute ("bypassed", engine.bypassed.load());
    xml->setAttribute ("tempo", engine.tempo.load());

    if (auto* plugin = host.getPlugin())
    {
        auto* p = xml->createNewChildElement ("HOSTEDPLUGIN");
        p->addChildElement (host.getDescription().createXml().release());
        p->createNewChildElement ("STATE")->addTextElement (host.getState().toBase64Encoding());

        const auto& params = plugin->getParameters();
        for (int i = 0; i < AudioEngine::numControllers; ++i)
            if (const int index = engine.getMapping (i); isPositiveAndBelow (index, params.size()))
            {
                auto* m = p->createNewChildElement ("CC");
                m->setAttribute ("controller", i);
                m->setAttribute ("param", parameterId (*params[index]));
            }
    }

    if (auto device = devices.createState()) xml->addChildElement (device.release());
    return xml;
}

bool Configuration::isValid (const XmlElement* xml)     { return xml != nullptr && xml->hasTagName ("VST3HOST"); }

void Configuration::applyLevels (const XmlElement& xml, AudioEngine& engine)
{
    engine.setInputRouting (xml.getIntAttribute ("inputLeft"), xml.getIntAttribute ("inputRight"));
    engine.outputMono = xml.getBoolAttribute ("outputMono");
    engine.masterGain = (float) jlimit (0.0, 2.0, xml.getDoubleAttribute ("masterGain", 1.0));
    engine.muted = xml.getBoolAttribute ("muted");
    engine.bypassed = xml.getBoolAttribute ("bypassed");
    engine.tempo = jlimit (20.0, 400.0, xml.getDoubleAttribute ("tempo", 120.0));
}

const XmlElement* Configuration::audioDevice (const XmlElement& xml)    { return xml.getChildByName ("DEVICESETUP"); }

bool Configuration::readPlugin (const XmlElement& xml, PluginDescription& d, MemoryBlock& state)
{
    auto* p = xml.getChildByName ("HOSTEDPLUGIN");
    if (p == nullptr || p->getFirstChildElement() == nullptr || ! d.loadFromXml (*p->getFirstChildElement())) return false;
    if (auto* s = p->getChildByName ("STATE")) state.fromBase64Encoding (s->getAllSubText().trim());
    return true;
}

void Configuration::applyControllerMap (const XmlElement& xml, AudioEngine& engine)
{
    auto* p = xml.getChildByName ("HOSTEDPLUGIN");
    if (p == nullptr || engine.getPlugin() == nullptr) return;
    for (auto* m : p->getChildWithTagNameIterator ("CC"))
        for (auto* param : engine.getPlugin()->getParameters())
            if (parameterId (*param) == m->getStringAttribute ("param"))
            {
                const int c = m->getIntAttribute ("controller");
                engine.setControllerMapping (c / 128, c % 128, param->getParameterIndex());
            }
}
