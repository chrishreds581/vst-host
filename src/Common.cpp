#include "Common.h"
using namespace juce;

namespace AppInfo
{
    File dataFolder()
    {
        // Overridable so that tests and portable installs never touch a user's real settings.
        const auto overridden = SystemStats::getEnvironmentVariable ("VST3HOST_DATA_DIR", {});
        auto dir = overridden.isNotEmpty() ? File (overridden)
                 : File::getSpecialLocation (File::userApplicationDataDirectory)
                  #if JUCE_MAC
                     .getChildFile ("Application Support")
                  #endif
                     .getChildFile (name);
        dir.createDirectory();
        return dir;
    }

    File logFolder()        { auto d = dataFolder().getChildFile ("Logs"); d.createDirectory(); return d; }
    File sessionFile()      { return dataFolder().getChildFile ("session.xml"); }
    File pluginCacheFile()  { return dataFolder().getChildFile ("plugins.xml"); }
    File loadSentinelFile() { return dataFolder().getChildFile ("loading-plugin.txt"); }
    File runSentinelFile()  { return dataFolder().getChildFile ("running.txt"); }

    String describeSystem()
    {
        return name + " " VSTHOST_VERSION " (" VSTHOST_BUILD_FLAVOUR "), " + SystemStats::getOperatingSystemName()
             + ", " + SystemStats::getCpuModel() + ", " + String (SystemStats::getNumCpus()) + " logical CPUs, "
             + String (SystemStats::getMemorySizeInMegabytes()) + " MB RAM";
    }
}
