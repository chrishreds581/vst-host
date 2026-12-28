#include "MainComponent.h"
using namespace juce;

template <typename Fn> static auto safely (MainComponent* c, Fn&& fn)
{
    return [ref = Component::SafePointer<MainComponent> (c), fn = std::forward<Fn> (fn)] (auto&&... args) mutable
    {
        if (ref != nullptr) fn (std::forward<decltype (args)> (args)...);
    };
}

MainComponent::MainComponent (const File& openAtStart, bool previousRunCrashed)
{
    LookAndFeel::setDefaultLookAndFeel (&look);
    setLookAndFeel (&look);

    for (auto* c : std::initializer_list<Component*> { &loadButton, &openButton, &pluginMenu, &settingsButton, &saveButton, &openConfigButton,
                                                       &muteButton, &bypassButton, &rescanButton, &libraryMenu, &master, &masterLabel, &pluginName,
                                                       &pluginDetail, &message, &audioStatus, &inputMeter, &outputMeter, &search, &list })
        addAndMakeVisible (c);

    loadButton.setColour (TextButton::buttonColourId, Palette::accent);
    loadButton.setColour (TextButton::textColourOffId, Colour (0xff1b1300));
    loadButton.setTooltip ("Load the plugin selected in the list. With nothing selected, choose a .vst3 file.");
    muteButton.setColour (TextButton::buttonOnColourId, Palette::bad);
    muteButton.setClickingTogglesState (true);
    bypassButton.setClickingTogglesState (true);
    bypassButton.setTooltip ("Send your dry guitar straight to the output");

    pluginName.setFont (FontOptions (24.0f, Font::bold));
    pluginName.setMinimumHorizontalScale (0.6f);
    pluginDetail.setColour (Label::textColourId, Palette::dim);
    message.setMinimumHorizontalScale (0.7f);
    audioStatus.setColour (Label::textColourId, Palette::dim);
    audioStatus.setMinimumHorizontalScale (0.6f);

    master.setRange (-60.0, 6.0, 0.1);
    master.setSkewFactorFromMidPoint (-12.0);
    master.setTextValueSuffix (" dB");
    master.setDoubleClickReturnValue (true, 0.0);
    master.textFromValueFunction = [] (double v) { return v <= -60.0 ? String ("-inf dB") : String (v, 1) + " dB"; };

    search.setTextToShowWhenEmpty ("Search plugins", Palette::dim);
    search.setJustification (Justification::centredLeft);
    search.onTextChange = [this] { rebuildRows(); };
    list.setModel (this);
    list.setRowHeight (40);

    loadButton.onClick = [this] { if (list.getSelectedRow() >= 0) loadSelected(); else chooseFileToLoad(); };
    openButton.onClick = [this] { showPluginWindow (pluginWindow == nullptr); };
    pluginMenu.onClick = [this] { showPluginMenu(); };
    settingsButton.onClick = [this] { showAudioSettings(); };
    saveButton.onClick = [this] { saveConfiguration(); };
    openConfigButton.onClick = [this] { loadConfiguration(); };
    rescanButton.onClick = [this] { if (scanner.isScanning()) scanner.cancel(); else scanner.startScan (false); refreshButtons(); };
    libraryMenu.onClick = [this] { showLibraryMenu(); };
    muteButton.onClick = [this] 
    {
        engine.muted = muteButton.getToggleState();
        if (! engine.muted && message.getText().startsWith ("Output is muted")) say ({});
        refreshStatus();
    };
    bypassButton.onClick = [this] { engine.bypassed = bypassButton.getToggleState(); refreshStatus(); };
    master.onValueChange = [this] { engine.masterGain = Decibels::decibelsToGain ((float) master.getValue(), -60.0f); };

    host.beforeUnload = [this] { parameterWindow.reset(); pluginWindow.reset(); };
    host.addChangeListener (this);
    scanner.addChangeListener (this);
    devices.addChangeListener (this);

    const auto crashedPlugin = PluginHost::takeCrashedLoad();
    auto session = parseXML (AppInfo::sessionFile());
    const bool firstRun = ! Configuration::isValid (session.get());

    if (firstRun)
    {
        engine.muted = true;    // the default device is often a laptop microphone next to its speakers
        devices.open (nullptr);
        say ("Output is muted. Choose your interface in Audio Settings, then switch Mute off.", Palette::warn);
    }
    else
    {
        Configuration::applyLevels (*session, engine);
        devices.open (Configuration::audioDevice (*session));
    }

    setSize (820, 620);
    rebuildRows();
    refreshStatus();
    startTimerHz (30);

    // Plugins are created once the event loop is running: some of them show dialogs while loading.
    MessageManager::callAsync ([ref = SafePointer<MainComponent> (this), openAtStart, crashedPlugin, previousRunCrashed,
                                xml = std::shared_ptr<XmlElement> (std::move (session)), firstRun]
    {
        if (ref == nullptr) return;
        ref->scanner.startScan (false);
        PluginDescription d;
        MemoryBlock state;

        if (openAtStart.exists())
            ref->openFile (openAtStart);
        else if (crashedPlugin.isNotEmpty())
            ref->alert (crashedPlugin + " was not reloaded",
                        "The app closed unexpectedly while loading " + crashedPlugin + ", so it was skipped this time. You can load it again from the list.");
        else if (! firstRun && Configuration::readPlugin (*xml, d, state))
            ref->loadPlugin (d, state, std::make_unique<XmlElement> (*xml));
        else if (previousRunCrashed)
            ref->say ("The last session ended unexpectedly. Details are in the log folder (Library menu).", Palette::warn);
    });
}

