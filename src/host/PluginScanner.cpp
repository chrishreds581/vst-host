#include "PluginScanner.h"
#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif
using namespace juce;

String ScanEntry::statusName (Status s)
{
    switch (s)
    {
        case Status::ok:            return "ok";
        case Status::incompatible:  return "incompatible";
        case Status::crashed:       return "crashed";
        case Status::timedOut:      return "timed-out";
        case Status::notAPlugin:    return "failed";
    }
    return {};
}

std::unique_ptr<XmlElement> ScanEntry::toXml() const
{
    auto xml = std::make_unique<XmlElement> ("ENTRY");
    xml->setAttribute ("file", file.getFullPathName());
    xml->setAttribute ("status", statusName (status));
    xml->setAttribute ("message", message);
    xml->setAttribute ("modified", String (modified));
    for (const auto& p : plugins) xml->addChildElement (p.createXml().release());
    return xml;
}

ScanEntry ScanEntry::fromXml (const XmlElement& xml)
{
    ScanEntry e;
    e.file = File (xml.getStringAttribute ("file"));
    e.message = xml.getStringAttribute ("message");
    e.modified = xml.getStringAttribute ("modified").getLargeIntValue();
    e.status = Status::notAPlugin;
    for (auto s : { Status::ok, Status::incompatible, Status::crashed, Status::timedOut })
        if (statusName (s) == xml.getStringAttribute ("status")) e.status = s;
    for (auto* child : xml.getChildIterator())
    {
        PluginDescription d;
        if (d.loadFromXml (*child)) e.plugins.push_back (d);
    }
    return e;
}

static int64 newestModification (const File& vst3)
{
    auto t = vst3.getLastModificationTime().toMilliseconds();
    if (vst3.isDirectory())     // updating a bundle need not touch the outer folder's timestamp
        for (const auto& dir : vst3.getChildFile ("Contents").findChildFiles (File::findDirectories, false))
            for (const auto& f : dir.findChildFiles (File::findFiles, false, "*.vst3;*.so;" + vst3.getFileNameWithoutExtension()))
                t = jmax (t, f.getLastModificationTime().toMilliseconds());
    return t;
}

/** Called in the child when a file yields nothing: a missing dependency is the usual reason, and the
    operating system knows which one. */
static String findLibraryError (const File& vst3)
{
    Array<File> binaries;
    PluginBinaryInfo::read (vst3, &binaries);
    for (const auto& b : binaries)
    {
       #if JUCE_WINDOWS
        if (LoadLibraryExW (b.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) != nullptr) return {};
        const auto code = GetLastError();
        wchar_t text[512] {};
        FormatMessageW (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, 511, nullptr);
        return String (text).trim() + " (Windows error " + String ((int) code) + ")";
       #else
        if (dlopen (b.getFullPathName().toRawUTF8(), RTLD_LAZY | RTLD_LOCAL) != nullptr) return {};
        if (const char* e = dlerror()) return String::fromUTF8 (e);
       #endif
    }
    return {};
}

//==============================================================================
PluginScanner::PluginScanner() : Thread ("VST3 scanner")    { load(); }
PluginScanner::~PluginScanner()                             { cancel(); }

void PluginScanner::startScan (bool everything)
{
    if (isThreadRunning()) return;
    scanAll = everything;
    progress = 0;
    startThread (Priority::low);
    sendChangeMessage();
}

void PluginScanner::cancel()    { stopThread (10000); }

String PluginScanner::getCurrentName() const            { const ScopedLock sl (lock); return currentName; }
std::vector<ScanEntry> PluginScanner::getResults() const{ const ScopedLock sl (lock); return results; }
StringArray PluginScanner::getExtraFolders() const      { const ScopedLock sl (lock); return extraFolders; }
FileSearchPath PluginScanner::defaultFolders()          { return VST3PluginFormat().getDefaultLocationsToSearch(); }

void PluginScanner::setExtraFolders (const StringArray& f)
{
    { const ScopedLock sl (lock); extraFolders = f; }
    save();
    sendChangeMessage();
}

Array<File> PluginScanner::findPluginFiles() const
{
    auto path = defaultFolders();
    for (const auto& f : getExtraFolders()) path.addIfNotAlreadyThere (File (f));

    Array<File> files;
    for (const auto& s : VST3PluginFormat().searchPathsForPlugins (path, true, false))
        files.addIfNotAlreadyThere (File (s));
    return files;
}

void PluginScanner::run()
{
    const auto files = findPluginFiles();
    const auto previous = getResults();
    std::vector<ScanEntry> fresh;
    Logger::writeToLog ("Scanning " + String (files.size()) + " VST3 file(s)");

    for (int i = 0; i < files.size(); ++i)
    {
        if (threadShouldExit()) return;

        const auto& file = files.getReference (i);
        const auto known = std::find_if (previous.begin(), previous.end(), [&] (auto& e) { return e.file == file; });

        if (! scanAll && known != previous.end() && known->status == ScanEntry::Status::ok && known->modified == newestModification (file))
            fresh.push_back (*known);
        else
        {
            { const ScopedLock sl (lock); currentName = file.getFileNameWithoutExtension(); }
            sendChangeMessage();
            auto entry = examine (file, [this] { return threadShouldExit(); });
            if (threadShouldExit()) return;
            fresh.push_back (std::move (entry));
        }
        progress = (float) (i + 1) / (float) files.size();
        sendChangeMessage();
    }

    {
        const ScopedLock sl (lock);
        // Files loaded by hand from outside the search folders stay listed while they exist.
        for (const auto& e : results)
            if (e.file.exists() && std::none_of (fresh.begin(), fresh.end(), [&] (auto& f) { return f.file == e.file; }))
                fresh.push_back (e);
        std::sort (fresh.begin(), fresh.end(), [] (auto& a, auto& b) { return a.displayName().compareNatural (b.displayName()) < 0; });
        results = std::move (fresh);
        currentName.clear();
    }
    save();
    Logger::writeToLog ("Scan finished");

    sendChangeMessage();
}

