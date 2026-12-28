#include "Windows.h"
using namespace juce;

ToolWindow::ToolWindow (const String& title, std::function<void()> f)
    : DocumentWindow (title, Palette::background, DocumentWindow::closeButton | DocumentWindow::minimiseButton), onClose (std::move (f))
{
    setUsingNativeTitleBar (true);
}

//==============================================================================
PluginWindow::PluginWindow (AudioPluginInstance& plugin, std::function<void()> f)
    : ToolWindow (plugin.getName(), std::move (f))
{
    Component* content = nullptr;
    bool canResize = true;

    if (plugin.hasEditor())
        if (auto* editor = plugin.createEditorAndMakeActive())
        {
            content = editor;
            canResize = editor->isResizable();
        }

    if (content == nullptr)     // a plugin without an interface still gets its parameters shown
    {
        content = new GenericAudioProcessorEditor (plugin);
        content->setSize (jmax (480, content->getWidth()), jlimit (200, 600, content->getHeight()));
    }

    setResizable (canResize, false);
    setContentOwned (content, true);    // the window follows whatever size the plugin asks for

    if (lastPosition.x >= 0 && Desktop::getInstance().getDisplays().getDisplayForPoint (lastPosition.toFloat()) != nullptr)
        setTopLeftPosition (lastPosition);
    else
        centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

PluginWindow::~PluginWindow()   { clearContentComponent(); }    // the editor goes before the native window

//==============================================================================
AudioSettingsPanel::AudioSettingsPanel (DeviceController& d, AudioEngine& e)
    : devices (d), engine (e), selector (d.getManager(), 0, 64, 0, 64, true, false, false, false)
{
    viewport.setViewedComponent (&selector, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    for (auto* c : std::initializer_list<Component*> { &inputLabel, &outputLabel, &tempoLabel, &input, &output, &tempo }) addAndMakeVisible (c);
    for (auto* l : { &inputLabel, &outputLabel, &tempoLabel }) l->setJustificationType (Justification::centredRight);

    input.onChange = [this]
    {
        if (const int i = input.getSelectedItemIndex(); isPositiveAndBelow (i, (int) routes.size()))
            engine.setInputRouting (routes[(size_t) i].first, routes[(size_t) i].second);
    };
    output.addItemList ({ "Stereo", "Mono (sum of left and right)" }, 1);
    output.onChange = [this] { engine.outputMono = output.getSelectedItemIndex() == 1; };
    tempo.setRange (30, 300, 0.1);
    tempo.setTextValueSuffix (" BPM");
    tempo.onValueChange = [this] { engine.tempo = tempo.getValue(); };

    devices.userIsEditing = true;
    devices.addChangeListener (this);
    refresh();
    setSize (560, 640);
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    devices.removeChangeListener (this);
    devices.userIsEditing = false;
}

void AudioSettingsPanel::refresh()
{
    const auto names = devices.getActiveInputNames();
    routes.clear();
    input.clear (dontSendNotification);
    for (int i = 0; i < names.size(); ++i)
    {
        routes.push_back ({ i, i });
        input.addItem (names[i] + " (mono)", (int) routes.size());
    }
    for (int i = 0; i + 1 < names.size(); i += 2)
    {
        routes.push_back ({ i, i + 1 });
        input.addItem (names[i] + " + " + names[i + 1] + " (stereo)", (int) routes.size());
    }

    int current = -1;
    for (size_t i = 0; i < routes.size(); ++i)
        if (routes[i] == std::pair (engine.getInputLeft(), engine.getInputRight())) current = (int) i;
    input.setTextWhenNothingSelected (names.isEmpty() ? "No input channel is enabled" : "Choose an input");
    // A channel that no longer exists would mean silent input, so fall back to the first one.
    input.setSelectedItemIndex (current, dontSendNotification);
    if (current < 0 && ! routes.empty()) input.setSelectedItemIndex (0, sendNotificationSync);
    output.setSelectedItemIndex (engine.outputMono ? 1 : 0, dontSendNotification);
    tempo.setValue (engine.tempo, dontSendNotification);
}

void AudioSettingsPanel::resized()
{
    auto r = getLocalBounds().reduced (14);
    auto bottom = r.removeFromBottom (108);
    viewport.setBounds (r);
    selector.setSize (r.getWidth() - viewport.getScrollBarThickness(), selector.getHeight());
    const int labelWidth = roundToInt (r.getWidth() * 0.35);
    auto row = [&] (Label& l, Component& c)
    {
        auto line = bottom.removeFromTop (36).withTrimmedTop (8);
        l.setBounds (line.removeFromLeft (labelWidth));
        c.setBounds (line.withTrimmedRight (20));
    };
    row (inputLabel, input);
    row (outputLabel, output);
    row (tempoLabel, tempo);
}

//==============================================================================
struct ParameterPanel::Row final : Component
{
    explicit Row (ParameterPanel& p) : owner (p)
    {
        addAndMakeVisible (name);
        addAndMakeVisible (slider);
        addAndMakeVisible (value);
        addAndMakeVisible (midi);
        name.setMinimumHorizontalScale (0.7f);
        value.setJustificationType (Justification::centredLeft);
        value.setColour (Label::textColourId, Palette::dim);
        slider.setRange (0, 1);
        slider.onDragStart = [this] { if (auto* target = param()) target->beginChangeGesture(); };
        slider.onDragEnd = [this] { if (auto* target = param()) target->endChangeGesture(); };
        slider.onValueChange = [this] { if (auto* target = param()) { target->setValueNotifyingHost ((float) slider.getValue()); shown = -1; update(); } };
        midi.onClick = [this]
        {
            auto& e = owner.engine;
            if (e.learnParam == index)                     e.learnParam = -1;
            else if (e.findControllerFor (index) >= 0)     e.clearMappingsFor (index);
            else                                           e.learnParam = index;
            update();
        };
    }

    AudioProcessorParameter* param() const
    {
        return isPositiveAndBelow (index, owner.plugin.getParameters().size()) ? owner.plugin.getParameters()[index] : nullptr;
    }

    void show (int i)   { index = i; shown = -1; if (auto* p = param()) name.setText (p->getName (64), dontSendNotification); update(); }

    void update()
    {
        auto* p = param();
        if (p == nullptr) return;
        if (const float v = p->getValue(); ! approximatelyEqual (v, shown))
        {
            shown = v;
            if (! slider.isMouseButtonDown()) slider.setValue (v, dontSendNotification);
            value.setText (p->getText (v, 32) + " " + p->getLabel(), dontSendNotification);
        }
        const int cc = owner.engine.findControllerFor (index);
        const bool learning = owner.engine.learnParam == index;
        midi.setButtonText (learning ? "Move a control" : cc >= 0 ? "CC " + String (cc % 128) + " ch " + String (cc / 128 + 1) : String ("Assign MIDI"));
        midi.setTooltip (cc >= 0 ? "Click to remove this MIDI assignment" : "Click, then move a knob or pedal on your MIDI controller");
        midi.setToggleState (learning || cc >= 0, dontSendNotification);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 4);
        name.setBounds (r.removeFromLeft (roundToInt (getWidth() * 0.3)));
        midi.setBounds (r.removeFromRight (112));
        value.setBounds (r.removeFromRight (110));
        slider.setBounds (r);
    }

    ParameterPanel& owner;
    int index = -1;
    float shown = -1;
    Label name, value;
    Slider slider { Slider::LinearHorizontal, Slider::NoTextBox };
    TextButton midi;
};

ParameterPanel::ParameterPanel (AudioPluginInstance& p, AudioEngine& e) : plugin (p), engine (e)
{
    search.setTextToShowWhenEmpty ("Search parameters", Palette::dim);
    search.setJustification (Justification::centredLeft);
    search.onTextChange = [this] { filter(); };
    addAndMakeVisible (search);
    list.setModel (this);
    list.setRowHeight (34);
    addAndMakeVisible (list);
    filter();
    setSize (720, 520);
    startTimerHz (10);
}

void ParameterPanel::filter()
{
    visible.clear();
    const auto& params = plugin.getParameters();
    for (int i = 0; i < params.size(); ++i)
    {
        const auto name = params[i]->getName (64);
        if (name.startsWith ("MIDI CC ")) continue;     // JUCE-built plugins publish 2080 of these for internal use
        if (search.isEmpty() || name.containsIgnoreCase (search.getText())) visible.push_back (i);
    }
    list.updateContent();
    list.repaint();
}

Component* ParameterPanel::refreshComponentForRow (int row, bool, Component* existing)
{
    if (! isPositiveAndBelow (row, (int) visible.size())) { delete existing; return nullptr; }
    auto* r = existing != nullptr ? static_cast<Row*> (existing) : new Row (*this);
    if (r->index != visible[(size_t) row]) r->show (visible[(size_t) row]);
    return r;
}

void ParameterPanel::timerCallback()
{
    for (int i = 0; i < getNumRows(); ++i)      // the list only creates components for rows on screen
        if (auto* r = dynamic_cast<Row*> (list.getComponentForRowNumber (i))) r->update();
}

void ParameterPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    search.setBounds (r.removeFromTop (30));
    r.removeFromTop (8);
    list.setBounds (r);
}