MainComponent::~MainComponent()
{
    stopTimer();
    scanner.removeChangeListener (this);
    scanner.cancel();
    saveSession();
    settingsWindow.reset();
    reportWindow.reset();
    host.removeChangeListener (this);
    devices.removeChangeListener (this);
    host.unload();
    if (testProcess != nullptr) testProcess->kill();
    setLookAndFeel (nullptr);
    LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::openFile (const File& chosen)
{
    if (chosen.hasFileExtension (Configuration::fileExtension))
    {
        auto xml = parseXML (chosen);
        if (! Configuration::isValid (xml.get()))
            return alert ("This configuration could not be opened", chosen.getFileName() + " is damaged or is not a " + AppInfo::name + " configuration.");
        applyConfiguration (std::move (xml), true);
        return;
    }

    const auto file = PluginBinaryInfo::resolveBundle (chosen);
    say ("Checking " + file.getFileNameWithoutExtension() + "...");
    // Scanning waits for a child process, so keep it off the message thread.
    Thread::launch ([ref = SafePointer<MainComponent> (this), file]
    {
        const auto entry = PluginScanner().examine (file, [] { return false; });
        MessageManager::callAsync ([ref, entry]
        {
            if (ref == nullptr) return;
            ref->scanner.addResult (entry);
            if (entry.status == ScanEntry::Status::ok) ref->loadPlugin (entry.plugins.front());
            else { ref->say ({}); ref->alert (entry.displayName() + " could not be loaded", entry.message); }
        });
    });
}

void MainComponent::loadSelected()
{
    const int r = list.getSelectedRow();
    if (! isPositiveAndBelow (r, (int) rows.size())) return;
    const auto& row = rows[(size_t) r];
    if (row.entry.status == ScanEntry::Status::ok) loadPlugin (row.plugin);
    else openFile (row.entry.file);     // check it again: the plugin may have been updated or repaired
}

void MainComponent::chooseFileToLoad()
{
    const auto folders = PluginScanner::defaultFolders();
    auto start = folders.getNumPaths() > 0 ? folders[0] : File();
    for (int i = 0; i < folders.getNumPaths(); ++i) if (folders[i].isDirectory()) { start = folders[i]; break; }
    chooser = std::make_unique<FileChooser> ("Choose a VST3 plugin", start, "*.vst3");
    int dialogFlags = FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles;
   #if JUCE_LINUX
    dialogFlags |= FileBrowserComponent::canSelectDirectories;
   #endif
    chooser->launchAsync (dialogFlags, safely (this, [this] (const FileChooser& c) { if (c.getResult().exists()) openFile (c.getResult()); }));
}

void MainComponent::loadPlugin (const PluginDescription& d, const MemoryBlock& state, std::unique_ptr<XmlElement> config)
{
    say ("Loading " + d.name + "...");
    std::shared_ptr<XmlElement> cfg (std::move (config));
    host.load (d, state, safely (this, [this, d, cfg] (const String& error)
    {
        if (error.isNotEmpty())
        {
            say (d.name + " did not load", Palette::bad);
            return alert (d.name + " did not load", error);
        }
        if (cfg != nullptr) Configuration::applyControllerMap (*cfg, engine);
        const auto note = PluginBinaryInfo::knownRequirementNote (d.name);
        if (note.isNotEmpty())  say (note, Palette::warn);
        else if (engine.muted)  say ("Output is muted. Switch Mute off to play.", Palette::warn);
        else                    say ({});
        showPluginWindow (true);
        saveSession();
    }));
}

void MainComponent::unloadPlugin()  { host.unload(); say ({}); saveSession(); }

void MainComponent::showPluginWindow (bool show)
{
    pluginWindow.reset();
    if (show && host.getPlugin() != nullptr)
        pluginWindow = std::make_unique<PluginWindow> (*host.getPlugin(), [this]
        {
            MessageManager::callAsync (safely (this, [this] { showPluginWindow (false); }));
        });
    refreshButtons();
}

//==============================================================================
static std::unique_ptr<ToolWindow> makeWindow (const String& title, Component* content, std::unique_ptr<ToolWindow>& slot)
{
    auto w = std::make_unique<ToolWindow> (title, [&slot] { MessageManager::callAsync ([&slot] { slot.reset(); }); });
    w->setContentOwned (content, true);
    w->setResizable (true, false);
    w->centreWithSize (w->getWidth(), w->getHeight());
    w->setVisible (true);
    return w;
}

void MainComponent::showAudioSettings()
{
    if (settingsWindow != nullptr) return settingsWindow->toFront (true);
    settingsWindow = makeWindow ("Audio Settings", new AudioSettingsPanel (devices, engine), settingsWindow);
}

void MainComponent::showParameters()
{
    if (parameterWindow != nullptr) return parameterWindow->toFront (true);
    parameterWindow = makeWindow (host.getPlugin()->getName() + " parameters", new ParameterPanel (*host.getPlugin(), engine), parameterWindow);
}

void MainComponent::showPluginMenu()
{
    auto* p = host.getPlugin();
    if (p == nullptr) return;

    PopupMenu programs;
    for (int i = 0; i < jmin (512, p->getNumPrograms()); ++i)
        programs.addItem (p->getProgramName (i).isNotEmpty() ? p->getProgramName (i) : "Program " + String (i + 1), true, i == p->getCurrentProgram(),
                          safely (this, [this, i] { if (auto* q = host.getPlugin()) q->setCurrentProgram (i); }));

    auto pickPreset = [this] (bool saving)
    {
        chooser = std::make_unique<FileChooser> (saving ? "Save plugin preset" : "Load plugin preset",
                                                 File::getSpecialLocation (File::userDocumentsDirectory), "*.vstpreset");
        const int dialogFlags = saving ? FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting
                                 : FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles;
        chooser->launchAsync (dialogFlags, safely (this, [this, saving] (const FileChooser& c)
        {
            auto f = c.getResult();
            if (f == File()) return;
            if (saving) f = f.withFileExtension ("vstpreset");
            if (saving ? host.savePreset (f) : host.loadPreset (f)) say ((saving ? "Saved " : "Loaded ") + f.getFileName(), Palette::good);
            else alert (saving ? "The preset could not be saved" : "The preset could not be loaded",
                        saving ? "Check that you can write to this folder." : f.getFileName() + " does not belong to " + host.getDescription().name + ", or it is damaged.");
        }));
    };

    PopupMenu m;
    m.addItem ("Parameters and MIDI control", safely (this, [this] { showParameters(); }));
    m.addItem ("Plugin information", safely (this, [this] { showInfo(); }));
    m.addSeparator();
    m.addSubMenu ("Programs", programs, programs.getNumItems() > 1);
    m.addItem ("Load preset file (.vstpreset)", [pickPreset] { pickPreset (false); });
    m.addItem ("Save preset file (.vstpreset)", [pickPreset] { pickPreset (true); });
    m.addSeparator();
    m.addItem ("Unload plugin", safely (this, [this] { unloadPlugin(); }));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (pluginMenu));
}

