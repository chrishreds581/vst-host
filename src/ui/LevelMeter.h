#pragma once
#include "Look.h"
#include "../engine/AudioEngine.h"

/** Two-channel peak meter, -60 to 0 dBFS, with a clip light. Click to clear. Repaints only on change. */
class LevelMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LevelMeter (juce::String n) : name (std::move (n)) {}

    void update (std::array<std::atomic<float>, 2>& peaks)
    {
        for (size_t c = 0; c < 2; ++c)
        {
            const float peak = AudioEngine::readPeak (peaks[c]);
            const float db = juce::Decibels::gainToDecibels (peak, -60.0f);
            const float next = juce::jmax (db, level[c] - 1.6f);
            const bool nowClipped = clipped || peak >= 1.0f;
            if (std::abs (next - level[c]) > 0.05f || nowClipped != clipped) repaint();
            level[c] = juce::jmax (-60.0f, next);
            clipped = nowClipped;
        }
    }

    void mouseDown (const juce::MouseEvent&) override { clipped = false; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (18);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (Palette::dim);
        g.drawText (name, top, juce::Justification::centredLeft);
        const float db = juce::jmax (level[0], level[1]);
        g.setColour (clipped ? Palette::bad : Palette::dim);
        g.drawText (clipped ? "CLIP" : db <= -59.9f ? juce::String ("-inf") : juce::String (db, 1) + " dB", top, juce::Justification::centredRight);

        r.removeFromTop (2);
        const int h = (r.getHeight() - 3) / 2;
        for (size_t c = 0; c < 2; ++c)
        {
            auto bar = r.removeFromTop (h).toFloat();
            r.removeFromTop (3);
            g.setColour (Palette::raised);
            g.fillRect (bar);
            const float end = juce::jmap (level[c], -60.0f, 0.0f, 0.0f, 1.0f);
            auto fill = [&] (float from, float to, juce::Colour col)
            {
                if (end <= from) return;
                g.setColour (col);
                g.fillRect (bar.withX (bar.getX() + bar.getWidth() * from).withWidth (bar.getWidth() * (juce::jmin (end, to) - from)));
            };
            fill (0.0f, 0.8f, Palette::good);       // up to -12 dB
            fill (0.8f, 0.95f, Palette::warn);      // up to -3 dB
            fill (0.95f, 1.0f, Palette::bad);
        }
    }

private:
    juce::String name;
    std::array<float, 2> level { -60.0f, -60.0f };
    bool clipped = false;
};