void PluginScanner::addResult (const ScanEntry& e)
{
    {
        const ScopedLock sl (lock);
        std::erase_if (results, [&] (auto& r) { return r.file == e.file; });
        results.push_back (e);
        std::sort (results.begin(), results.end(), [] (auto& a, auto& b) { return a.displayName().compareNatural (b.displayName()) < 0; });
    }
    save();
    sendChangeMessage();
}

ScanEntry PluginScanner::examine (const File& file, std::function<bool()> shouldStop) const
{
    ScanEntry e;
    e.file = file;
    e.modified = newestModification (file);

    auto finish = [&] (ScanEntry::Status s, const String& message)
    {
        e.status = s;
        e.message = message;
        if (s != ScanEntry::Status::ok) Logger::writeToLog ("Scan: " + file.getFullPathName() + " -> " + message);
        return e;
    };

    const auto info = PluginBinaryInfo::read (file);
    if (const auto problem = info.findProblemOnThisMachine(); problem.isNotEmpty())
        return finish (ScanEntry::Status::incompatible, problem);

    const TemporaryFile output (".xml");
    ChildProcess child;
    if (! child.start (StringArray { File::getSpecialLocation (File::currentExecutableFile).getFullPathName(),
                                     workerFlag, file.getFullPathName(), output.getFile().getFullPathName() }, 0))
        return finish (ScanEntry::Status::notAPlugin, "Could not start the scanner process.");

    const auto deadline = Time::getMillisecondCounter() + (uint32) timeoutMs;
    while (child.isRunning())
    {
        if (shouldStop())                                   { child.kill(); return e; }
        if (Time::getMillisecondCounter() > deadline)
        {
            child.kill();
            return finish (ScanEntry::Status::timedOut, "The plugin did not respond within " + String (timeoutMs / 1000) + " seconds while being scanned.");
        }
        Thread::sleep (15);
    }

    // The worker writes its result last. No file means that the plugin brought the process down.
    const auto xml = parseXML (output.getFile());
    if (xml == nullptr)
        return finish (ScanEntry::Status::crashed, "The plugin crashed while being scanned.");

    for (auto* c : xml->getChildIterator())
    {
        PluginDescription d;
        if (d.loadFromXml (*c)) e.plugins.push_back (d);
    }
    if (const auto why = xml->getStringAttribute ("error"); e.plugins.empty() && why.isNotEmpty())
        return finish (ScanEntry::Status::notAPlugin, "The plugin's library could not be loaded: " + why);
    if (e.plugins.empty())
        return finish (ScanEntry::Status::notAPlugin, "No usable VST3 plugin was found in this file (" + info.describe() + ").");

    return finish (ScanEntry::Status::ok, info.describe());
}

bool PluginScanner::runWorkerIfRequested (const StringArray& args)
{
    const int i = args.indexOf (workerFlag);
    if (i < 0 || args.size() < i + 3) return false;

   #if JUCE_WINDOWS
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
   #endif
   #if JUCE_MAC
    Process::setDockIconVisible (false);
   #endif

    VST3PluginFormat format;
    OwnedArray<PluginDescription> found;
    format.findAllTypesForFile (found, args[i + 1]);

    XmlElement xml ("PLUGINS");
    for (auto* d : found) xml.addChildElement (d->createXml().release());
    if (found.isEmpty()) xml.setAttribute ("error", findLibraryError (File (args[i + 1])));
    xml.writeTo (File (args[i + 2]));
    return true;
}

//==============================================================================
void PluginScanner::load()
{
    if (auto xml = parseXML (AppInfo::pluginCacheFile()))
    {
        for (auto* c : xml->getChildWithTagNameIterator ("ENTRY"))
        {
            auto e = ScanEntry::fromXml (*c);
            if (e.file.exists()) results.push_back (std::move (e));
        }
        for (auto* c : xml->getChildWithTagNameIterator ("FOLDER"))
            extraFolders.add (c->getStringAttribute ("path"));
    }
}

void PluginScanner::save() const
{
    XmlElement xml ("PLUGINCACHE");
    {
        const ScopedLock sl (lock);
        for (const auto& e : results)      xml.addChildElement (e.toXml().release());
        for (const auto& f : extraFolders) xml.createNewChildElement ("FOLDER")->setAttribute ("path", f);
    }
    if (! xml.writeTo (AppInfo::pluginCacheFile())) Logger::writeToLog ("Could not write the plugin cache");
}