void MainComponent::showLibraryMenu()
{
    const bool haveSelection = isPositiveAndBelow (list.getSelectedRow(), (int) rows.size());
    PopupMenu m;
    m.addItem ("Load plugin from file", safely (this, [this] { chooseFileToLoad(); }));
    m.addItem ("Plugin folders", safely (this, [this] { showFolders(); }));
    m.addItem ("Rescan everything from scratch", ! scanner.isScanning(), false, safely (this, [this] { scanner.startScan (true); }));
    m.addSeparator();
    m.addItem ("Test selected plugin", haveSelection && testProcess == nullptr, false, safely (this, [this] { runCompatibilityTest(); }));
    m.addItem ("Show selected plugin on disk", haveSelection, false, safely (this, [this]
    {
        if (const int r = list.getSelectedRow(); isPositiveAndBelow (r, (int) rows.size())) rows[(size_t) r].entry.file.revealToUser();
    }));
    m.addSeparator();
    m.addItem ("Open log folder", [] { AppInfo::logFolder().revealToUser(); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (libraryMenu));
}

void MainComponent::showFolders()
{
    PopupMenu m;
    const auto standard = PluginScanner::defaultFolders();
    m.addSectionHeader ("Always searched");
    for (int i = 0; i < standard.getNumPaths(); ++i) m.addItem (standard[i].getFullPathName(), false, false, [] {});
    const auto extra = scanner.getExtraFolders();
    if (! extra.isEmpty()) m.addSectionHeader ("Your folders (click to remove)");
    for (const auto& f : extra)
        m.addItem (f, safely (this, [this, f] { auto e = scanner.getExtraFolders(); e.removeString (f); scanner.setExtraFolders (e); }));
    m.addSeparator();
    m.addItem ("Add a folder", safely (this, [this]
    {
        chooser = std::make_unique<FileChooser> ("Choose a folder that contains VST3 plugins");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, safely (this, [this] (const FileChooser& c)
        {
            if (! c.getResult().isDirectory()) return;
            auto e = scanner.getExtraFolders();
            e.addIfNotAlreadyThere (c.getResult().getFullPathName());
            scanner.setExtraFolders (e);
            scanner.startScan (false);
        }));
    }));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (libraryMenu));
}

