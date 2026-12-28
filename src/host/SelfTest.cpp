#include "SelfTest.h"
#include <iostream>
using namespace juce;

bool SelfTest::check (const String& name, bool ok, const String& detail)
{
    results.push_back ({ name, ok, detail });
    return ok;
}

bool SelfTest::allPassed() const
{
    return ! results.empty() && std::all_of (results.begin(), results.end(), [] (auto& r) { return r.passed; });
}

String SelfTest::toText() const
{
    String s;
    s << "Compatibility test: " << pluginName << newLine << AppInfo::describeSystem() << newLine << newLine;
    for (const auto& r : results)
        s << (r.passed ? "PASS  " : "FAIL  ") << r.name << (r.detail.isNotEmpty() ? "  -  " + r.detail : String()) << newLine;
    s << newLine << (allPassed() ? "All checks passed." : "Some checks failed.") << newLine
      << "This test feeds a generated signal through the plugin. It does not use your audio interface." << newLine;
    return s;
}

/** A decaying plucked note, so amp and dynamics models get something like a guitar. */
static void fillPluck (AudioBuffer<float>& b, double rate, int64& position)
{
    for (int i = 0; i < b.getNumSamples(); ++i, ++position)
    {
        const double t = std::fmod ((double) position / rate, 0.75);
        double v = 0;
        for (int h = 1; h <= 6; ++h) v += std::sin (MathConstants<double>::twoPi * 110.0 * h * t) * std::exp (-t * (2.0 + h)) / h;
        for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, (float) (0.25 * v));
    }
}

