#pragma once

#include <aether/reflection/DataNode.h>

#include <optional>
#include <string>
#include <string_view>

// The text format of scenes and (later) prefabs: a strict subset of YAML 1.2 that the engine writes and reads
// itself. Every file the engine writes is valid YAML, so other tools can read it too.
//
// Supported: block maps and sequences indented with spaces, flow sequences ([1, 2, 3]), the empty map {},
// plain, "double-quoted" and 'single-quoted' scalars, ~ and null, and # comments. Not supported (an error
// with the line number): tabs for indentation, anchors and aliases, tags, multi-line scalars, flow maps with
// content, and several documents in one file. Unresolved Git conflict markers are reported as such.
//
// The writer is deterministic: the same DataNode always gives the same bytes, with "\n" line endings, two
// spaces per level and a final newline.

namespace aether::refl
{

struct YamlError
{
    u32 line = 0; // 1-based
    std::string message;
};

// `root` must be a map. `headerComment` is written first, each line prefixed with "# ".
std::string WriteYaml(const DataNode& root, std::string_view headerComment = {});

// Parses a document whose root is a map.
std::optional<DataNode> ParseYaml(std::string_view text, YamlError* error = nullptr);

} // namespace aether::refl