void MainComponent::showInfo()
{
    auto* p = host.getPlugin();
    if (p == nullptr) return;
    const auto d = host.getDescription();
    String s;
    s << "Version " << d.version << " by " << d.manufacturerName << "\nCategory: " << d.category
      << "\nChannels: " << p->getTotalNumInputChannels() << " in, " << p->getTotalNumOutputChannels() << " out"
      << "\nPlugin latency: " << p->getLatencySamples() << " samples\nParameters: " << p->getParameters().size()
      << "\nBinary: " << PluginBinaryInfo::read (File (d.fileOrIdentifier)).describe() << "\n\n" << d.fileOrIdentifier;
    alert (d.name, s);
}

void MainComponent::runCompatibilityTest()
{
    const int r = list.getSelectedRow();
    if (! isPositiveAndBelow (r, (int) rows.size())) return;
    testReport = File::createTempFile (".txt");
    testProcess = std::make_unique<ChildProcess>();
    if (testProcess->start (StringArray { File::getSpecialLocation (File::currentExecutableFile).getFullPathName(), SelfTest::flag,
                                          rows[(size_t) r].entry.file.getFullPathName(), testReport.getFullPathName() }, 0))
        say ("Testing " + rows[(size_t) r].entry.displayName() + ". Its window will open briefly.");
    else
        testProcess.reset();
}

