#pragma once
#include "Look.h"
#include "../engine/DeviceController.h"
#include "../host/PluginHost.h"

/** A native window that calls back when it is closed. */
class ToolWindow : public juce::DocumentWindow
{
public:
    ToolWindow (const juce::String& title, std::function<void()> onCloseIn);
    void closeButtonPressed() override { if (onClose) onClose(); }
    std::function<void()> onClose;
};

/** Holds the plugin's own, original interface. */
class PluginWindow final : public ToolWindow
{
public:
    PluginWindow (juce::AudioPluginInstance&, std::function<void()> onClose);
    ~PluginWindow() override;
    void moved() override                   { ToolWindow::moved(); if (isVisible()) lastPosition = getPosition(); }
    static inline juce::Point<int> lastPosition { -1, -1 };
};

class AudioSettingsPanel final : public juce::Component, private juce::ChangeListener
{
public:
    AudioSettingsPanel (DeviceController&, AudioEngine&);
    ~AudioSettingsPanel() override;
    void resized() override;
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    DeviceController& devices;
    AudioEngine& engine;
    juce::Viewport viewport;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label inputLabel { {}, "Guitar input" }, outputLabel { {}, "Output" }, tempoLabel { {}, "Tempo for synced effects" };
    juce::ComboBox input, output;
    juce::Slider tempo { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    std::vector<std::pair<int, int>> routes;
};

/** Every parameter the plugin publishes, with MIDI controller assignment. */
class ParameterPanel final : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    ParameterPanel (juce::AudioPluginInstance&, AudioEngine&);
    void resized() override;
private:
    struct Row;
    int getNumRows() override { return (int) visible.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int, bool, juce::Component*) override;
    void timerCallback() override;
    void filter();
    juce::AudioPluginInstance& plugin;
    AudioEngine& engine;
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<int> visible;
};
