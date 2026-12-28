#pragma once
#include "../host/Configuration.h"
#include "../host/PluginScanner.h"
#include "../host/SelfTest.h"
#include "LevelMeter.h"
#include "Windows.h"

class MainComponent final : public juce::Component,
                            private juce::ListBoxModel,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    /** openAtStart may be a .vst3 or a .vsthost file, or empty to restore the last session. */
    MainComponent (const juce::File& openAtStart, bool previousRunCrashed);
    ~MainComponent() override;

    void openFile (const juce::File&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    //== plugin list ==
    int getNumRows() override                       { return (int) rows.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { list.selectRow (row); loadSelected(); }
    void returnKeyPressed (int) override            { loadSelected(); }
    void selectedRowsChanged (int) override         { refreshButtons(); }
    juce::String getTooltipForRow (int) override;
    void rebuildRows();

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    //== actions ==
    void loadSelected();
    void chooseFileToLoad();
    void loadPlugin (const juce::PluginDescription&, const juce::MemoryBlock& = {}, std::unique_ptr<juce::XmlElement> config = {});
    void unloadPlugin();
    void showPluginWindow (bool);
    void showAudioSettings();
    void showParameters();
    void showPluginMenu();
    void showLibraryMenu();
    void showFolders();
    void showInfo();
    void runCompatibilityTest();
    void saveConfiguration();
    void loadConfiguration();
    void applyConfiguration (std::unique_ptr<juce::XmlElement>, bool includeDevice);
    void saveSession();

    void refreshButtons();
    void refreshStatus();
    void say (const juce::String&, juce::Colour = Palette::dim);
    void alert (const juce::String& title, const juce::String& message);

    struct Row { ScanEntry entry; juce::PluginDescription plugin; };

    Look look;
    AudioEngine engine;
    DeviceController devices { engine };
    PluginHost host { engine };
    PluginScanner scanner;

    juce::TextButton loadButton { "LOAD VST3" }, openButton { "Open Plugin Interface" }, pluginMenu { "Plugin..." },
                     settingsButton { "Audio Settings" }, saveButton { "Save Configuration" }, openConfigButton { "Load Configuration" },
                     muteButton { "Mute" }, bypassButton { "Bypass" }, rescanButton { "Rescan" }, libraryMenu { "Library..." };
    juce::Slider master { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label masterLabel { {}, "Master volume" }, pluginName, pluginDetail, message, audioStatus;
    LevelMeter inputMeter { "Input" }, outputMeter { "Output" };
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<Row> rows;
    juce::Rectangle<int> pluginArea, mixArea;

    std::unique_ptr<PluginWindow> pluginWindow;
    std::unique_ptr<ToolWindow> settingsWindow, parameterWindow, reportWindow;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ChildProcess> testProcess;
    juce::File testReport;
    juce::TooltipWindow tooltips { this };
    int ticks = 0;
};