//==============================================================================
void MainComponent::saveConfiguration()
{
    const auto folder = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (AppInfo::name);
    folder.createDirectory();
    chooser = std::make_unique<FileChooser> ("Save configuration", folder.getChildFile (host.getDescription().name + Configuration::fileExtension),
                                             "*" + String (Configuration::fileExtension));
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          safely (this, [this] (const FileChooser& c)
    {
        if (c.getResult() == File()) return;
        const auto f = c.getResult().withFileExtension (Configuration::fileExtension);
        if (Configuration::capture (engine, host, devices)->writeTo (f)) say ("Saved " + f.getFileName(), Palette::good);
        else alert ("The configuration could not be saved", "Check that you can write to " + f.getParentDirectory().getFullPathName() + ".");
    }));
}

void MainComponent::loadConfiguration()
{
    chooser = std::make_unique<FileChooser> ("Load configuration", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (AppInfo::name),
                                             "*" + String (Configuration::fileExtension));
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          safely (this, [this] (const FileChooser& c) { if (c.getResult().existsAsFile()) openFile (c.getResult()); }));
}

void MainComponent::applyConfiguration (std::unique_ptr<XmlElement> xml, bool includeDevice)
{
    Configuration::applyLevels (*xml, engine);
    if (includeDevice)
        if (auto* saved = Configuration::audioDevice (*xml))
            devices.openSaved (*saved);
    refreshStatus();

    PluginDescription d;
    MemoryBlock state;
    if (Configuration::readPlugin (*xml, d, state)) loadPlugin (d, state, std::move (xml));
    else unloadPlugin();
}

void MainComponent::saveSession()
{
    if (! Configuration::capture (engine, host, devices)->writeTo (AppInfo::sessionFile()))
        Logger::writeToLog ("Could not save the session");
}

//==============================================================================
void MainComponent::rebuildRows()
{
    const auto selected = isPositiveAndBelow (list.getSelectedRow(), (int) rows.size()) ? rows[(size_t) list.getSelectedRow()].entry.file : File();
    rows.clear();
    const auto filter = search.getText().trim();
    auto matches = [&] (const String& a, const String& b) { return filter.isEmpty() || a.containsIgnoreCase (filter) || b.containsIgnoreCase (filter); };

    for (const auto& e : scanner.getResults())
    {
        for (const auto& p : e.plugins)
            if (matches (p.name, p.manufacturerName)) rows.push_back ({ e, p });
        if (e.plugins.empty() && matches (e.displayName(), {})) rows.push_back ({ e, {} });
    }
    list.updateContent();
    list.deselectAllRows();
    if (selected != File())
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].entry.file == selected) { list.selectRow ((int) i); break; }
    list.repaint();
    repaint();
    refreshButtons();
}

void MainComponent::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (! isPositiveAndBelow (row, (int) rows.size())) return;
    const auto& r = rows[(size_t) row];
    const bool ok = r.entry.status == ScanEntry::Status::ok;
    const bool loaded = host.getPlugin() != nullptr && ok && r.plugin.isDuplicateOf (host.getDescription());

    if (selected) { g.setColour (Palette::raised); g.fillRect (0, 0, w, h); }
    if (loaded)   { g.setColour (Palette::accent); g.fillRect (0, 0, 3, h); }

    auto area = Rectangle<int> (0, 0, w, h).reduced (14, 0);
    auto right = area.removeFromRight (jmin (w / 2, 320));
    g.setFont (FontOptions (15.0f));
    g.setColour (ok ? Palette::text : Palette::dim);
    g.drawFittedText (ok ? r.plugin.name : r.entry.displayName(), area, Justification::centredLeft, 1);

    g.setFont (FontOptions (13.0f));
    if (ok)
    {
        g.setColour (Palette::dim);
        g.drawFittedText (r.plugin.manufacturerName + "   " + r.plugin.version, right, Justification::centredRight, 1);
    }
    else
    {
        g.setColour (Palette::bad);
        g.drawFittedText (r.entry.message, right, Justification::centredRight, 2, 0.8f);
    }
}

