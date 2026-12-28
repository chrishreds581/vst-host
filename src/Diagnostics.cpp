#include "Diagnostics.h"
using namespace juce;

static void onCrash (void*)
{
    // Best effort: the process is already broken, so write directly and do nothing clever.
    const auto trace = SystemStats::getStackBacktrace();
    AppInfo::logFolder().getChildFile ("last-crash.txt")
        .replaceWithText (Time::getCurrentTime().toString (true, true) + "\n" + AppInfo::describeSystem() + "\n\n" + trace);
    Logger::writeToLog ("*** CRASH ***\n" + trace);
}

Diagnostics::Diagnostics()
{
    logger.reset (FileLogger::createDateStampedLogger (AppInfo::logFolder().getFullPathName(), "vst3-host_", ".log", AppInfo::describeSystem()));

    auto logs = AppInfo::logFolder().findChildFiles (File::findFiles, false, "vst3-host_*.log");
    std::sort (logs.begin(), logs.end(), [] (auto& a, auto& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    for (int i = 15; i < logs.size(); ++i) logs.getReference (i).deleteFile();

    Logger::setCurrentLogger (logger.get());
    crashedBefore = AppInfo::runSentinelFile().existsAsFile();
    if (crashedBefore) Logger::writeToLog ("The previous session did not shut down cleanly");
    AppInfo::runSentinelFile().replaceWithText (Time::getCurrentTime().toString (true, true));
    SystemStats::setApplicationCrashHandler (onCrash);
}

Diagnostics::~Diagnostics()
{
    Logger::writeToLog ("Clean shutdown");
    AppInfo::runSentinelFile().deleteFile();
    Logger::setCurrentLogger (nullptr);
}
