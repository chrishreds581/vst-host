#include "Diagnostics.h"
#include "ui/MainComponent.h"
#include <cstdlib>
using namespace juce;

class HostApplication final : public JUCEApplication
{
public:
    const String getApplicationName() override      { return AppInfo::name; }
    const String getApplicationVersion() override   { return VSTHOST_VERSION; }
    bool moreThanOneInstanceAllowed() override
    {
        // Child processes must be allowed to run beside the app that started them.
        const auto args = getCommandLineParameterArray();
        return args.contains (PluginScanner::workerFlag) || args.contains (SelfTest::flag);
    }

    void initialise (const String&) override
    {
        auto args = getCommandLineParameterArray();
        for (auto& a : args) a = a.unquoted();

        // _Exit: the result is already on disk, and some plugins crash in their static destructors.
        if (PluginScanner::runWorkerIfRequested (args)) std::_Exit (0);

        if (args.contains (SelfTest::flag))
        {
            MessageManager::callAsync ([args]
            {
                int code = 0;
                SelfTest::runIfRequested (args, code);
                std::_Exit (code);
            });
            return;
        }

        diagnostics = std::make_unique<Diagnostics>();
        const bool crashed = diagnostics->previousRunCrashed();
        const auto file = fileFrom (args);

        // macOS and iOS ask the user for microphone access before any interface input can be heard.
        RuntimePermissions::request (RuntimePermissions::recordAudio, [this, file, crashed] (bool granted)
        {
            if (! granted) Logger::writeToLog ("Audio input permission was denied");
            window = std::make_unique<MainWindow> (file, crashed);
        });
    }

    void anotherInstanceStarted (const String& commandLine) override
    {
        if (window == nullptr) return;
        window->toFront (true);
        auto args = StringArray::fromTokens (commandLine, true);
        for (auto& a : args) a = a.unquoted();
        if (const auto f = fileFrom (args); f.exists()) window->content().openFile (f);
    }

    void systemRequestedQuit() override     { quit(); }
    void shutdown() override                { window.reset(); diagnostics.reset(); }

private:
    static File fileFrom (const StringArray& args)
    {
        for (const auto& a : args)
            if (! a.startsWith ("-"))
                if (auto f = File::getCurrentWorkingDirectory().getChildFile (a); f.exists() && f.hasFileExtension ("vst3;vsthost")) return f;
        return {};
    }

    struct MainWindow final : DocumentWindow
    {
        MainWindow (const File& f, bool crashed) : DocumentWindow (AppInfo::name, Palette::background, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (f, crashed), true);
            setResizable (true, false);
            setResizeLimits (760, 520, 1600, 1400);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
        MainComponent& content() { return *static_cast<MainComponent*> (getContentComponent()); }
    };

    std::unique_ptr<Diagnostics> diagnostics;
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (HostApplication)