String MainComponent::getTooltipForRow (int row)
{
    if (! isPositiveAndBelow (row, (int) rows.size())) return {};
    const auto& e = rows[(size_t) row].entry;
    return e.message + "\n" + e.file.getFullPathName();
}

//==============================================================================
void MainComponent::changeListenerCallback (ChangeBroadcaster* source)
{
    if (source == &scanner) rebuildRows();
    if (source == &host) list.repaint();
    if (source == &devices)
    {
        // Keep the guitar on a channel that exists when an interface with fewer inputs takes over.
        const int channels = devices.getActiveInputNames().size();
        if (! devices.isLost() && channels > 0 && jmax (engine.getInputLeft(), engine.getInputRight()) >= channels) engine.setInputRouting (0, 0);
        if (devices.isLost()) say (devices.getWantedName() + " is disconnected. Output is silent until it returns or you choose another interface.", Palette::bad);
        else if (message.getText().contains ("is disconnected")) say (devices.getWantedName() + " is back.", Palette::good);
    }
    refreshStatus();
}

void MainComponent::timerCallback()
{
    inputMeter.update (engine.inputPeak);
    outputMeter.update (engine.outputPeak);
    if (++ticks % 15 == 0) refreshStatus();

    if (testProcess != nullptr && ! testProcess->isRunning())
    {
        testProcess.reset();
        auto text = testReport.loadFileAsString();
        if (text.isEmpty()) text = "The plugin crashed during the test, so there is no report. This session was not affected.";
        testReport.deleteFile();
        Logger::writeToLog (text);
        say ({});
        auto* view = new TextEditor();
        view->setMultiLine (true);
        view->setReadOnly (true);
        view->setFont (FontOptions (Font::getDefaultMonospacedFontName(), 13.0f, Font::plain));
        view->setText (text);
        view->setSize (780, 460);
        reportWindow = makeWindow ("Compatibility test", view, reportWindow);
    }
}

void MainComponent::refreshButtons()
{
    const bool loaded = host.getPlugin() != nullptr, busy = host.isLoading();
    loadButton.setEnabled (! busy);
    loadButton.setButtonText (busy ? "LOADING..." : "LOAD VST3");
    openButton.setEnabled (loaded && ! busy);
    openButton.setButtonText (pluginWindow != nullptr ? "Close Plugin Interface" : "Open Plugin Interface");
    pluginMenu.setEnabled (loaded && ! busy);
    rescanButton.setButtonText (scanner.isScanning() ? "Stop scan" : "Rescan");
}

void MainComponent::refreshStatus()
{
    refreshButtons();
    muteButton.setToggleState (engine.muted, dontSendNotification);
    muteButton.setButtonText (engine.muted ? "Muted" : "Mute");
    bypassButton.setToggleState (engine.bypassed, dontSendNotification);
    bypassButton.setButtonText (engine.bypassed ? "Bypassed" : "Bypass");
    if (! master.isMouseButtonDown()) master.setValue (Decibels::gainToDecibels (engine.masterGain.load(), -60.0f), dontSendNotification);

    if (auto* p = host.getPlugin())
    {
        const auto d = host.getDescription();
        pluginName.setText (d.name, dontSendNotification);
        pluginDetail.setText (d.manufacturerName + "   " + d.version + "   " + String (p->getMainBusNumInputChannels()) + " in / "
                              + String (p->getMainBusNumOutputChannels()) + " out", dontSendNotification);
    }
    else
    {
        pluginName.setText ("No plugin loaded", dontSendNotification);
        pluginDetail.setText (scanner.isScanning() ? "Scanning " + scanner.getCurrentName() + " (" + String (roundToInt (100 * scanner.getProgress())) + "%)"
                                                   : "Select a plugin below and press LOAD VST3", dontSendNotification);
    }

    auto& m = devices.getManager();
    if (auto* d = m.getCurrentAudioDevice(); d != nullptr && ! devices.isLost())
    {
        String s;
        s << d->getName() << "   " << String (d->getCurrentSampleRate() / 1000.0, 1) << " kHz   " << d->getCurrentBufferSizeSamples() << " samples   "
          << String (devices.getRoundTripMs(), 1) << " ms   CPU " << roundToInt (100.0 * m.getCpuUsage()) << "%";
        if (m.getXRunCount() > 0) s << "   dropouts " << m.getXRunCount();
        if (engine.invalidSampleBlocks > 0) s << "   invalid plugin output blocked";
        audioStatus.setText (s, dontSendNotification);
    }
    else
        audioStatus.setText ("No audio interface is running", dontSendNotification);
}

