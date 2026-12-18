#pragma once

#include <aether/core/Log.h>
#include <aether/platform/Clock.h>
#include <aether/platform/Platform.h>
#include <aether/runtime/CommandLine.h>

#include <memory>
#include <string>
#include <vector>

namespace aether
{

struct ApplicationDesc
{
    std::string name = "AetherApp";
    WindowDesc window;

    // Fixed timestep for OnFixedUpdate (physics, later). 60 Hz by default.
    f64 fixedTimestep = 1.0 / 60.0;
    // Frame times above this are clamped so a breakpoint or a hitch does not cause a spiral of fixed steps.
    f64 maxFrameTime = 0.25;

    // Caps the frame rate by sleeping (0 = uncapped). Until the renderer presents with vsync (milestone 2)
    // this keeps an empty loop from spinning a CPU core.
    u32 maxFps = 0;

    // Stop after this many frames (0 = run until closed). Set from --max-frames for smoke tests.
    u64 maxFrames = 0;

    // Log file, relative to the executable folder. Empty disables the file sink.
    std::string logFile = "Logs/{name}.log";
    LogLevel logLevel =
#if defined(AE_BUILD_DEBUG)
        LogLevel::Trace;
#else
        LogLevel::Info;
#endif
};

struct FrameTiming
{
    u64 frameIndex = 0;
    f64 deltaSeconds = 0.0; // clamped time since the previous frame
    f64 totalSeconds = 0.0; // time since Run() started
    f64 fixedAlpha = 0.0;   // how far we are between two fixed steps, for interpolation (0..1)
};

// Owns the platform, the main window and the main loop. Derive from it and override the hooks.
//
// Each frame: poll events -> zero or more OnFixedUpdate(fixedDt) -> OnUpdate(dt) -> OnRender().
// When the window is minimized the loop idles and skips update and render.
class Application
{
public:
    explicit Application(ApplicationDesc desc);
    virtual ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    // Initializes everything, runs the loop until RequestQuit() or the window closes, shuts down.
    // Returns the process exit code.
    int Run();

    void RequestQuit(int exitCode = 0);

    IPlatform& GetPlatform() { return *m_platform; }
    IWindow& GetWindow() { return *m_window; }
    const ApplicationDesc& GetDesc() const { return m_desc; }
    const FrameTiming& GetTiming() const { return m_timing; }

protected:
    // Return false to abort startup.
    virtual bool OnInit() { return true; }
    virtual void OnShutdown() {}
    virtual void OnFixedUpdate(f64 /*fixedDt*/) {}
    virtual void OnUpdate(f64 /*dt*/) {}
    virtual void OnRender() {}
    virtual void OnEvent(const Event& /*event*/) {}

    // Default: quit when the main window's close button is pressed.
    virtual void OnCloseRequested() { RequestQuit(); }

private:
    bool Initialize();
    void Shutdown();
    void SetupLogging();
    void ProcessEvents();
    void Tick();

    ApplicationDesc m_desc;
    std::unique_ptr<IPlatform> m_platform;
    std::unique_ptr<IWindow> m_window;
    std::vector<Event> m_events;
    std::vector<std::shared_ptr<ILogSink>> m_logSinks;

    FrameTiming m_timing;
    Clock m_frameClock;
    Clock m_runClock;
    f64 m_fixedAccumulator = 0.0;

    bool m_appInitialized = false;
    bool m_running = false;
    bool m_minimized = false;
    int m_exitCode = 0;
};

// Applies the standard command-line switches (--max-frames N, --log-level trace|debug|info|warn|error)
// to a description.
void ApplyCommandLine(ApplicationDesc& desc, const CommandLine& commandLine);

} // namespace aether
