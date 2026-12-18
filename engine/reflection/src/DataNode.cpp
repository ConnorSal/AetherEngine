#include <aether/reflection/DataNode.h>

#include <charconv>
#include <cmath>
#include <limits>

namespace aether::refl
{

DataNode DataNode::MakeScalar(std::string_view text)
{
    DataNode node;
    node.m_kind = Kind::Scalar;
    node.m_style = ScalarStyle::Plain;
    node.m_text = std::string(text);
    return node;
}

DataNode DataNode::MakeString(std::string_view text)
{
    DataNode node = MakeScalar(text);
    node.m_style = ScalarStyle::String;
    return node;
}

DataNode DataNode::MakeSequence(bool flow)
{
    DataNode node;
    node.m_kind = Kind::Sequence;
    node.m_flow = flow;
    return node;
}

DataNode DataNode::MakeMap()
{
    DataNode node;
    node.m_kind = Kind::Map;
    return node;
}

std::optional<bool> DataNode::AsBool() const
{
    if (m_kind != Kind::Scalar)
    {
        return std::nullopt;
    }
    if (m_text == "true")
    {
        return true;
    }
    if (m_text == "false")
    {
        return false;
    }
    return std::nullopt;
}

std::optional<i64> DataNode::AsInt() const
{
    if (m_kind != Kind::Scalar || m_text.empty())
    {
        return std::nullopt;
    }
    const char* first = m_text.data();
    const char* last = first + m_text.size();
    if (*first == '+')
    {
        ++first;
    }
    i64 value = 0;
    const auto [end, error] = std::from_chars(first, last, value);
    if (error != std::errc{} || end != last)
    {
        return std::nullopt;
    }
    return value;
}

std::optional<f64> DataNode::AsFloat() const
{
    if (m_kind != Kind::Scalar || m_text.empty())
    {
        return std::nullopt;
    }
    if (m_text == ".inf" || m_text == "+.inf")
    {
        return std::numeric_limits<f64>::infinity();
    }
    if (m_text == "-.inf")
    {
        return -std::numeric_limits<f64>::infinity();
    }
    if (m_text == ".nan")
    {
        return std::numeric_limits<f64>::quiet_NaN();
    }
    const char* first = m_text.data();
    const char* last = first + m_text.size();
    if (*first == '+')
    {
        ++first;
    }
    f64 value = 0.0;
    const auto [end, error] = std::from_chars(first, last, value);
    if (error != std::errc{} || end != last)
    {
        return std::nullopt;
    }
    return value;
}

DataNode& DataNode::Append(DataNode value)
{
    if (m_kind == Kind::Null)
    {
        m_kind = Kind::Sequence;
    }
    m_children.push_back(std::move(value));
    return m_children.back();
}

DataNode* DataNode::Find(std::string_view key)
{
    for (usize i = 0; i < m_keys.size(); ++i)
    {
        if (m_keys[i] == key)
        {
            return &m_children[i];
        }
    }
    return nullptr;
}

const DataNode* DataNode::Find(std::string_view key) const
{
    return const_cast<DataNode*>(this)->Find(key);
}

DataNode& DataNode::Set(std::string_view key, DataNode value)
{
    if (m_kind == Kind::Null)
    {
        m_kind = Kind::Map;
    }
    if (DataNode* existing = Find(key))
    {
        *existing = std::move(value);
        return *existing;
    }
    m_keys.emplace_back(key);
    m_children.push_back(std::move(value));
    return m_children.back();
}

bool DataNode::Remove(std::string_view key)
{
    for (usize i = 0; i < m_keys.size(); ++i)
    {
        if (m_keys[i] == key)
        {
            m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(i));
            m_children.erase(m_children.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

bool operator==(const DataNode& a, const DataNode& b)
{
    // Style, flow and line are presentation; equality compares content.
    return a.m_kind == b.m_kind && a.m_text == b.m_text && a.m_keys == b.m_keys &&
           a.m_children == b.m_children;
}

std::string FormatFloat(f32 value)
{
    if (std::isnan(value))
    {
        return ".nan";
    }
    if (std::isinf(value))
    {
        return value > 0.0f ? ".inf" : "-.inf";
    }
    if (value == 0.0f)
    {
        return "0"; // also turns -0 into 0, so files don't flip between the two
    }
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

} // namespace aether::refl
