// Milestone 1 sample: opens a window, runs the main loop with fixed and variable updates and logs timing.
#include <aether/math/Math.h>
#include <aether/runtime/Application.h>

namespace
{

using namespace aether;

class HelloWindowApp final : public Application
{
public:
    using Application::Application;

protected:
    bool OnInit() override
    {
        const Extent2D size = GetWindow().GetPixelSize();
        AE_LOG_INFO("Hello", "Hello from AetherEngine. Back buffer would be {}x{}", size.width, size.height);
        return true;
    }

    void OnFixedUpdate(f64 fixedDt) override
    {
        // Stand-in for physics: spin an object at 90 degrees per second on the fixed timestep.
        m_angle += math::ToRadians(90.0f) * static_cast<f32>(fixedDt);
        ++m_fixedSteps;
    }

    void OnUpdate(f64 dt) override
    {
        m_secondTimer += dt;
        ++m_framesThisSecond;
        if (m_secondTimer >= 1.0)
        {
            const Quat rotation = Quat::FromAxisAngle(Vec3::Up(), m_angle);
            const Vec3 forward = rotation * Vec3::Forward();
            AE_LOG_INFO("Hello", "{} fps, {} fixed steps, forward = ({:.2f}, {:.2f}, {:.2f})",
                        m_framesThisSecond, m_fixedSteps, forward.x, forward.y, forward.z);
            m_secondTimer = 0.0;
            m_framesThisSecond = 0;
            m_fixedSteps = 0;
        }
    }

    void OnEvent(const Event& event) override
    {
        if (event.type == EventType::WindowResized)
        {
            AE_LOG_INFO("Hello", "Window resized to {}x{}", event.width, event.height);
        }
    }

private:
    f32 m_angle = 0.0f;
    f64 m_secondTimer = 0.0;
    u32 m_framesThisSecond = 0;
    u32 m_fixedSteps = 0;
};

} // namespace

int main(int argc, char** argv)
{
    ApplicationDesc desc;
    desc.name = "HelloWindow";
    desc.window.title = "AetherEngine - Hello Window";
    desc.maxFps = 120;
    ApplyCommandLine(desc, CommandLine(argc, argv));

    HelloWindowApp app(std::move(desc));
    return app.Run();
}
