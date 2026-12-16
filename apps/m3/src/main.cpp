#include "M3Theme.h"
#include "MainComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cstdint>

#if JUCE_WINDOWS
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
#endif

namespace
{

/**
    Grows the whole UI at one fixed ratio with the window (ADR 0071): the
    main component is laid out at a reference size and scaled by a single
    transform, so a bigger window shows the same layout bigger instead of
    spreading the controls apart. The aspect ratio still adapts (the scale
    follows the tighter of width and height).
*/
class ScaledContent final : public juce::Component
{
public:
    ScaledContent()
    {
        addAndMakeVisible (main);
        setSize (main.getWidth(), main.getHeight());
    }

    phree::m3::MainComponent& component() noexcept { return main; }

    void resized() override
    {
        // The layout is always computed at the design size and never again:
        // a window of any size or shape shows exactly the same arrangement,
        // scaled as one picture and centred (the spare edge is background).
        constexpr int designWidth = 1760, designHeight = 990;
        const float scale = std::max (0.1f, std::min ((float) getWidth() / (float) designWidth,
                                                      (float) getHeight() / (float) designHeight));
        const float x = ((float) getWidth() - designWidth * scale) * 0.5f;
        const float y = ((float) getHeight() - designHeight * scale) * 0.5f;

        main.setBounds (0, 0, designWidth, designHeight);
        main.setTransform (juce::AffineTransform::scale (scale).translated (x, y));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (phree::m3::theme::backgroundTop);
    }

    bool keyPressed (const juce::KeyPress& key) override { return main.keyPressed (key); }
    bool keyStateChanged (bool isDown) override { return main.keyStateChanged (isDown); }

private:
    phree::m3::MainComponent main;
};

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (const juce::String& name)
        : DocumentWindow (name, phree::m3::theme::backgroundTop,
                          DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        auto* scaled = new ScaledContent();
        content = &scaled->component();
        setContentOwned (scaled, true);
        setResizable (true, true);
        // The maximum has to allow a full 4K work area: opening at the screen
        // size must not be clamped back to a small window.
        setResizeLimits (1080, 608, 3840, 2160);

        // Fixed aspect ratio (ADR 0071): resizing scales the UI as one piece
        // instead of moving buttons around. A maximised window may still
        // differ slightly from 16:9; the layout absorbs that.
        getConstrainer()->setFixedAspectRatio (1760.0 / 990.0);

        centreWithSize (getWidth(), getHeight());
        setVisible (true);

       #if JUCE_WINDOWS
        // Open maximised, every time. The native maximise is used instead of
        // setBounds(userArea): JUCE sizes the *client* area, so a work-area
        // bound pushes the native title bar past the bottom of the screen.
        // SW_MAXIMIZE asks Windows to fit the frame into the work area, which
        // keeps the taskbar visible and the last row of controls on screen.
        if (auto* handle = getWindowHandle())
            ShowWindow (static_cast<HWND> (handle), SW_MAXIMIZE);
       #endif
    }

    // Keyboard focus can rest on the window itself (at start-up, after a popup
    // menu or a dialog closes). JUCE then never offers the key to the content,
    // so SPACE / CTRL+Z / DELETE would silently do nothing: forward them.
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (auto* inner = getContentComponent())
            return inner->keyPressed (key);

        return DocumentWindow::keyPressed (key);
    }

    bool keyStateChanged (bool isDown) override
    {
        if (auto* inner = getContentComponent())
            return inner->keyStateChanged (isDown);

        return DocumentWindow::keyStateChanged (isDown);
    }

    /// The one quit path (window X, Alt+F4, Windows' own close). The content
    /// asks about unsaved edits and calls quit() itself only when it is safe
    /// to; with nothing unsaved it quits at once, as it always did.
    void requestAppQuit()
    {
        if (content != nullptr)
        {
            content->requestQuit ([] { juce::JUCEApplication::getInstance()->quit(); });
            return;
        }

        juce::JUCEApplication::getInstance()->quit();
    }

    void closeButtonPressed() override { requestAppQuit(); }

    void openFromShell (const juce::File& file)
    {
        if (content != nullptr)
            content->openFromShell (file);

        // Bring the running window forward: the user just asked for it.
        if (isMinimised())
            setMinimised (false);

        toFront (true);
    }

