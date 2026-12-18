#pragma once

#include <aether/runtime/Application.h>

namespace aether::editor
{

class EditorApp final : public Application
{
public:
    explicit EditorApp(ApplicationDesc desc);

protected:
    bool OnInit() override;
    void OnUpdate(f64 dt) override;
    void OnShutdown() override;

private:
    f64 m_titleTimer = 0.0;
    u64 m_framesSinceTitle = 0;
};

} // namespace aether::editor
