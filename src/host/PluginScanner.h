#pragma once
#include "PluginBinaryInfo.h"

struct ScanEntry
{
    enum class Status { ok, incompatible, crashed, timedOut, notAPlugin };

    juce::File file;
    Status status = Status::ok;
    juce::String message;
    juce::int64 modified = 0;
    std::vector<juce::PluginDescription> plugins;

    static juce::String statusName (Status);
    juce::String displayName() const { return file.getFileNameWithoutExtension(); }
    std::unique_ptr<juce::XmlElement> toXml() const;
    static ScanEntry fromXml (const juce::XmlElement&);
};

/** Finds VST3s and examines each one in its own child process, so a plugin that crashes or hangs
    while being scanned is recorded and skipped instead of taking the app down. */
class PluginScanner final : public juce::ChangeBroadcaster, private juce::Thread
{
public:
    PluginScanner();
    ~PluginScanner() override;

    void startScan (bool rescanEverything);
    void cancel();
    bool isScanning() const         { return isThreadRunning(); }
    float getProgress() const       { return progress; }
    juce::String getCurrentName() const;

    std::vector<ScanEntry> getResults() const;
    /** Examines one file without touching the list. Waits for the child process, so call it from a
        background thread. */
    ScanEntry examine (const juce::File&, std::function<bool()> shouldStop) const;
    void addResult (const ScanEntry&);

    static juce::FileSearchPath defaultFolders();
    juce::StringArray getExtraFolders() const;
    void setExtraFolders (const juce::StringArray&);
    juce::Array<juce::File> findPluginFiles() const;

    int timeoutMs = 90000;          // first-run licence checks can be slow

    /** Child side. Returns true if the arguments asked for a scan (it has then been carried out). */
    static bool runWorkerIfRequested (const juce::StringArray& args);
    static constexpr const char* workerFlag = "--scan-worker";

private:
    void run() override;
    void load();
    void save() const;

    mutable juce::CriticalSection lock;
    std::vector<ScanEntry> results;
    juce::StringArray extraFolders;
    juce::String currentName;
    std::atomic<float> progress { 0 };
    bool scanAll = false;
};
