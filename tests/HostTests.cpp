#include "../src/host/Configuration.h"
#include "../src/host/PluginScanner.h"
#include "../src/host/SelfTest.h"
#include "../src/ui/Windows.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
using namespace juce;

//== Counts heap allocations made by a thread while it claims to be real-time ==
static thread_local bool watching = false;
static std::atomic<int> allocations { 0 };
#if defined (__GLIBC__) && ! defined (__SANITIZE_ADDRESS__)     // catches malloc too, which JUCE's own containers use
extern "C" void* __libc_malloc (size_t);
extern "C" void* __libc_calloc (size_t, size_t);
extern "C" void* __libc_realloc (void*, size_t);
extern "C" void* malloc (size_t n)              { if (watching) ++allocations; return __libc_malloc (n); }
extern "C" void* calloc (size_t a, size_t b)    { if (watching) ++allocations; return __libc_calloc (a, b); }
extern "C" void* realloc (void* p, size_t n)    { if (watching) ++allocations; return __libc_realloc (p, n); }
#else
void* operator new (std::size_t n)
{
    if (watching) ++allocations;
    if (auto* p = std::malloc (n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept                 { std::free (p); }
void operator delete (void* p, std::size_t) noexcept    { std::free (p); }
#endif

static File pluginFolder;
static void pump (int ms = 50)  { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static File findPlugin (const String& name)
{
    const auto found = pluginFolder.findChildFiles (File::findFilesAndDirectories, true, name + ".vst3");
    for (const auto& f : found) if (f.isDirectory()) return f;
    return found.isEmpty() ? File() : found[0];
}

static PluginDescription describe (const File& f)
{
    OwnedArray<PluginDescription> d;
    VST3PluginFormat().findAllTypesForFile (d, f.getFullPathName());
    return d.isEmpty() ? PluginDescription() : *d[0];
}

struct Buffers
{
    Buffers (int ins, int outs, int n) : in (ins, n), out (outs, n) { in.clear(); out.clear(); }
    void fillInput (int c, float v)     { FloatVectorOperations::fill (in.getWritePointer (c), v, in.getNumSamples()); }
    void run (AudioEngine& e, int times = 1)
    {
        for (int i = 0; i < times; ++i)
            e.process (in.getArrayOfReadPointers(), in.getNumChannels(), out.getArrayOfWritePointers(), out.getNumChannels(), in.getNumSamples());
    }
    float last (int c) const            { return out.getSample (c, out.getNumSamples() - 1); }
    AudioBuffer<float> in, out;
};

static String loadInto (PluginHost& host, const PluginDescription& d, const MemoryBlock& state = {})
{
    bool done = false; String error;
    host.load (d, state, [&] (const String& e) { error = e; done = true; });
    for (int i = 0; i < 1000 && ! done; ++i) pump (10);
    return done ? error : String ("timeout");
}

//==============================================================================
struct BinaryTests final : UnitTest
{
    BinaryTests() : UnitTest ("Plugin binary inspection") {}
    void runTest() override
    {
        using P = PluginBinaryInfo::Platform;
        const auto dir = File::createTempFile ("bundle");
        const auto bundle = dir.getChildFile ("Amp.vst3");

        beginTest ("Universal macOS bundle with a minimum OS");
        uint8 fat[64] { 0xca,0xfe,0xba,0xbe, 0,0,0,2, 0x01,0,0,7 };
        fat[28] = 0x01; fat[31] = 0x0c;
        const auto exe = bundle.getChildFile ("Contents/MacOS/Amp");
        exe.create(); exe.replaceWithData (fat, 64);
        bundle.getChildFile ("Contents/Info.plist").replaceWithText ("<plist><dict><key>CFBundleName</key><string>Amp</string><key>LSMinimumSystemVersion</key><string>14.0</string></dict></plist>");
        auto info = PluginBinaryInfo::read (bundle);
        expect (info.macArchs.contains ("x86_64") && info.macArchs.contains ("arm64"));
        expectEquals (info.minimumMacOS, String ("14.0"));
        expect (info.findProblem (P::mac, "x86_64", 12, 7).contains ("requires macOS 14.0"));
        expect (info.findProblem (P::mac, "arm64", 14, 0).isEmpty());
        expect (info.findProblem (P::mac, "arm64", 26, 1).isEmpty());
        expect (info.findProblem (P::windows, "x86_64", 0, 0).contains ("different operating system"));

        beginTest ("Intel-only plugin on Apple Silicon");
        uint8 thin[64] { 0xcf,0xfa,0xed,0xfe, 7,0,0,1 };
        exe.replaceWithData (thin, 64);
        info = PluginBinaryInfo::read (bundle);
        expect (info.findProblem (P::mac, "arm64", 15, 0).contains ("Rosetta"));

        beginTest ("Windows DLL, 32 and 64 bit");
        MemoryBlock pe (256, true);
        auto* d = static_cast<uint8*> (pe.getData());
        d[0] = 'M'; d[1] = 'Z'; d[60] = 128; d[128] = 'P'; d[129] = 'E'; d[132] = 0x64; d[133] = 0x86;
        const auto dll = dir.getChildFile ("Old.vst3");
        dll.replaceWithData (pe.getData(), pe.getSize());
        expect (PluginBinaryInfo::read (dll).findProblem (P::windows, "x86_64", 0, 0).isEmpty());
        d[132] = 0x4c; d[133] = 0x01;
        dll.replaceWithData (pe.getData(), pe.getSize());
        expect (PluginBinaryInfo::read (dll).findProblem (P::windows, "x86_64", 0, 0).contains ("x86"));

        beginTest ("A file inside a bundle resolves to the bundle");
        expect (PluginBinaryInfo::resolveBundle (exe) == bundle);

        beginTest ("Garbage is not mistaken for a plugin");
        dll.replaceWithText ("nonsense");
        expect (PluginBinaryInfo::read (dll).describe() == "unknown binary format");
        dir.deleteRecursively();
    }
};

struct ScannerTests final : UnitTest
{
    ScannerTests() : UnitTest ("Plugin scanning") {}
    void runTest() override
    {
        PluginScanner s;
        s.timeoutMs = 6000;
        s.setExtraFolders ({ pluginFolder.getFullPathName() });

        auto scan = [&] (bool all)
        {
            s.startScan (all);
            for (int i = 0; i < 6000 && s.isScanning(); ++i) pump (10);
        };
        auto status = [&] (const String& wanted)
        {
            for (auto& e : s.getResults()) if (e.displayName() == wanted) return ScanEntry::statusName (e.status);
            return String ("missing");
        };

        beginTest ("Good, crashing and hanging plugins are told apart, and the host survives");
        scan (true);
        expectEquals (status ("Host Test Gain"), String ("ok"));
        expectEquals (status ("Host Test Crash"), String ("crashed"));
        expectEquals (status ("Host Test Hang"), String ("timed-out"));

        beginTest ("A plugin whose library cannot be loaded says so");
        const auto broken = File::createTempFile ("").getChildFile ("Broken.vst3");
        findPlugin ("Host Test Gain").copyDirectoryTo (broken);
        Array<File> binaries;
        PluginBinaryInfo::read (broken, &binaries);
        for (auto& f : binaries)
        {
            MemoryBlock whole; f.loadFileAsData (whole);
            f.replaceWithData (whole.getData(), 4096);     // valid header, nothing behind it
        }
        const auto entry = s.examine (broken, [] { return false; });
        expect (entry.status != ScanEntry::Status::ok);
        expect (entry.message.contains ("could not be loaded") || entry.status == ScanEntry::Status::crashed, entry.message);
        broken.getParentDirectory().deleteRecursively();

        beginTest ("Results are remembered");
        PluginScanner again;
        expect (again.getResults().size() == s.getResults().size() && ! again.getResults().empty());
        expect (again.getExtraFolders().contains (pluginFolder.getFullPathName()));
        s.setExtraFolders ({});
    }
};

struct EngineTests final : UnitTest
{
    EngineTests() : UnitTest ("Audio engine") {}
    void runTest() override
    {
        const auto d = describe (findPlugin ("Host Test Gain"));

        beginTest ("Silent without a plugin");
        {
            AudioEngine e; e.prepare (48000, 64);
            Buffers b (1, 2, 64); b.fillInput (0, 0.5f); b.run (e, 100);
            expectEquals (b.last (0), 0.0f);
            expectWithinAbsoluteError (AudioEngine::readPeak (e.inputPeak[0]), 0.5f, 1e-6f);
        }

        AudioEngine e; e.prepare (48000, 64);
        PluginHost host (e);
        expectEquals (loadInto (host, d), String());
        auto* p = host.getPlugin();
        if (p == nullptr) return;

        beginTest ("Extra buses are switched off");
        expectEquals (p->getTotalNumInputChannels(), 2);

        beginTest ("Mono guitar on input 2 reaches both outputs through the plugin");
        Buffers b (4, 2, 64);
        b.fillInput (0, 0.9f); b.fillInput (1, 0.25f);
        e.setInputRouting (1, 1); b.run (e, 100);
        expectWithinAbsoluteError (b.last (0), 0.25f, 1e-4f);
        expectWithinAbsoluteError (b.last (1), 0.25f, 1e-4f);

        beginTest ("Stereo input and mono output");
        e.setInputRouting (0, 1); b.run (e, 100);
        expectWithinAbsoluteError (b.last (0), 0.9f, 1e-4f);
        expectWithinAbsoluteError (b.last (1), 0.25f, 1e-4f);
        e.outputMono = true; b.run (e, 10);
        expectWithinAbsoluteError (b.last (0), 0.575f, 1e-4f);
        expectWithinAbsoluteError (b.last (1), 0.575f, 1e-4f);
        e.outputMono = false; e.setInputRouting (1, 1);

        beginTest ("The plugin does the processing: its parameter changes the sound");
        p->getParameters()[0]->setValueNotifyingHost (1.0f); b.run (e, 100);
        expectWithinAbsoluteError (b.last (0), 0.5f, 1e-4f);

        beginTest ("Bypass is dry, and returns");
        e.bypassed = true;  b.run (e, 100); expectWithinAbsoluteError (b.last (0), 0.25f, 1e-4f);
        e.bypassed = false; b.run (e, 100); expectWithinAbsoluteError (b.last (0), 0.5f, 1e-4f);

        beginTest ("Master volume and mute, without clicks");
        e.masterGain = 0.5f; b.run (e, 100); expectWithinAbsoluteError (b.last (0), 0.25f, 1e-4f);
        float biggestStep = 0, prev = b.last (0);
        e.muted = true;
        for (int i = 0; i < 100; ++i)
        {
            b.run (e);
            for (int n = 0; n < 64; ++n) { biggestStep = jmax (biggestStep, std::abs (b.out.getSample (0, n) - prev)); prev = b.out.getSample (0, n); }
        }
        expectEquals (b.last (0), 0.0f);
        expect (biggestStep < 0.001f);
        e.muted = false; e.masterGain = 1.0f; b.run (e, 100);

        beginTest ("Losing the interface forces silence");
        e.deviceHold = true;  b.run (e, 100); expectEquals (b.last (0), 0.0f);
        e.deviceHold = false; b.run (e, 100); expectWithinAbsoluteError (b.last (0), 0.5f, 1e-4f);

        beginTest ("Driver blocks larger than announced");
        Buffers big (2, 2, 1000); big.fillInput (1, 0.25f); big.run (e, 10);
        for (int i = 0; i < 1000; ++i) if (std::abs (big.out.getSample (0, i) - 0.5f) > 1e-4f) { expect (false, "gap at sample " + String (i)); break; }

        beginTest ("Extra outputs stay silent");
        Buffers wide (2, 6, 64); wide.out.getWritePointer (4)[3] = 1.0f; wide.fillInput (1, 0.25f); wide.run (e);
        expectEquals (wide.out.getMagnitude (2, 0, 64) + wide.out.getMagnitude (4, 0, 64), 0.0f);

        beginTest ("NaN from a plugin never reaches the output");
        e.injectMidi (MidiMessage::noteOn (1, 127, (uint8) 100)); b.run (e, 10);
        expectEquals (b.last (0), 0.0f);
        expect (e.invalidSampleBlocks > 0);
        e.injectMidi (MidiMessage::noteOn (1, 60, (uint8) 100)); b.run (e, 100);
        expectWithinAbsoluteError (b.last (0), 0.5f, 1e-4f);

        beginTest ("MIDI learn drives a parameter");
        e.learnParam = 0;
        e.injectMidi (MidiMessage::controllerEvent (3, 11, 10));
        expectEquals (e.findControllerFor (0), 2 * 128 + 11);
        e.injectMidi (MidiMessage::controllerEvent (3, 11, 0)); b.run (e, 100);
        expectWithinAbsoluteError (b.last (0), 0.0f, 1e-4f);
        e.injectMidi (MidiMessage::controllerEvent (3, 11, 127)); b.run (e, 100);
        expectWithinAbsoluteError (b.last (0), 0.5f, 1e-4f);

        beginTest ("No heap allocation on the audio thread");
        allocations = 0; watching = true;
        { HeapBlock<char> probe (100); probe[0] = 1; watching = false; }
       #if defined (__GLIBC__) && ! defined (__SANITIZE_ADDRESS__)
        expect (allocations > 0, "the detector itself must work");
       #endif
        allocations = 0;
        std::thread ([&]
        {
            for (int i = -50; i < 2000; ++i)
            {
                // The warm-up covers thread-local storage, which a plugin library creates on first use.
                if (i == 0) watching = true;
                if (i % 50 == 0) e.injectMidi (MidiMessage::controllerEvent (3, 11, std::abs (i) % 128));
                e.bypassed = (i / 200) % 2 == 1;
                b.run (e);
            }
            watching = false;
        }).join();
        e.bypassed = false;
        expectEquals (allocations.load(), 0);

        beginTest ("Plugins can be swapped while audio is running");
        {
            std::atomic<bool> stop { false }, bad { false };
            std::thread audio ([&]
            {
                Buffers t (2, 2, 64); t.fillInput (1, 0.25f);
                while (! stop)
                {
                    t.run (e);
                    if (t.out.getMagnitude (0, 64) > 1.0f) bad = true;
                    Thread::sleep (1);
                }
            });
            for (int i = 0; i < 25; ++i)
            {
                host.unload();
                expectEquals (loadInto (host, d), String());
                if (i % 5 == 0) e.prepare (i % 2 ? 48000 : 96000, i % 2 ? 64 : 256);
                pump (5);
            }
            stop = true; audio.join();
            expect (! bad);
        }

        beginTest ("Every rate and buffer size in the specification");
        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
            for (int block : { 32, 64, 128, 256, 512, 1024 })
            {
                e.prepare (rate, block);
                host.getPlugin()->getParameters()[0]->setValueNotifyingHost (0.5f);
                Buffers t (2, 2, block); t.fillInput (1, 0.25f); t.run (e, (int) (rate * 0.1) / block + 2);
                expectWithinAbsoluteError (t.last (0), 0.25f, 1e-4f);
            }
    }
};

//== An interface that can be unplugged ========================================
struct FakeType;
struct FakeDevice final : AudioIODevice, private Thread
{
    FakeDevice (const String& n, FakeType& t) : AudioIODevice (n, "Fake"), Thread ("fake audio"), type (t) {}
    ~FakeDevice() override { close(); }
    StringArray getOutputChannelNames() override            { return { "L", "R" }; }
    StringArray getInputChannelNames() override             { return { "Guitar", "Mic" }; }
    Array<double> getAvailableSampleRates() override        { return { 48000.0, 96000.0 }; }
    Array<int> getAvailableBufferSizes() override           { return { 64, 128 }; }
    int getDefaultBufferSize() override                     { return 64; }
    String open (const BigInteger& i, const BigInteger& o, double r, int b) override;
    void close() override                                   { stop(); opened = false; }
    bool isOpen() override                                  { return opened; }
    void start (AudioIODeviceCallback* c) override          { if (c != nullptr) { c->audioDeviceAboutToStart (this); cb = c; startThread(); } }
    void stop() override                                    { stopThread (2000); if (auto* c = std::exchange (cb, nullptr)) c->audioDeviceStopped(); }
    bool isPlaying() override                               { return cb != nullptr; }
    String getLastError() override                          { return {}; }
    int getCurrentBufferSizeSamples() override              { return block; }
    double getCurrentSampleRate() override                  { return rate; }
    int getCurrentBitDepth() override                       { return 24; }
    BigInteger getActiveOutputChannels() const override     { return outs; }
    BigInteger getActiveInputChannels() const override      { return ins; }
    int getOutputLatencyInSamples() override                { return 64; }
    int getInputLatencyInSamples() override                 { return 64; }
    void run() override;
    FakeType& type;
    AudioIODeviceCallback* cb = nullptr;
    BigInteger ins, outs;
    double rate = 48000; int block = 64; bool opened = false;
};
struct FakeType final : AudioIODeviceType
{
    FakeType() : AudioIODeviceType ("Fake") {}
    void scanForDevices() override                          {}
    StringArray getDeviceNames (bool) const override        { return names; }
    int getDefaultDeviceIndex (bool) const override         { return names.size() - 1; }
    int getIndexOfDevice (AudioIODevice* d, bool) const override { return d != nullptr ? names.indexOf (d->getName()) : -1; }
    bool hasSeparateInputsAndOutputs() const override       { return false; }
    AudioIODevice* createDevice (const String& o, const String& i) override
    {
        const auto n = o.isNotEmpty() ? o : i;
        return names.contains (n) ? new FakeDevice (n, *this) : nullptr;
    }
    void setNames (StringArray n, bool notify)              { names = n; if (notify) callDeviceChangeListeners(); }
    StringArray names;
    std::atomic<bool> frozen { false };
};
String FakeDevice::open (const BigInteger& i, const BigInteger& o, double r, int b)
{
    if (! type.names.contains (getName())) return "gone";
    ins = i; outs = o; rate = r > 0 ? r : 48000; block = b > 0 ? b : 64; opened = true;
    return {};
}
void FakeDevice::run()
{
    Buffers b (2, 2, block);
    while (! threadShouldExit())
    {
        if (! type.frozen) cb->audioDeviceIOCallbackWithContext (b.in.getArrayOfReadPointers(), 2, b.out.getArrayOfWritePointers(), 2, block, {});
        Thread::sleep (2);
    }
}

struct DeviceTests final : UnitTest
{
    DeviceTests() : UnitTest ("Audio interface recovery") {}
    void runTest() override
    {
        XmlElement saved ("DEVICESETUP");
        saved.setAttribute ("deviceType", "Fake");
        saved.setAttribute ("audioInputDeviceName", "Interface");
        saved.setAttribute ("audioOutputDeviceName", "Interface");
        saved.setAttribute ("audioDeviceRate", 96000.0);
        saved.setAttribute ("audioDeviceBufferSize", 128);

        AudioEngine e;
        DeviceController dc (e);
        auto* type = new FakeType();
        type->names = { "Interface", "Laptop" };
        dc.getManager().addAudioDeviceType (std::unique_ptr<AudioIODeviceType> (type));
        dc.open (&saved);
        pump (100);
        auto current = [&] { auto* d = dc.getManager().getCurrentAudioDevice(); return d != nullptr ? d->getName() : String ("none"); };
        auto waitFor = [&] (std::function<bool()> f) { for (int i = 0; i < 1500 && ! f(); ++i) pump (10); return f(); };

        beginTest ("The saved interface, rate and buffer are restored");
        expectEquals (current(), String ("Interface"));
        expectEquals (e.getSampleRate(), 96000.0);
        expectEquals (e.getBlockSize(), 128);
        expect (! dc.isLost() && ! e.deviceHold);

        beginTest ("Unplugging holds the output silent instead of feeding back through a laptop");
        type->setNames ({ "Laptop" }, true);
        expect (waitFor ([&] { return dc.isLost(); }));
        expect (e.deviceHold);
        expect (dc.createState()->getStringAttribute ("audioInputDeviceName") == "Interface");

        beginTest ("Plugging it back in resumes with the same settings");
        type->setNames ({ "Interface", "Laptop" }, true);
        expect (waitFor ([&] { return ! dc.isLost(); }));
        expectEquals (current(), String ("Interface"));
        expectEquals (e.getSampleRate(), 96000.0);
        expect (! e.deviceHold);

        beginTest ("A driver that silently stops calling is restarted");
        type->frozen = true;
        expect (waitFor ([&] { return dc.isLost(); }));
        type->frozen = false;
        expect (waitFor ([&] { return ! dc.isLost(); }));
        const auto before = e.callbackCount.load();
        pump (200);
        expect (e.callbackCount != before);

        beginTest ("Switching interface by hand is respected");
        dc.userIsEditing = true;
        auto s = dc.getManager().getAudioDeviceSetup();
        s.inputDeviceName = s.outputDeviceName = "Laptop";
        dc.getManager().setAudioDeviceSetup (s, true);
        pump (200);
        dc.userIsEditing = false;
        expect (! dc.isLost() && ! e.deviceHold);
        expectEquals (dc.getWantedName(), String ("Laptop"));
    }
};

struct SessionTests final : UnitTest
{
    SessionTests() : UnitTest ("Configuration and presets") {}
    void runTest() override
    {
        const auto d = describe (findPlugin ("Host Test Gain"));
        const auto preset = File::createTempFile (".vstpreset");
        std::unique_ptr<XmlElement> xml;

        beginTest ("Capture");
        {
            AudioEngine e; e.prepare (48000, 64);
            DeviceController dc (e);
            PluginHost host (e);
            expectEquals (loadInto (host, d), String());
            if (host.getPlugin() == nullptr) return;
            host.getPlugin()->getParameters()[0]->setValueNotifyingHost (0.8f);
            Buffers b (2, 2, 64); b.run (e, 4); pump();
            e.setInputRouting (1, 1); e.masterGain = 0.3f; e.outputMono = true; e.tempo = 90.0;
            e.setControllerMapping (0, 7, 0);
            expect (host.savePreset (preset));
            xml = parseXML (Configuration::capture (e, host, dc)->toString());
            expect (Configuration::isValid (xml.get()));
        }
        beginTest ("Restore into a fresh engine");
        {
            AudioEngine e; e.prepare (48000, 64);
            PluginHost host (e);
            Configuration::applyLevels (*xml, e);
            PluginDescription pd; MemoryBlock state;
            expect (Configuration::readPlugin (*xml, pd, state));
            expectEquals (loadInto (host, pd, state), String());
            Configuration::applyControllerMap (*xml, e);
            pump();
            expectWithinAbsoluteError (host.getPlugin()->getParameters()[0]->getValue(), 0.8f, 0.001f);
            expect (e.getInputLeft() == 1 && e.outputMono && approximatelyEqual (e.tempo.load(), 90.0));
            expectWithinAbsoluteError (e.masterGain.load(), 0.3f, 1e-5f);
            expectEquals (e.findControllerFor (0), 7);

            beginTest (".vstpreset files");
            host.getPlugin()->getParameters()[0]->setValueNotifyingHost (0.1f);
            expect (host.loadPreset (preset));
            pump();
            expectWithinAbsoluteError (host.getPlugin()->getParameters()[0]->getValue(), 0.8f, 0.001f);

            beginTest ("The plugin's own editor opens, resizes and closes before unloading");
            auto w = std::make_unique<PluginWindow> (*host.getPlugin(), [] {});
            pump (200);
            auto* editor = host.getPlugin()->getActiveEditor();
            expect (editor != nullptr && editor->getWidth() == 420 && editor->getHeight() == 240);
            expect (editor != nullptr && editor->isResizable());
            if (editor != nullptr)
            {
                w->setSize (w->getWidth() + 100, w->getHeight() + 60);
                pump (300);
                expectEquals (editor->getWidth(), 520);
            }
            bool asked = false;
            host.beforeUnload = [&] { asked = true; w.reset(); };
            host.unload();
            expect (asked && host.getPlugin() == nullptr);

            beginTest ("A failed load reports an error and leaves the host usable");
            auto missing = pd; missing.fileOrIdentifier = "/nowhere/Missing.vst3";
            expect (loadInto (host, missing).isNotEmpty());
            expectEquals (loadInto (host, pd), String());
            expect (! AppInfo::loadSentinelFile().exists());
        }
        beginTest ("Damaged files are rejected");
        expect (! Configuration::isValid (parseXML ("<OTHER/>").get()));
        expect (! Configuration::isValid (parseXML ("garbage").get()));
        preset.deleteFile();
    }
};

struct SelfTestTests final : UnitTest
{
    SelfTestTests() : UnitTest ("Built-in compatibility test") {}
    void runTest() override
    {
        beginTest ("Passes for a working plugin");
        SelfTest t;
        const bool ok = t.run (findPlugin ("Host Test Gain"), true);
        expect (ok, t.toText());
    }
};

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    StringArray args (argv + 1, argc - 1);
    if (PluginScanner::runWorkerIfRequested (args)) std::_Exit (0);     // the scanner starts this same program
    int code = 0;
    if (SelfTest::runIfRequested (args, code)) { std::cout.flush(); std::_Exit (code); }
    if (args.isEmpty()) { std::cerr << "Usage: HostTests <folder with the test plugins>\n"; return 2; }

    const auto data = File::createTempFile ("hosttests");
    data.createDirectory();
   #if JUCE_WINDOWS
    _putenv_s ("VST3HOST_DATA_DIR", data.getFullPathName().toRawUTF8());
   #else
    setenv ("VST3HOST_DATA_DIR", data.getFullPathName().toRawUTF8(), 1);
   #endif

    pluginFolder = File::getCurrentWorkingDirectory().getChildFile (args[0]);
    int failures = 0;
    {
        BinaryTests a; ScannerTests b; EngineTests c; DeviceTests d; SessionTests e; SelfTestTests f;
        struct Runner final : UnitTestRunner { void logMessage (const String& m) override { std::cout << m << std::endl; } } runner;
        runner.setAssertOnFailure (false);
        runner.runTests ({ &a, &b, &c, &d, &e, &f });
        for (int i = 0; i < runner.getNumResults(); ++i) failures += runner.getResult (i)->failures;
        std::cout << (failures == 0 ? "ALL TESTS PASSED" : "FAILURES: " + std::to_string (failures)) << std::endl;
    }
    data.deleteRecursively();
    return failures == 0 ? 0 : 1;
}
