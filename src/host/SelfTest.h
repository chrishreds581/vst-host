#pragma once
#include "PluginHost.h"

/** Exercises a real plugin through the same engine the app plays through, and reports what happened.
    Runs in its own process so that a crashing plugin cannot hurt the session. */
struct SelfTest
{
    struct Result { juce::String name; bool passed; juce::String detail; };
    std::vector<Result> results;
    juce::String pluginName;

    bool run (const juce::File& vst3, bool withEditor);
    bool allPassed() const;
    juce::String toText() const;

    static constexpr const char* flag = "--self-test";
    /** --self-test <plugin.vst3> [report.txt]. Returns true if it ran, and sets the exit code. */
    static bool runIfRequested (const juce::StringArray& args, int& exitCode);

private:
    bool check (const juce::String& name, bool ok, const juce::String& detail = {});
};