private:
    phree::m3::MainComponent* content = nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class PhreeDawApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "PhreeDaw M3"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    /// The window is one instance: opening a .phd while PhreeDaw runs hands the
    /// file to it (anotherInstanceStarted). The command-line modes (plugin
    /// host and scan children, renders, snapshots) all start with "--" and
    /// run as instances of their own.
    bool moreThanOneInstanceAllowed() override
    {
        const auto args = getCommandLineParameterArray();
        return ! args.isEmpty() && args[0].startsWith ("--");
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (mainWindow == nullptr)
            return;

        if (const auto file = projectArgument (juce::StringArray::fromTokens (commandLine, true)); file != juce::File())
            mainWindow->openFromShell (file);
        else
            mainWindow->toFront (true);
    }

    /// The project Windows passes when a .phd (or a project folder) is opened
    /// with PhreeDaw; none for the "--" modes.
    static juce::File projectArgument (juce::StringArray args)
    {
        for (auto& arg : args)
            arg = arg.unquoted();

        args.removeEmptyStrings();

        if (args.isEmpty() || args[0].startsWith ("--") || ! juce::File::isAbsolutePath (args[0]))
            return {};

        const juce::File file (args[0]);
        return file.exists() ? file : juce::File();
    }

    void initialise (const juce::String&) override
    {
        // The interface language is decided before anything is built: every
        // TRANS() is resolved when its component is constructed (ADR 0118).
        phree::m3::MainComponent::applySavedInterfaceLanguage();

        // Child-process plugin probe (ADR 0027) and sandbox host (ADR 0029):
        // no main window, no shared state.
        const auto args = getCommandLineParameterArray();

        if (args.size() >= 2 && args[0] == "--plugin-host")
        {
            // args[2]: the DAW window that owns the editor (0 when headless).
            const auto owner = args.size() >= 3
                                   ? static_cast<std::uintptr_t> (args[2].getLargeIntValue())
                                   : std::uintptr_t { 0 };
            phree::m3::startPluginHost (args[1], owner);
            return;
        }

        if (args.size() >= 2 && args[0] == "--render-plugin")
        {
            setApplicationReturnValue (phree::m3::PluginRack::runRenderSmoke (args[1]));
            quit();
            return;
        }

        if (args.size() >= 2 && args[0] == "--render-effect")
        {
            // Insert effect through the bridge's input ring (ADR 0041).
            setApplicationReturnValue (phree::m3::PluginRack::runRenderEffect (args[1]));
            quit();
            return;
        }

        if (args.size() >= 2 && args[0] == "--render-plugin-crash")
        {
            // Same smoke, but the host process kills itself mid-render: the
            // DAW must survive with a silent track and a health report.
            setApplicationReturnValue (phree::m3::PluginRack::runRenderSmoke (args[1], 16));
            quit();
            return;
        }

        if (args.size() >= 1 && args[0] == "--plugin-matrix")
        {
            // Every scanned instrument through the sandbox smoke, one child
            // process each; prints a per-plugin verdict and a summary.
            const auto list = args.size() >= 2 ? juce::File (args[1]) : juce::File();
            setApplicationReturnValue (phree::m3::PluginRack::runPluginMatrix (list));
            quit();
            return;
        }

        if (args.size() >= 2 && args[0] == "--scan-vst3")
        {
            setApplicationReturnValue (phree::m3::PluginRack::runScanChild (args[1]));
            quit();
            return;
        }

        if (args.size() >= 2 && args[0] == "--ui-snapshot")
        {
            // args[1]: output folder; args[2]: optional project to show. The
            // component is never put on screen. The delay lets it finish the
            // work it defers to the message loop after construction.
            snapshotSource = std::make_unique<phree::m3::MainComponent>();
            const juce::File folder (args[1]);
            const auto project = args.size() >= 3 ? juce::File (args[2]) : juce::File();

            juce::Timer::callAfterDelay (1500, [this, folder, project]
            {
                snapshotSource->writeUiSnapshots (folder, project);
                snapshotSource.reset();
                quit();
            });
            return;
        }

        if (args.size() >= 3 && args[0] == "--export-mix")
        {
            // args[1]: project, args[2]: output file. Like --ui-snapshot, the
            // component is never shown; it renders once the message loop ran.
            snapshotSource = std::make_unique<phree::m3::MainComponent>();
            const juce::File project (args[1]);
            const juce::File output (args[2]);

            juce::Timer::callAfterDelay (1500, [this, project, output]
            {
                // A GUI process has no console: the status line goes next to the file.
                const auto status = snapshotSource->exportHeadless (project, output);
                (void) output.withFileExtension ("log").replaceWithText (status);
                snapshotSource.reset();
                quit();
            });
            return;
        }

        mainWindow = std::make_unique<MainWindow> (getApplicationName());

        // Started by a double-click on a project: open it once the window is up.
        if (const auto file = projectArgument (getCommandLineParameterArray()); file != juce::File())
            juce::MessageManager::callAsync ([this, file]
            {
                if (mainWindow != nullptr)
                    mainWindow->openFromShell (file);
            });
    }

    void shutdown() override
    {
        phree::m3::stopPluginHost();
        mainWindow.reset();
    }

    void systemRequestedQuit() override
    {
        // Alt+F4 and a Windows session end land here, not in the window. Ask
        // about unsaved edits first; the headless modes have no window and
        // never prompt.
        if (mainWindow != nullptr)
        {
            mainWindow->requestAppQuit();
            return;
        }

        quit();
    }

private:
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<phree::m3::MainComponent> snapshotSource;
};

} // namespace

START_JUCE_APPLICATION (PhreeDawApplication)
