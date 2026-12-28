#include "AudioEngine.h"

using namespace juce;

static void raisePeak (std::atomic<float>& peak, float v) noexcept
{
    auto old = peak.load (std::memory_order_relaxed);
    while (v > old && ! peak.compare_exchange_weak (old, v, std::memory_order_relaxed)) {}
}

AudioEngine::AudioEngine()
{
    clearAllMappings();
    midi.ensureSize (16384);
}

AudioEngine::~AudioEngine()
{
    cancelPendingUpdate();
    setPlugin (nullptr);
}

//==============================================================================
void AudioEngine::chooseLayout (AudioProcessor& p)
{
    const auto original = p.getBusesLayout();
    const auto mono = AudioChannelSet::mono(), stereo = AudioChannelSet::stereo();

    auto attempt = [&] (const AudioChannelSet& in, const AudioChannelSet& out, bool disableExtras)
    {
        auto layout = original;
        if (! layout.inputBuses.isEmpty())  layout.inputBuses.getReference (0)  = in;
        if (! layout.outputBuses.isEmpty()) layout.outputBuses.getReference (0) = out;
        if (disableExtras)
        {
            for (int i = 1; i < layout.inputBuses.size(); ++i)  layout.inputBuses.getReference (i)  = AudioChannelSet::disabled();
            for (int i = 1; i < layout.outputBuses.size(); ++i) layout.outputBuses.getReference (i) = AudioChannelSet::disabled();
        }
        return p.setBusesLayout (layout);
    };

    for (const bool disableExtras : { true, false })
        if (attempt (stereo, stereo, disableExtras) || attempt (mono, stereo, disableExtras) || attempt (mono, mono, disableExtras))
            return;
    // Nothing accepted: the plugin keeps its own default layout and runPlugin() adapts to it.
}

void AudioEngine::swapActive (AudioPluginInstance* p)
{
    const SpinLock::ScopedLockType sl (swapLock);
    active = p;
}

void AudioEngine::setPlugin (AudioPluginInstance* newPlugin)
{
    if (plugin == newPlugin)
        return;

    if (auto* old = plugin)
    {
        // Let the audio thread fade the old plugin out first so that unloading does not click.
        if (callbackCount.load() != 0 && sampleRate > 0)
        {
            fadeOutPlugin = true;
            const auto start = callbackCount.load();
            const auto deadline = Time::getMillisecondCounter() + 120;
            const auto needed = (uint32) std::ceil (0.03 * sampleRate / jmax (1, blockSize)) + 1;
            while (callbackCount.load() - start < needed && Time::getMillisecondCounter() < deadline)
                Thread::sleep (2);
        }
        swapActive (nullptr);
        plugin = nullptr;
        old->setPlayHead (nullptr);
        old->releaseResources();
    }

    plugin = newPlugin;

    if (plugin != nullptr)
    {
        plugin->setPlayHead (&playHead);
        prepareAttached();
    }
}

void AudioEngine::prepareAttached()
{
    if (plugin == nullptr || sampleRate <= 0 || blockSize <= 0)
        return;     // no device yet: prepare() attaches it as soon as one starts

    swapActive (nullptr);
    plugin->setNonRealtime (false);
    plugin->setRateAndBufferSizeDetails (sampleRate, blockSize);
    plugin->prepareToPlay (sampleRate, blockSize);

    const int channels = jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
    pluginBuffer.setSize (channels, blockSize);
    pluginBuffer.clear();
    pluginRamp.reset (sampleRate, 0.025);
    pluginRamp.setCurrentAndTargetValue (0.0f);
    fadeOutPlugin = false;
    swapActive (plugin);
}

void AudioEngine::prepare (double newRate, int newBlock)
{
    swapActive (nullptr);

    if (plugin != nullptr && (! approximatelyEqual (newRate, sampleRate) || newBlock != blockSize))
        plugin->releaseResources();

    {
        // A spare lock hold keeps process() out while its buffers are resized.
        const SpinLock::ScopedLockType sl (swapLock);
        dry.setSize (2, newBlock);
        wet.setSize (2, newBlock);
        gainRamp.reset (newRate, 0.02);
        gainRamp.setCurrentAndTargetValue (0.0f);           // always fade in after a device start
        bypassRamp.reset (newRate, 0.01);
        bypassRamp.setCurrentAndTargetValue (bypassed ? 1.0f : 0.0f);
        playHead.rate = newRate;
        sampleRate = newRate;
        blockSize = newBlock;
    }
    prepareAttached();
}

