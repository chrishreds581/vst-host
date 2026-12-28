#pragma once
#include "AudioEngine.h"

/** Opens the audio interface and brings it back after it disappears.

    If the chosen interface is unplugged, the OS default device may take over. For a guitarist this
    could mean a laptop microphone feeding laptop speakers through a high-gain amp, so the output
    is held silent until the chosen interface returns or the user picks another one. */
class DeviceController final : public juce::ChangeBroadcaster,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    explicit DeviceController (AudioEngine&);
    ~DeviceController() override;

    juce::String open (const juce::XmlElement* savedState);
    /** Switches to the interface stored in a configuration file. */
    void openSaved (const juce::XmlElement& savedState);
    std::unique_ptr<juce::XmlElement> createState() const;
    juce::AudioDeviceManager& getManager()  { return manager; }

    bool isLost() const                     { return lost; }
    juce::String getWantedName() const      { return wanted.inputDeviceName.isNotEmpty() ? wanted.inputDeviceName : wanted.outputDeviceName; }
    juce::StringArray getActiveInputNames() const;
    double getRoundTripMs() const;          // as reported by the driver

    std::atomic<bool> userIsEditing { false };  // set while the settings window is open

    void checkNow()                         { timerCallback(); }

private:
    juce::String initialiseFrom (const juce::XmlElement*);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    bool runningWanted() const;
    bool wantedIsListed (bool rescan);
    void adopt();
    void setLost (bool);

    AudioEngine& engine;
    juce::AudioDeviceManager manager;
    juce::AudioDeviceManager::AudioDeviceSetup wanted, fallback;
    juce::String wantedType;
    bool lost = false;
    juce::uint32 lastCallbacks = 0;
    int stalledTicks = 0, retryIn = 0, retryDelay = 1;
};
