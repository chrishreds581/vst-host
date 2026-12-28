#pragma once
#include "Common.h"

/** Log file plus a crash marker: after a crash, the log holds a stack trace and the next launch
    can say what happened. */
class Diagnostics
{
public:
    Diagnostics();
    ~Diagnostics();
    bool previousRunCrashed() const     { return crashedBefore; }
private:
    std::unique_ptr<juce::FileLogger> logger;
    bool crashedBefore = false;
};