bool SelfTest::run (const File& vst3, bool withEditor)
{
    pluginName = vst3.getFileNameWithoutExtension();
    const auto info = PluginBinaryInfo::read (vst3);
    const auto problem = info.findProblemOnThisMachine();
    if (! check ("Binary is compatible with this computer", problem.isEmpty(), problem.isEmpty() ? info.describe() : problem))
        return false;

    OwnedArray<PluginDescription> types;
    VST3PluginFormat().findAllTypesForFile (types, vst3.getFullPathName());
    if (! check ("Plugin found in file", ! types.isEmpty(), types.isEmpty() ? String() : types[0]->name + " " + types[0]->version + " by " + types[0]->manufacturerName))
        return false;
    pluginName = types[0]->name;

    AudioEngine engine;
    engine.prepare (48000.0, 64);
    PluginHost host (engine);

    auto loadPlugin = [&] (const MemoryBlock& state)
    {
        bool finished = false;
        String error;
        host.load (*types[0], state, [&] (const String& e) { error = e; finished = true; });
        const auto deadline = Time::getMillisecondCounter() + 90000;
        while (! finished && Time::getMillisecondCounter() < deadline)
            MessageManager::getInstance()->runDispatchLoopUntil (10);
        return finished ? error : String ("Timed out");
    };

    const auto t0 = Time::getMillisecondCounterHiRes();
    const auto error = loadPlugin ({});
    if (! check ("Plugin loads", error.isEmpty(), error.isEmpty() ? String (roundToInt (Time::getMillisecondCounterHiRes() - t0)) + " ms" : error))
        return false;

    auto* p = host.getPlugin();
    check ("Channel layout", p->getMainBusNumOutputChannels() > 0,
           String (p->getMainBusNumInputChannels()) + " in / " + String (p->getMainBusNumOutputChannels()) + " out, latency "
           + String (p->getLatencySamples()) + " samples, " + String (p->getParameters().size()) + " parameters");

    int64 position = 0;
    struct Run { float peak = 0; double averageLoad = 0, worstMs = 0; };
    auto play = [&] (double rate, int block, double seconds)
    {
        AudioBuffer<float> in (1, block), out (2, block);
        engine.setInputRouting (0, 0);
        Run r;
        const int blocks = (int) (seconds * rate / block);
        double total = 0;
        for (int i = 0; i < blocks; ++i)
        {
            fillPluck (in, rate, position);
            const auto start = Time::getHighResolutionTicks();
            engine.process (in.getArrayOfReadPointers(), 1, out.getArrayOfWritePointers(), 2, block);
            const auto ms = 1000.0 * Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - start);
            total += ms;
            r.worstMs = jmax (r.worstMs, ms);
            if (i > blocks / 4) r.peak = jmax (r.peak, out.getMagnitude (0, block));
            if (i % 64 == 0) MessageManager::getInstance()->runDispatchLoopUntil (1);
        }
        r.averageLoad = 100.0 * total / (1000.0 * seconds);
        return r;
    };

    auto invalid = [&] { return engine.invalidSampleBlocks > 0 ? ", invalid samples (NaN or infinity) in " + String (engine.invalidSampleBlocks.load()) + " blocks" : String(); };

    for (const double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        engine.invalidSampleBlocks = 0;
        engine.prepare (rate, 64);
        const auto r = play (rate, 64, 1.0);
        check ("Audio at " + String (rate / 1000.0, 1) + " kHz, 64 samples", r.peak > 0.00001f && engine.invalidSampleBlocks == 0,
               "peak " + String (Decibels::gainToDecibels (r.peak), 1) + " dBFS, average load " + String (r.averageLoad, 1)
               + "%, slowest block " + String (r.worstMs, 2) + " of " + String (64000.0 / rate, 2) + " ms" + invalid());
    }
    for (const int block : { 32, 128, 256, 512, 1024 })
    {
        engine.invalidSampleBlocks = 0;
        engine.prepare (48000.0, block);
        const auto r = play (48000.0, block, 1.0);
        check ("Audio at 48.0 kHz, " + String (block) + " samples", r.peak > 0.00001f && engine.invalidSampleBlocks == 0,
               "average load " + String (r.averageLoad, 1) + "%" + invalid());
    }

    if (withEditor && p->hasEditor())
    {
        std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
        if (check ("Original interface opens", editor != nullptr && editor->getWidth() > 0,
                   editor != nullptr ? String (editor->getWidth()) + " x " + String (editor->getHeight()) + (editor->isResizable() ? ", resizable" : ", fixed size") : String()))
        {
            DocumentWindow w (pluginName, Colours::black, DocumentWindow::closeButton);
            w.setUsingNativeTitleBar (true);
            w.setContentNonOwned (editor.get(), true);
            w.setVisible (true);
            play (48000.0, 1024, 1.0);          // audio keeps running while the interface is on screen
            MessageManager::getInstance()->runDispatchLoopUntil (500);
            w.clearContentComponent();
        }
        editor.reset();
    }

    // State: change parameters, save, disturb, restore, compare.
    auto settle = [&] { play (48000.0, 1024, 0.2); MessageManager::getInstance()->runDispatchLoopUntil (100); };

    // Look for a parameter that really holds a value, otherwise the comparison would prove nothing.
    AudioProcessorParameter* target = nullptr;
    int tried = 0;
    for (auto* candidate : p->getParameters())
    {
        if (! candidate->isAutomatable() || candidate->isDiscrete() || candidate == p->getBypassParameter() || candidate->getName (64).containsIgnoreCase ("program"))
            continue;
        if (++tried > 12) break;
        const float before = candidate->getValue();
        candidate->setValueNotifyingHost (0.7f);
        settle();
        if (std::abs (candidate->getValue() - 0.7f) < 0.1f) { target = candidate; break; }
        candidate->setValueNotifyingHost (before);
    }
    const int index = target != nullptr ? target->getParameterIndex() : -1;
    const float savedValue = target != nullptr ? target->getValue() : 0.0f;
    const auto state = host.getState();
    check ("State can be saved", ! state.isEmpty(), String ((int) state.getSize()) + " bytes");
    if (target != nullptr) { target->setValueNotifyingHost (0.2f); settle(); }
    host.setState (state);
    settle();
    if (target != nullptr)
        check ("State is restored", std::abs (target->getValue() - savedValue) < 0.02f, target->getName (40) + " back to " + String (target->getValue(), 3));

    const auto reload = loadPlugin (state);
    settle();
    p = host.getPlugin();
    check ("State survives a full reload", reload.isEmpty() && (index < 0 || std::abs (p->getParameters()[index]->getValue() - savedValue) < 0.02f), reload);

    int cycles = 0;
    for (; cycles < 5; ++cycles)
    {
        host.unload();
        if (loadPlugin (state).isNotEmpty()) break;
        settle();
    }
    check ("Unload and reload five times", cycles == 5, String (cycles) + " of 5");
    host.unload();
    check ("Unloads cleanly", host.getPlugin() == nullptr);
    return allPassed();
}

bool SelfTest::runIfRequested (const StringArray& args, int& exitCode)
{
    const int i = args.indexOf (flag);
    if (i < 0) return false;
    exitCode = 2;
    if (i + 1 >= args.size())
    {
        std::cout << "Usage: " << flag << " <plugin.vst3> [report.txt]" << std::endl;
        return true;
    }
    SelfTest t;
    t.run (PluginBinaryInfo::resolveBundle (File::getCurrentWorkingDirectory().getChildFile (args[i + 1])), true);
    const auto text = t.toText();
    std::cout << text << std::flush;
    if (i + 2 < args.size()) File::getCurrentWorkingDirectory().getChildFile (args[i + 2]).replaceWithText (text);
    exitCode = t.allPassed() ? 0 : 1;
    return true;
}
