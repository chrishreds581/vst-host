#include "PluginBinaryInfo.h"
using namespace juce;

static String machArch (uint32 cpuType)
{
    switch (cpuType)
    {
        case 0x01000007: return "x86_64";
        case 0x0100000c: return "arm64";
        case 0x00000007: return "x86";
        default:         return "cpu-" + String::toHexString ((int) cpuType);
    }
}

StringArray PluginBinaryInfo::architecturesInBinary (const File& file, Platform& platform)
{
    platform = Platform::unknown;
    StringArray result;
    FileInputStream in (file);
    if (! in.openedOk() || in.getTotalLength() < 64) return result;

    uint8 head[64];
    in.read (head, 64);
    const auto be = ByteOrder::bigEndianInt (head), le = ByteOrder::littleEndianInt (head);

    if (be == 0xcafebabe || be == 0xcafebabf)           // universal Mach-O
    {
        platform = Platform::mac;
        const int count = (int) jmin ((uint32) 16, ByteOrder::bigEndianInt (head + 4));
        const int entrySize = be == 0xcafebabf ? 32 : 20;
        for (int i = 0; i < count; ++i)
        {
            uint8 cpu[4];
            in.setPosition (8 + i * entrySize);
            if (in.read (cpu, 4) == 4) result.addIfNotAlreadyThere (machArch (ByteOrder::bigEndianInt (cpu)));
        }
    }
    else if (le == 0xfeedfacf || le == 0xfeedface)      // single-architecture Mach-O
    {
        platform = Platform::mac;
        result.add (machArch (ByteOrder::littleEndianInt (head + 4)));
    }
    else if (head[0] == 'M' && head[1] == 'Z')          // Windows PE
    {
        in.setPosition ((int64) ByteOrder::littleEndianInt (head + 60));
        uint8 pe[6];
        if (in.read (pe, 6) == 6 && pe[0] == 'P' && pe[1] == 'E')
        {
            platform = Platform::windows;
            const auto machine = ByteOrder::littleEndianShort (pe + 4);
            result.add (machine == 0x8664 ? "x86_64" : machine == 0x014c ? "x86" : machine == 0xaa64 ? "arm64"
                                                     : "machine-" + String::toHexString ((int) machine));
        }
    }
    else if (be == 0x7f454c46)                          // ELF
    {
        platform = Platform::linux;
        const auto machine = ByteOrder::littleEndianShort (head + 18);
        result.add (machine == 62 ? "x86_64" : machine == 183 ? "arm64" : machine == 3 ? "x86" : "machine-" + String (machine));
    }
    return result;
}

PluginBinaryInfo PluginBinaryInfo::read (const File& vst3, Array<File>* mine)
{
    PluginBinaryInfo info;
    Array<File> binaries;

    if (vst3.existsAsFile())
        binaries.add (vst3);
    else
        for (const auto& dir : vst3.getChildFile ("Contents").findChildFiles (File::findDirectories, false))
            if (dir.getFileName() == "MacOS" || dir.getFileName().endsWith ("-win") || dir.getFileName().endsWith ("-linux"))
                binaries.addArray (dir.findChildFiles (File::findFiles, false));

    for (const auto& b : binaries)
    {
        Platform p;
        const auto archs = architecturesInBinary (b, p);
        if (mine != nullptr && p == currentPlatform() && archs.contains (currentArch())) mine->add (b);
        if (p == Platform::mac)     info.macArchs.mergeArray (archs);
        if (p == Platform::windows) info.windowsArchs.mergeArray (archs);
        if (p == Platform::linux)   info.linuxArchs.mergeArray (archs);
    }

    const auto plist = vst3.getChildFile ("Contents/Info.plist");
    if (plist.existsAsFile())
        if (auto xml = parseXML (plist))
            if (auto* dict = xml->getChildByName ("dict"))
                for (auto* key : dict->getChildWithTagNameIterator ("key"))
                    if (key->getAllSubText().trim() == "LSMinimumSystemVersion")
                        if (auto* value = key->getNextElement())
                            info.minimumMacOS = value->getAllSubText().trim();
    return info;
}

