#include "DeviceController.h"
using namespace juce;

DeviceController::DeviceController (AudioEngine& e) : engine (e)
{
    manager.addChangeListener (this);
}

DeviceController::~DeviceController()
{
    stopTimer();
    manager.removeChangeListener (this);
    manager.removeMidiInputDeviceCallback ({}, &engine);
    manager.removeAudioCallback (&engine);
    manager.closeAudioDevice();
}

String DeviceController::initialiseFrom (const XmlElement* saved)
{
    const auto error = manager.initialise (2, 2, saved, saved == nullptr);

    if (saved != nullptr)
    {
        wantedType = saved->getStringAttribute ("deviceType");
        manager.getAudioDeviceSetup (wanted);
        wanted.inputDeviceName = saved->getStringAttribute ("audioInputDeviceName", saved->getStringAttribute ("audioDeviceName"));
        wanted.outputDeviceName = saved->getStringAttribute ("audioOutputDeviceName", saved->getStringAttribute ("audioDeviceName"));
        if (! runningWanted()) { manager.getAudioDeviceSetup (fallback); setLost (true); }
        else adopt();
    }
    else
        adopt();
    return error;
}

void DeviceController::openSaved (const XmlElement& saved)     { initialiseFrom (&saved); }

String DeviceController::open (const XmlElement* saved)
{
    const auto error = initialiseFrom (saved);
    manager.addAudioCallback (&engine);
    manager.addMidiInputDeviceCallback ({}, &engine);
    startTimer (1000);
    return error;
}

std::unique_ptr<XmlElement> DeviceController::createState() const
{
    auto xml = manager.createStateXml();
    if (xml != nullptr && lost)
    {
        // Remember the interface the user chose, not the stand-in.
        xml->setAttribute ("deviceType", wantedType);
        xml->setAttribute ("audioInputDeviceName", wanted.inputDeviceName);
        xml->setAttribute ("audioOutputDeviceName", wanted.outputDeviceName);
        if (wanted.sampleRate > 0) xml->setAttribute ("audioDeviceRate", wanted.sampleRate);
        if (wanted.bufferSize > 0) xml->setAttribute ("audioDeviceBufferSize", wanted.bufferSize);
        if (! wanted.useDefaultInputChannels)  xml->setAttribute ("audioDeviceInChans", wanted.inputChannels.toString (2));
        if (! wanted.useDefaultOutputChannels) xml->setAttribute ("audioDeviceOutChans", wanted.outputChannels.toString (2));
    }
    return xml;
}

bool DeviceController::runningWanted() const
{
    auto* d = manager.getCurrentAudioDevice();
    const auto s = manager.getAudioDeviceSetup();
    return d != nullptr && d->isOpen() && manager.getCurrentAudioDeviceType() == wantedType
        && s.inputDeviceName == wanted.inputDeviceName && s.outputDeviceName == wanted.outputDeviceName;
}

bool DeviceController::wantedIsListed (bool rescan)
{
    for (auto* type : manager.getAvailableDeviceTypes())
        if (type->getTypeName() == wantedType)
        {
            if (rescan) type->scanForDevices();
            return (wanted.inputDeviceName.isEmpty()  || type->getDeviceNames (true).contains (wanted.inputDeviceName))
                && (wanted.outputDeviceName.isEmpty() || type->getDeviceNames (false).contains (wanted.outputDeviceName));
        }
    return false;
}

void DeviceController::adopt()
{
    wanted = manager.getAudioDeviceSetup();
    wantedType = manager.getCurrentAudioDeviceType();
    setLost (false);
}

void DeviceController::setLost (bool nowLost)
{
    engine.deviceHold = nowLost;
    if (std::exchange (lost, nowLost) == nowLost) return;
    retryDelay = 1;
    retryIn = 2;            // give a re-enumerating USB device a moment before the first attempt
    Logger::writeToLog (nowLost ? "Audio interface lost: " + getWantedName() : "Audio interface active: " + getWantedName());
    sendChangeMessage();
}

void DeviceController::changeListenerCallback (ChangeBroadcaster*)
{
    const auto now = manager.getAudioDeviceSetup();
    const bool open = manager.getCurrentAudioDevice() != nullptr;

    if (runningWanted())
        adopt();                                    // same interface, maybe a new rate or buffer
    else if (userIsEditing && open && ! (lost && now == fallback))
        adopt();                                    // the user picked something else
    else if (! lost)
    {
        if (open && wantedIsListed (false)) adopt();
        else { fallback = now; setLost (true); }
    }
    else
        fallback = now;

    sendChangeMessage();
}

void DeviceController::timerCallback()
{
    // An unplugged interface does not always produce an error. Sometimes the callbacks just stop.
    auto* device = manager.getCurrentAudioDevice();
    const auto count = engine.callbackCount.load();
    stalledTicks = (device != nullptr && count == lastCallbacks) ? stalledTicks + 1 : 0;
    lastCallbacks = count;

    if (! lost && wantedType.isNotEmpty() && getWantedName().isNotEmpty()
         && (stalledTicks >= 3 || (device == nullptr && ! userIsEditing)))
    {
        manager.closeAudioDevice();
        fallback = manager.getAudioDeviceSetup();
        stalledTicks = 0;
        setLost (true);
    }

    if (lost && ! userIsEditing && --retryIn <= 0)
    {
        retryDelay = jmin (10, retryDelay * 2);     // back off: reopening a broken driver is not free
        retryIn = retryDelay;

        if (wantedIsListed (true))
        {
            manager.setCurrentAudioDeviceType (wantedType, true);
            const auto error = manager.setAudioDeviceSetup (wanted, true);
            if (error.isEmpty() && runningWanted()) adopt();
            else Logger::writeToLog ("Interface could not be reopened yet: " + error);
        }
    }
}

StringArray DeviceController::getActiveInputNames() const
{
    StringArray names;
    if (auto* d = manager.getCurrentAudioDevice())
    {
        const auto all = d->getInputChannelNames();
        const auto active = d->getActiveInputChannels();
        for (int i = 0; i < all.size(); ++i)
            if (active[i]) names.add (all[i]);
    }
    return names;
}

double DeviceController::getRoundTripMs() const
{
    if (auto* d = manager.getCurrentAudioDevice())
        if (d->getCurrentSampleRate() > 0)
            return 1000.0 * (d->getInputLatencyInSamples() + d->getOutputLatencyInSamples()) / d->getCurrentSampleRate();
    return 0;
}
