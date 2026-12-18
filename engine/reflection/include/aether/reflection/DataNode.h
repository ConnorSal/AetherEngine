#pragma once

#include <aether/core/Types.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aether::refl
{

// A format-neutral tree of saved data: scalars, sequences and maps (maps keep their insertion order, so a
// file is written in the order the data was built). The serializer turns reflected objects into DataNodes and
// back; Yaml.h turns DataNodes into text and back.
class DataNode
{
public:
    enum class Kind : u8
    {
        Null,
        Scalar,
        Sequence,
        Map,
    };

    // Plain scalars are written exactly as they are (numbers, booleans, IDs, enum names). String scalars hold
    // arbitrary text: the writer quotes them when the text could be mistaken for something else.
    enum class ScalarStyle : u8
    {
        Plain,
        String,
    };

    DataNode() = default;

    static DataNode MakeScalar(std::string_view text);
    static DataNode MakeString(std::string_view text);
    static DataNode MakeSequence(bool flow = false);
    static DataNode MakeMap();

    Kind GetKind() const { return m_kind; }
    bool IsNull() const { return m_kind == Kind::Null; }
    bool IsScalar() const { return m_kind == Kind::Scalar; }
    bool IsSequence() const { return m_kind == Kind::Sequence; }
    bool IsMap() const { return m_kind == Kind::Map; }

    // Scalars.
    const std::string& Text() const { return m_text; }
    ScalarStyle Style() const { return m_style; }
    std::optional<bool> AsBool() const;
    std::optional<i64> AsInt() const;
    std::optional<f64> AsFloat() const; // also .inf, -.inf and .nan

    // Sequences and maps.
    usize Size() const { return m_children.size(); }
    bool Empty() const { return m_children.empty(); }
    DataNode& At(usize index) { return m_children[index]; }
    const DataNode& At(usize index) const { return m_children[index]; }
    DataNode& Append(DataNode value);

    // Sequences written on one line, such as [1, 0, 0].
    bool IsFlow() const { return m_flow; }
    void SetFlow(bool flow) { m_flow = flow; }

    // Maps.
    const std::string& KeyAt(usize index) const { return m_keys[index]; }
    DataNode* Find(std::string_view key);
    const DataNode* Find(std::string_view key) const;
    // Replaces the value of an existing key or appends a new entry.
    DataNode& Set(std::string_view key, DataNode value);
    bool Remove(std::string_view key);

    // Line in the source text this node came from (1-based, 0 when built in code), for error messages.
    u32 Line() const { return m_line; }
    void SetLine(u32 line) { m_line = line; }

    friend bool operator==(const DataNode& a, const DataNode& b);

private:
    Kind m_kind = Kind::Null;
    ScalarStyle m_style = ScalarStyle::Plain;
    bool m_flow = false;
    u32 m_line = 0;
    std::string m_text;
    std::vector<DataNode> m_children;
    std::vector<std::string> m_keys; // maps only, parallel to m_children
};

// Shortest text that reads back as exactly the same float ("0.1", "1", "-2.5e-07").
std::string FormatFloat(f32 value);

} // namespace aether::refl