String PluginBinaryInfo::findProblem (Platform platform, const String& hostArch, int osMajor, int osMinor) const
{
    const auto& archs = platform == Platform::mac ? macArchs : platform == Platform::windows ? windowsArchs : linuxArchs;
    const bool foundAny = ! (macArchs.isEmpty() && windowsArchs.isEmpty() && linuxArchs.isEmpty());

    if (! foundAny)
        return {};      // unreadable or unusual layout: let the loader have the final say

    if (archs.isEmpty())
        return "This plugin was built for a different operating system.";

    if (! archs.contains (hostArch))
    {
        if (platform == Platform::mac && hostArch == "arm64" && archs.contains ("x86_64"))
            return "This plugin is Intel-only. Use the Intel or Universal build of " + AppInfo::name + " and open it with Rosetta.";
        return "This plugin supports " + archs.joinIntoString (", ") + ", but this app is running as " + hostArch + ".";
    }

    if (platform == Platform::mac && minimumMacOS.isNotEmpty() && osMajor > 0)
    {
        const auto parts = StringArray::fromTokens (minimumMacOS, ".", {});
        const int major = parts[0].getIntValue(), minor = parts[1].getIntValue();
        if (major > osMajor || (major == osMajor && minor > osMinor))
            return "This plugin requires macOS " + minimumMacOS + " or newer. This Mac is running macOS "
                 + String (osMajor) + "." + String (osMinor) + ".";
    }
    return {};
}

PluginBinaryInfo::Platform PluginBinaryInfo::currentPlatform()
{
   #if JUCE_MAC
    return Platform::mac;
   #elif JUCE_WINDOWS
    return Platform::windows;
   #else
    return Platform::linux;
   #endif
}

String PluginBinaryInfo::currentArch()
{
   #if JUCE_ARM && JUCE_64BIT
    return "arm64";
   #elif JUCE_64BIT
    return "x86_64";
   #else
    return "x86";
   #endif
}

String PluginBinaryInfo::findProblemOnThisMachine() const
{
    int major = 0, minor = 0;
   #if JUCE_MAC
    // e.g. "macOS 14.5.0" / "Mac OSX 10.13.6"
    const auto digits = SystemStats::getOperatingSystemName().retainCharacters ("0123456789.");
    const auto parts = StringArray::fromTokens (digits, ".", {});
    major = parts[0].getIntValue();
    minor = parts[1].getIntValue();
   #endif
    return findProblem (currentPlatform(), currentArch(), major, minor);
}

String PluginBinaryInfo::describe() const
{
    StringArray parts;
    if (! macArchs.isEmpty())     parts.add ("macOS " + macArchs.joinIntoString ("/"));
    if (! windowsArchs.isEmpty()) parts.add ("Windows " + windowsArchs.joinIntoString ("/"));
    if (! linuxArchs.isEmpty())   parts.add ("Linux " + linuxArchs.joinIntoString ("/"));
    if (minimumMacOS.isNotEmpty()) parts.add ("needs macOS " + minimumMacOS + "+");
    return parts.isEmpty() ? "unknown binary format" : parts.joinIntoString (", ");
}

File PluginBinaryInfo::resolveBundle (File f)
{
    for (auto dir = f; dir != dir.getParentDirectory(); dir = dir.getParentDirectory())
        if (dir.isDirectory() && dir.hasFileExtension ("vst3"))
            return dir;
    return f;
}

String PluginBinaryInfo::knownRequirementNote (const String& name)
{
    if (name.containsIgnoreCase ("Helix Stadium"))
    {
       #if JUCE_MAC
        if (SystemStats::getOperatingSystemType() < SystemStats::MacOS_14)
            return "Line 6 lists macOS 14 (Sonoma) as the minimum for Helix Stadium Native.";
       #elif JUCE_WINDOWS
        if (SystemStats::getOperatingSystemType() < SystemStats::Windows11)
            return "Line 6 lists Windows 11 as the minimum for Helix Stadium Native.";
       #endif
    }
    return {};
}