//==============================================================================
void AudioEngine::process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept
{
    const ScopedNoDenormals noDenormals;
    callbackCount.fetch_add (1, std::memory_order_relaxed);

    const SpinLock::ScopedTryLockType lock (swapLock);

    if (! lock.isLocked() || blockSize <= 0)
    {
        for (int c = 0; c < numOut; ++c)
            if (out[c] != nullptr) FloatVectorOperations::clear (out[c], numSamples);
        return;
    }

    // Some drivers deliver more samples than they announced, so never exceed the prepared size.
    for (int offset = 0; offset < numSamples;)
    {
        const int n = jmin (blockSize, numSamples - offset);
        processChunk (in, numIn, out, numOut, offset, n);
        offset += n;
    }
}

void AudioEngine::processChunk (const float* const* in, int numIn, float* const* out, int numOut, int offset, int n) noexcept
{
    const int routes[] { inLeft.load (std::memory_order_relaxed), inRight.load (std::memory_order_relaxed) };

    for (int c = 0; c < 2; ++c)
    {
        const int src = routes[c];
        if (isPositiveAndBelow (src, numIn) && in[src] != nullptr)
            FloatVectorOperations::copy (dry.getWritePointer (c), in[src] + offset, n);
        else
            dry.clear (c, 0, n);
        raisePeak (inputPeak[(size_t) c], dry.getMagnitude (c, 0, n));
    }

    gatherMidi();

    // Keep the plugin running until the bypass cross-fade has finished, then stop spending CPU on it.
    const bool bypass = bypassed.load (std::memory_order_relaxed);
    bypassRamp.setTargetValue (bypass ? 1.0f : 0.0f);
    const bool fullyBypassed = bypass && ! bypassRamp.isSmoothing();

    if (active != nullptr && ! fullyBypassed)
        runPlugin (n);
    else
        for (int c = 0; c < 2; ++c) wet.clear (c, 0, n);

    playHead.samples += n;
    playHead.ppq += n * playHead.bpm / (60.0 * playHead.rate);

    if (active != nullptr && (bypass || bypassRamp.isSmoothing()))
    {
        for (int i = 0; i < n; ++i)
        {
            const float b = bypassRamp.getNextValue();
            for (int c = 0; c < 2; ++c)
            {
                auto* w = wet.getWritePointer (c);
                w[i] = w[i] * (1.0f - b) + dry.getReadPointer (c)[i] * b;
            }
        }
    }

    // A misbehaving plugin must never push NaN or infinity into someone's monitors.
    for (int c = 0; c < 2; ++c)
    {
        auto* w = wet.getWritePointer (c);
        bool ok = true;
        for (int i = 0; i < n; ++i) ok = ok && std::isfinite (w[i]);
        if (! ok)
        {
            wet.clear (c, 0, n);
            invalidSampleBlocks.fetch_add (1, std::memory_order_relaxed);
        }
    }

    const bool silent = muted.load (std::memory_order_relaxed) || deviceHold.load (std::memory_order_relaxed);
    gainRamp.setTargetValue (silent ? 0.0f : masterGain.load (std::memory_order_relaxed));
    {
        float* chans[] { wet.getWritePointer (0), wet.getWritePointer (1) };
        for (int i = 0; i < n; ++i)
        {
            const float g = gainRamp.getNextValue();
            chans[0][i] *= g;
            chans[1][i] *= g;
        }
    }

    if (outputMono.load (std::memory_order_relaxed) || numOut == 1)
    {
        auto* l = wet.getWritePointer (0);
        FloatVectorOperations::add (l, wet.getReadPointer (1), n);
        FloatVectorOperations::multiply (l, 0.5f, n);
        wet.copyFrom (1, 0, wet, 0, 0, n);
    }

    for (int c = 0; c < numOut; ++c)
    {
        if (out[c] == nullptr) continue;
        if (c < 2) FloatVectorOperations::copy (out[c] + offset, wet.getReadPointer (c), n);
        else       FloatVectorOperations::clear (out[c] + offset, n);
    }
    for (int c = 0; c < 2; ++c)
        raisePeak (outputPeak[(size_t) c], wet.getMagnitude (c, 0, n));
}

