#pragma once
#include "MidiQueue.h"

/** The real-time path: interface input -> hosted plugin -> interface output.

    Threading contract
    - process() runs on the audio thread. It never allocates, never waits and never touches files.
      The plugin pointer is guarded by a spin lock that the audio thread only *tries* to take.
    - Everything marked [message] runs on the message thread. The plugin is always detached from
      the audio thread before it is prepared, released or re-configured. */
class AudioEngine final : public juce::AudioIODeviceCallback,
                          public juce::MidiInputCallback,
                          private juce::AsyncUpdater
{
public:
    AudioEngine();
    ~AudioEngine() override;

    //== plugin [message] ======================================================
    /** Attaches a plugin the caller owns (nullptr detaches). When this returns, the audio thread
        no longer references the previous plugin and its resources have been released. */
    void setPlugin (juce::AudioPluginInstance*);
    juce::AudioPluginInstance* getPlugin() const noexcept   { return plugin; }

    /** Picks a guitar-friendly layout: stereo->stereo, else mono->stereo, else mono->mono. */
    static void chooseLayout (juce::AudioProcessor&);

    //== preparation ===========================================================
    void prepare (double sampleRate, int maxBlockSize);     // [message]
    double getSampleRate() const noexcept   { return sampleRate; }
    int getBlockSize() const noexcept       { return blockSize; }

    //== audio thread ==========================================================
    void process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept;

    //== controls (any thread) =================================================
    /** Indexes count the *active* device inputs. Equal values = mono source. */
    void setInputRouting (int left, int right) noexcept     { inLeft = left; inRight = right; }
    int  getInputLeft() const noexcept                      { return inLeft; }
    int  getInputRight() const noexcept                     { return inRight; }
    std::atomic<bool>  outputMono { false }, bypassed { false }, muted { false };
    std::atomic<bool>  deviceHold { false };                // forced silence after losing the interface
    std::atomic<float> masterGain { 1.0f };
    std::atomic<double> tempo { 120.0 };

    //== meters: peak since last read ==========================================
    std::array<std::atomic<float>, 2> inputPeak {}, outputPeak {};
    static float readPeak (std::atomic<float>& a) noexcept  { return a.exchange (0.0f); }
    std::atomic<juce::uint32> callbackCount { 0 }, invalidSampleBlocks { 0 };

    //== MIDI controller mapping ===============================================
    static constexpr int numControllers = 16 * 128;
    void setControllerMapping (int channel0, int cc, int paramIndex) noexcept;
    void clearMappingsFor (int paramIndex) noexcept;
    void clearAllMappings() noexcept;
    int  findControllerFor (int paramIndex) const noexcept;             // channel*128+cc, or -1
    int  getMapping (int controller) const noexcept         { return ccMap[(size_t) controller]; }
    std::atomic<int> learnParam { -1 };                                 // next CC gets bound to this
    void injectMidi (const juce::MidiMessage& m)            { handleIncomingMidiMessage (nullptr, m); }

    //== device callbacks ======================================================
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String&) override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

private:
    struct PlayHead final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override;
        double bpm = 120.0, rate = 48000.0, ppq = 0.0;
        juce::int64 samples = 0;
    };

    void processChunk (const float* const*, int, float* const*, int, int offset, int n) noexcept;
    void runPlugin (int n) noexcept;
    void gatherMidi() noexcept;
    void swapActive (juce::AudioPluginInstance*);
    void prepareAttached();
    void handleAsyncUpdate() override;

    juce::AudioPluginInstance* plugin = nullptr;        // message thread's view
    juce::AudioPluginInstance* active = nullptr;        // audio thread's view, guarded by swapLock
    juce::SpinLock swapLock;

    std::atomic<int> inLeft { 0 }, inRight { 0 };
    std::atomic<bool> fadeOutPlugin { false };
    double sampleRate = 0.0, pendingRate = 0.0;
    int blockSize = 0, pendingBlock = 0;

    juce::AudioBuffer<float> dry, wet, pluginBuffer;
    juce::MidiBuffer midi;
    MidiQueue midiQueue;
    PlayHead playHead;
    juce::SmoothedValue<float> gainRamp, bypassRamp, pluginRamp;
    std::array<std::atomic<int>, (size_t) numControllers> ccMap;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
