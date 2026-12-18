#include <aether/core/Assert.h>
#include <aether/core/LogSinks.h>
#include <aether/platform/FileSystem.h>
#include <aether/runtime/Application.h>

#include <algorithm>

namespace aether
{
namespace
{

constexpr std::string_view kLogCategory = "App";
constexpr u32 kMinimizedWaitMs = 50;

std::string ExpandName(std::string pattern, std::string_view name)
{
    constexpr std::string_view token = "{name}";
    for (size_t pos = pattern.find(token); pos != std::string::npos; pos = pattern.find(token, pos))
    {
        pattern.replace(pos, token.size(), name);
        pos += name.size();
    }
    return pattern;
}

std::optional<LogLevel> ParseLogLevel(std::string_view text)
{
    constexpr std::pair<std::string_view, LogLevel> levels[] = {
        {"trace", LogLevel::Trace}, {"debug", LogLevel::Debug}, {"info", LogLevel::Info},
        {"warn", LogLevel::Warn},   {"error", LogLevel::Error}, {"off", LogLevel::Off},
    };
    for (const auto& [label, level] : levels)
    {
        if (text == label)
        {
            return level;
        }
    }
    return std::nullopt;
}

} // namespace

void ApplyCommandLine(ApplicationDesc& desc, const CommandLine& commandLine)
{
    if (const auto frames = commandLine.GetInt("max-frames"); frames && *frames > 0)
    {
        desc.maxFrames = static_cast<u64>(*frames);
    }
    if (const auto level = commandLine.GetValue("log-level"))
    {
        if (const auto parsed = ParseLogLevel(*level))
        {
            desc.logLevel = *parsed;
        }
    }
}

Application::Application(ApplicationDesc desc)
    : m_desc(std::move(desc))
{
    AE_ASSERT_MSG(m_desc.fixedTimestep > 0.0, "fixedTimestep must be positive, got {}", m_desc.fixedTimestep);
}

Application::~Application()
{
    Shutdown();
}

int Application::Run()
{
    if (!Initialize())
    {
        Shutdown();
        return 1;
    }

    m_running = true;
    m_frameClock.Reset();
    m_runClock.Reset();

    while (m_running)
    {
        Tick();
    }

    AE_LOG_INFO(kLogCategory, "Main loop ended after {} frames ({:.2f} s)", m_timing.frameIndex,
                m_timing.totalSeconds);
    Shutdown();
    return m_exitCode;
}

void Application::RequestQuit(int exitCode)
{
    m_exitCode = exitCode;
    m_running = false;
}

bool Application::Initialize()
{
    SetupLogging();
    AE_LOG_INFO(kLogCategory, "Starting {}", m_desc.name);

    m_platform = CreatePlatform();
    PlatformDesc platformDesc;
    platformDesc.appName = m_desc.name;
    if (!m_platform->Initialize(platformDesc))
    {
        return false;
    }

    if (m_desc.window.title.empty())
    {
        m_desc.window.title = m_desc.name;
    }
    m_window = m_platform->OpenWindow(m_desc.window);
    if (!m_window)
    {
        return false;
    }

    if (!OnInit())
    {
        AE_LOG_ERROR(kLogCategory, "OnInit failed");
        return false;
    }
    m_appInitialized = true;
    return true;
}

void Application::Shutdown()
{
    if (m_platform)
    {
        if (m_appInitialized)
        {
            OnShutdown();
            m_appInitialized = false;
        }
        m_window.reset();
        m_platform->Shutdown();
        m_platform.reset();
        AE_LOG_INFO(kLogCategory, "Shut down {}", m_desc.name);
    }

    for (const auto& sink : m_logSinks)
    {
        sink->Flush();
        log::RemoveSink(sink.get());
    }
    m_logSinks.clear();
}

void Application::SetupLogging()
{
    log::SetLevel(m_desc.logLevel);

    m_logSinks.push_back(std::make_shared<ConsoleLogSink>());
    if (!m_desc.logFile.empty())
    {
        const fs::Path path = fs::GetExecutableDirectory() / ExpandName(m_desc.logFile, m_desc.name);
        auto fileSink = std::make_shared<FileLogSink>(path);
        if (fileSink->IsOpen())
        {
            m_logSinks.push_back(std::move(fileSink));
        }
    }
    for (const auto& sink : m_logSinks)
    {
        log::AddSink(sink);
    }
}

void Application::ProcessEvents()
{
    m_events.clear();
    m_platform->PollEvents(m_events);

    for (const Event& event : m_events)
    {
        switch (event.type)
        {
        case EventType::Quit:
            RequestQuit();
            break;
        case EventType::WindowCloseRequested:
            if (event.window == m_window->GetId())
            {
                OnCloseRequested();
            }
            break;
        case EventType::WindowMinimized:
            m_minimized = true;
            break;
        case EventType::WindowRestored:
            m_minimized = false;
            break;
        case EventType::WindowPixelSizeChanged:
            AE_LOG_DEBUG(kLogCategory, "Window pixel size is now {}x{}", event.width, event.height);
            break;
        default:
            break;
        }
        OnEvent(event);
    }
}

void Application::Tick()
{
    ProcessEvents();
    if (!m_running)
    {
        return;
    }

    if (m_minimized)
    {
        // Nothing to draw: sleep until something happens and don't let the idle time count as a frame.
        m_platform->WaitForEvents(kMinimizedWaitMs);
        m_frameClock.Reset();
        return;
    }

    const f64 dt = std::min(m_frameClock.Restart(), m_desc.maxFrameTime);
    m_timing.deltaSeconds = dt;
    m_timing.totalSeconds = m_runClock.ElapsedSeconds();

    m_fixedAccumulator += dt;
    while (m_fixedAccumulator >= m_desc.fixedTimestep)
    {
        OnFixedUpdate(m_desc.fixedTimestep);
        m_fixedAccumulator -= m_desc.fixedTimestep;
    }
    m_timing.fixedAlpha = m_fixedAccumulator / m_desc.fixedTimestep;

    OnUpdate(dt);
    OnRender();

    if (m_desc.maxFps != 0)
    {
        const f64 frameBudget = 1.0 / static_cast<f64>(m_desc.maxFps);
        const f64 spent = m_frameClock.ElapsedSeconds();
        if (spent < frameBudget)
        {
            SleepForMilliseconds(static_cast<u32>((frameBudget - spent) * 1000.0));
        }
    }

    ++m_timing.frameIndex;
    if (m_desc.maxFrames != 0 && m_timing.frameIndex >= m_desc.maxFrames)
    {
        AE_LOG_INFO(kLogCategory, "Reached --max-frames {}", m_desc.maxFrames);
        RequestQuit();
    }
}

} // namespace aether