void MainComponent::say (const String& text, Colour c)
{
    message.setColour (Label::textColourId, c);
    message.setText (text, dontSendNotification);
}

void MainComponent::alert (const String& title, const String& text)
{
    AlertWindow::showAsync (MessageBoxOptions().withTitle (title).withMessage (text).withButton ("OK").withAssociatedComponent (this), nullptr);
}

//==============================================================================
void MainComponent::paint (Graphics& g)
{
    g.fillAll (Palette::background);
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (pluginArea.toFloat(), 6.0f);
    g.fillRoundedRectangle (mixArea.toFloat(), 6.0f);
}

void MainComponent::resized()
{
    auto r = getLocalBounds().reduced (14);
    const int gap = 8;
    auto place = [&] (Rectangle<int>& row, Component& c, int width) { c.setBounds (row.removeFromLeft (width)); row.removeFromLeft (gap); };

    auto top = r.removeFromTop (34);
    openConfigButton.setBounds (top.removeFromRight (150)); top.removeFromRight (gap);
    saveButton.setBounds (top.removeFromRight (150));       top.removeFromRight (gap);
    settingsButton.setBounds (top.removeFromRight (124));   top.removeFromRight (gap);
    place (top, loadButton, jmin (150, top.getWidth()));
    r.removeFromTop (12);

    pluginArea = r.removeFromTop (78);
    {
        auto a = pluginArea.reduced (14, 12);
        auto buttons = a.removeFromRight (280).withSizeKeepingCentre (280, 34);
        pluginMenu.setBounds (buttons.removeFromRight (90)); buttons.removeFromRight (gap);
        openButton.setBounds (buttons);
        a.removeFromRight (gap);
        pluginName.setBounds (a.removeFromTop (30));
        pluginDetail.setBounds (a);
    }
    r.removeFromTop (10);

    mixArea = r.removeFromTop (104);
    {
        auto a = mixArea.reduced (14, 10);
        auto meters = a.removeFromTop (42);
        inputMeter.setBounds (meters.removeFromLeft ((meters.getWidth() - 20) / 2));
        meters.removeFromLeft (20);
        outputMeter.setBounds (meters);
        a.removeFromTop (10);
        bypassButton.setBounds (a.removeFromRight (100)); a.removeFromRight (gap);
        muteButton.setBounds (a.removeFromRight (100));   a.removeFromRight (gap);
        masterLabel.setBounds (a.removeFromLeft (110));
        master.setBounds (a);
    }
    r.removeFromTop (6);
    message.setBounds (r.removeFromTop (26));
    r.removeFromTop (4);

    auto tools = r.removeFromTop (30);
    libraryMenu.setBounds (tools.removeFromRight (100)); tools.removeFromRight (gap);
    rescanButton.setBounds (tools.removeFromRight (100)); tools.removeFromRight (gap);
    search.setBounds (tools);
    r.removeFromTop (gap);
    audioStatus.setBounds (r.removeFromBottom (24));
    r.removeFromBottom (4);
    list.setBounds (r);
}
