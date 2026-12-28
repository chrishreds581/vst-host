#pragma once
#include "../Common.h"

namespace Palette
{
    const juce::Colour background { 0xff16181c }, panel { 0xff1f2228 }, raised { 0xff2c3038 }, line { 0xff383d47 },
                       text { 0xffe8e9ec }, dim { 0xff9aa1ad }, accent { 0xffe8a33d }, good { 0xff5cc98a },
                       warn { 0xfff0c14b }, bad { 0xffef6461 };
}

class Look final : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        using namespace juce;
        setColourScheme ({ Palette::background, Palette::raised, Palette::panel, Palette::line, Palette::text,
                           Palette::raised, Colour (0xff1b1300), Palette::accent, Palette::text });
        setColour (TextButton::buttonColourId, Palette::raised);
        setColour (TextButton::textColourOffId, Palette::text);
        setColour (TextButton::textColourOnId, Colour (0xff1b1300));
        setColour (TextButton::buttonOnColourId, Palette::accent);
        setColour (ListBox::backgroundColourId, Palette::panel);
        setColour (Slider::thumbColourId, Palette::accent);
        setColour (Slider::trackColourId, Palette::accent.withAlpha (0.55f));
        setColour (Slider::backgroundColourId, Palette::raised);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (ResizableWindow::backgroundColourId, Palette::background);
        setColour (TooltipWindow::backgroundColourId, Palette::raised);
        setColour (TooltipWindow::textColourId, Palette::text);
        setColour (TooltipWindow::outlineColourId, Palette::line);
        setColour (Label::textColourId, Palette::text);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::Font (juce::FontOptions (14.0f)); }
};
