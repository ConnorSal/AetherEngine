#include "Panels.h"

namespace aether::editor
{

void ConsolePanel::Draw()
{
    if (!ImGui::Begin(kConsoleWindow))
    {
        ImGui::End();
        return;
    }
    RingBufferLogSink* log = m_editor.m_services.log.get();
    if (!log)
    {
        ImGui::TextDisabled("No log.");
        ImGui::End();
        return;
    }
    if (const u64 changes = log->GetChangeCount(); changes != m_seenChanges)
    {
        m_entries = log->Snapshot();
        m_seenChanges = changes;
    }

    usize infos = 0;
    usize warnings = 0;
    usize errors = 0;
    for (const RingBufferLogSink::Entry& entry : m_entries)
    {
        if (entry.level >= LogLevel::Error)
        {
            ++errors;
        }
        else if (entry.level == LogLevel::Warn)
        {
            ++warnings;
        }
        else
        {
            ++infos;
        }
    }

    if (ImGui::Button("Clear"))
    {
        log->Clear();
    }
    ImGui::SameLine();
    char label[64];
    std::snprintf(label, sizeof(label), "Info %zu###info", infos);
    ImGui::Checkbox(label, &m_showInfo);
    ImGui::SameLine();
    std::snprintf(label, sizeof(label), "Warnings %zu###warnings", warnings);
    ImGui::Checkbox(label, &m_showWarnings);
    ImGui::SameLine();
    std::snprintf(label, sizeof(label), "Errors %zu###errors", errors);
    ImGui::Checkbox(label, &m_showErrors);
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &m_autoScroll);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Filter").x - ImGui::GetStyle().ItemSpacing.x);
    m_filter.Draw("Filter");
    ImGui::Separator();

    ImGui::BeginChild("Lines", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);
    // Only the lines that pass the filters, so the clipper can skip the rest.
    std::vector<const RingBufferLogSink::Entry*> visible;
    visible.reserve(m_entries.size());
    for (const RingBufferLogSink::Entry& entry : m_entries)
    {
        const bool shown = entry.level >= LogLevel::Error  ? m_showErrors
                           : entry.level == LogLevel::Warn ? m_showWarnings
                                                           : m_showInfo;
        if (shown && (!m_filter.IsActive() || m_filter.PassFilter(entry.text.c_str()) ||
                      m_filter.PassFilter(entry.category.c_str())))
        {
            visible.push_back(&entry);
        }
    }
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            const RingBufferLogSink::Entry& entry = *visible[static_cast<usize>(i)];
            ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
            if (entry.level >= LogLevel::Error)
            {
                color = ImVec4(1.0f, 0.42f, 0.4f, 1.0f);
            }
            else if (entry.level == LogLevel::Warn)
            {
                color = ImVec4(1.0f, 0.82f, 0.35f, 1.0f);
            }
            else if (entry.level <= LogLevel::Debug)
            {
                color = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
            }
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::Text("[%s] %s", entry.category.c_str(), entry.text.c_str());
            ImGui::PopStyleColor();
        }
    }
    if (m_autoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f)
    {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace aether::editor
