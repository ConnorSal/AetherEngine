#include <aether/editor/Selection.h>

#include <algorithm>

namespace aether::editor
{

void Selection::Clear()
{
    if (!m_ids.empty())
    {
        m_ids.clear();
        ++m_version;
    }
}

void Selection::Set(EntityId id)
{
    m_ids.clear();
    if (id)
    {
        m_ids.push_back(id);
    }
    ++m_version;
}

void Selection::Set(std::span<const EntityId> ids)
{
    m_ids.clear();
    for (const EntityId id : ids)
    {
        if (id && !Contains(id))
        {
            m_ids.push_back(id);
        }
    }
    ++m_version;
}

void Selection::Add(EntityId id)
{
    if (!id)
    {
        return;
    }
    std::erase(m_ids, id);
    m_ids.push_back(id);
    ++m_version;
}

void Selection::Remove(EntityId id)
{
    if (std::erase(m_ids, id) > 0)
    {
        ++m_version;
    }
}

void Selection::Toggle(EntityId id)
{
    if (Contains(id))
    {
        Remove(id);
    }
    else
    {
        Add(id);
    }
}

bool Selection::Contains(EntityId id) const
{
    return std::find(m_ids.begin(), m_ids.end(), id) != m_ids.end();
}

std::vector<Entity> Selection::Resolve(const Scene& scene) const
{
    std::vector<Entity> result;
    result.reserve(m_ids.size());
    for (const EntityId id : m_ids)
    {
        if (const Entity entity = scene.FindById(id))
        {
            result.push_back(entity);
        }
    }
    return result;
}

void Selection::Prune(const Scene& scene)
{
    if (std::erase_if(m_ids, [&](EntityId id) { return !scene.FindById(id); }) > 0)
    {
        ++m_version;
    }
}

} // namespace aether::editor
