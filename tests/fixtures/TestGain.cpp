// Output = input * gain * 2 (gain defaults to 0.5, so unity). MIDI note-on 127 makes it emit NaN.
#include <juce_audio_utils/juce_audio_utils.h>
using namespace juce;

struct TestGain final : AudioProcessor
{
    TestGain() : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo())
                                                  .withInput ("Sidechain", AudioChannelSet::stereo(), true))
    {
        addParameter (gain = new AudioParameterFloat ({ "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
    }
    const String getName() const override                   { return "Host Test Gain"; }
    void prepareToPlay (double, int) override               {}
    void releaseResources() override                        {}
    void processBlock (AudioBuffer<float>& b, MidiBuffer& midi) override
    {
        for (const auto m : midi) if (m.getMessage().isNoteOn()) poison = m.getMessage().getNoteNumber() == 127;
        for (int c = 0; c < jmin (2, b.getNumChannels()); ++c)
        {
            b.applyGain (c, 0, b.getNumSamples(), *gain * 2.0f);
            if (poison) b.setSample (c, 0, std::numeric_limits<float>::quiet_NaN());
        }
    }
    double getTailLengthSeconds() const override            { return 0; }
    bool acceptsMidi() const override                       { return true; }
    bool producesMidi() const override                      { return false; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const String getProgramName (int) override              { return "Default"; }
    void changeProgramName (int, const String&) override    {}
    void getStateInformation (MemoryBlock& m) override      { MemoryOutputStream (m, false).writeFloat (*gain); }
    void setStateInformation (const void* d, int n) override{ if (n >= 4) *gain = MemoryInputStream (d, (size_t) n, false).readFloat(); }
    bool hasEditor() const override                         { return true; }
    AudioProcessorEditor* createEditor() override
    {
        struct Editor final : AudioProcessorEditor
        {
            explicit Editor (AudioProcessor& p) : AudioProcessorEditor (p) { setResizable (true, true); setSize (420, 240); }
            void paint (Graphics& g) override { g.fillAll (Colours::darkslateblue); g.setColour (Colours::white); g.drawText ("Host Test Gain", getLocalBounds(), Justification::centred); }
        };
        return new Editor (*this);
    }
    AudioParameterFloat* gain;
    bool poison = false;
};
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestGain(); }