void AudioEngine::runPlugin (int n) noexcept
{
    for (int c = 0; c < 2; ++c) wet.clear (c, 0, n);

    const ScopedTryLock callbackLock (active->getCallbackLock());
    if (! callbackLock.isLocked() || active->isSuspended())
        return;

    // avoidReallocating = true: only shrinks the view, the memory was reserved in prepareAttached()
    pluginBuffer.setSize (pluginBuffer.getNumChannels(), n, false, false, true);
    pluginBuffer.clear();

    const int ins = active->getMainBusNumInputChannels();
    if (ins == 1)
    {
        pluginBuffer.copyFrom (0, 0, dry, 0, 0, n);
        if (inLeft != inRight)
        {
            pluginBuffer.addFrom (0, 0, dry, 1, 0, n);
            pluginBuffer.applyGain (0, 0, n, 0.5f);
        }
    }
    else if (ins >= 2)
    {
        for (int c = 0; c < 2; ++c) pluginBuffer.copyFrom (c, 0, dry, c, 0, n);
    }

    playHead.bpm = tempo.load (std::memory_order_relaxed);
    active->processBlock (pluginBuffer, midi);

    const int outs = active->getMainBusNumOutputChannels();
    if (outs >= 1)
        for (int c = 0; c < 2; ++c)
            wet.copyFrom (c, 0, pluginBuffer, jmin (c, outs - 1), 0, n);

    pluginRamp.setTargetValue (fadeOutPlugin.load (std::memory_order_relaxed) ? 0.0f : 1.0f);
    if (pluginRamp.isSmoothing() || pluginRamp.getTargetValue() < 1.0f)
    {
        float* chans[] { wet.getWritePointer (0), wet.getWritePointer (1) };
        for (int i = 0; i < n; ++i)
        {
            const float g = pluginRamp.getNextValue();
            chans[0][i] *= g;
            chans[1][i] *= g;
        }
    }
}

void AudioEngine::gatherMidi() noexcept
{
    midi.clear();
    midiQueue.drain ([this] (const uint8* d, int size)
    {
        if (size == 3 && (d[0] & 0xf0) == 0xb0)
        {
            const int param = ccMap[(size_t) ((d[0] & 0x0f) * 128 + (d[1] & 0x7f))].load (std::memory_order_relaxed);
            if (param >= 0)
            {
                if (active != nullptr && param < active->getParameters().size())
                    active->getParameters().getUnchecked (param)->setValue ((float) d[2] / 127.0f);
                return;     // a mapped controller is consumed by the host
            }
        }
        midi.addEvent (d, size, 0);
    });
}

Optional<AudioPlayHead::PositionInfo> AudioEngine::PlayHead::getPosition() const
{
    PositionInfo info;
    info.setBpm (bpm);
    info.setTimeSignature (TimeSignature { 4, 4 });
    info.setTimeInSamples (samples);
    info.setTimeInSeconds ((double) samples / rate);
    info.setPpqPosition (ppq);
    info.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
    info.setIsPlaying (true);
    return info;
}

//==============================================================================
void AudioEngine::setControllerMapping (int channel0, int cc, int paramIndex) noexcept
{
    if (isPositiveAndBelow (channel0, 16) && isPositiveAndBelow (cc, 128))
        ccMap[(size_t) (channel0 * 128 + cc)] = paramIndex;
}

void AudioEngine::clearMappingsFor (int paramIndex) noexcept
{
    for (auto& m : ccMap) { int expected = paramIndex; m.compare_exchange_strong (expected, -1); }
}

void AudioEngine::clearAllMappings() noexcept   { for (auto& m : ccMap) m = -1; }

int AudioEngine::findControllerFor (int paramIndex) const noexcept
{
    for (int i = 0; i < numControllers; ++i)
        if (ccMap[(size_t) i] == paramIndex) return i;
    return -1;
}

void AudioEngine::handleIncomingMidiMessage (MidiInput*, const MidiMessage& m)
{
    if (m.isController())
    {
        const int target = learnParam.exchange (-1);
        if (target >= 0)
        {
            clearMappingsFor (target);
            setControllerMapping (m.getChannel() - 1, m.getControllerNumber(), target);
        }
    }
    midiQueue.push (m);
}

//==============================================================================
void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int n, const AudioIODeviceCallbackContext&)
{
    process (in, numIn, out, numOut, n);
}

void AudioEngine::audioDeviceAboutToStart (AudioIODevice* device)
{
    pendingRate = device->getCurrentSampleRate();
    pendingBlock = device->getCurrentBufferSizeSamples();
    Logger::writeToLog ("Audio started: " + device->getTypeName() + " / " + device->getName() + ", "
                        + String (pendingRate) + " Hz, " + String (pendingBlock) + " samples, "
                        + String (device->getActiveInputChannels().countNumberOfSetBits()) + " in, "
                        + String (device->getActiveOutputChannels().countNumberOfSetBits()) + " out");

    // VST3 requires setupProcessing() on the message thread. Drivers that restart from another
    // thread get silence for the moment it takes to prepare there.
    if (MessageManager::getInstance()->isThisTheMessageThread())
        prepare (pendingRate, pendingBlock);
    else
    {
        swapActive (nullptr);
        triggerAsyncUpdate();
    }
}

void AudioEngine::handleAsyncUpdate()                   { if (pendingRate > 0) prepare (pendingRate, pendingBlock); }
void AudioEngine::audioDeviceStopped()                  { Logger::writeToLog ("Audio stopped"); }
void AudioEngine::audioDeviceError (const String& e)    { Logger::writeToLog ("Audio device error: " + e); }
