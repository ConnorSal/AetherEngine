#include <aether/reflection/Yaml.h>

#include <format>

namespace aether::refl
{
namespace
{

// ---------------------------------------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------------------------------------

bool IsReservedWord(std::string_view text)
{
    // YAML 1.2 core schema words plus the YAML 1.1 booleans, so other tools never misread a string.
    static constexpr std::string_view kWords[] = {
        "null", "Null", "NULL", "~",  "true", "True", "TRUE", "false", "False", "FALSE", "yes", "Yes", "YES",
        "no",   "No",   "NO",   "on", "On",   "ON",   "off",  "Off",   "OFF",   "y",     "Y",   "n",   "N"};
    for (const std::string_view word : kWords)
    {
        if (text == word)
        {
            return true;
        }
    }
    return false;
}

// True when a string has to be quoted to read back as the same string.
bool NeedsQuotes(std::string_view text)
{
    if (text.empty() || text.front() == ' ' || text.back() == ' ' || IsReservedWord(text))
    {
        return true;
    }
    const char first = text.front();
    if (std::string_view("-?:,[]{}#&*!|>'\"%@`.+").find(first) != std::string_view::npos ||
        (first >= '0' && first <= '9'))
    {
        return true; // indicators, and anything that might read as a number
    }
    if (text.back() == ':')
    {
        return true;
    }
    for (usize i = 0; i < text.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x20 || c == 0x7f)
        {
            return true;
        }
        if (c == ',' || c == '[' || c == ']' || c == '{' || c == '}' || c == '#')
        {
            return true;
        }
        if (c == ':' && i + 1 < text.size() && text[i + 1] == ' ')
        {
            return true;
        }
    }
    return false;
}

void AppendQuoted(std::string& out, std::string_view text)
{
    out += '"';
    for (const char ch : text)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (ch)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20 || c == 0x7f)
            {
                out += std::format("\\x{:02x}", static_cast<unsigned>(c));
            }
            else
            {
                out += ch;
            }
        }
    }
    out += '"';
}

void AppendScalar(std::string& out, const DataNode& node)
{
    if (node.Style() == DataNode::ScalarStyle::String && NeedsQuotes(node.Text()))
    {
        AppendQuoted(out, node.Text());
    }
    else
    {
        out += node.Text();
    }
}

void AppendKey(std::string& out, std::string_view key)
{
    if (NeedsQuotes(key))
    {
        AppendQuoted(out, key);
    }
    else
    {
        out += key;
    }
}

void Indent(std::string& out, u32 indent)
{
    out.append(indent, ' ');
}

void AppendFlow(std::string& out, const DataNode& node)
{
    switch (node.GetKind())
    {
    case DataNode::Kind::Null:
        out += "null";
        break;
    case DataNode::Kind::Scalar:
        AppendScalar(out, node);
        break;
    case DataNode::Kind::Map:
        out += "{}";
        break; // only empty maps are written in flow style
    case DataNode::Kind::Sequence:
        out += '[';
        for (usize i = 0; i < node.Size(); ++i)
        {
            if (i > 0)
            {
                out += ", ";
            }
            AppendFlow(out, node.At(i));
        }
        out += ']';
        break;
    }
}

bool WritesInline(const DataNode& node)
{
    return node.IsNull() || node.IsScalar() || node.Empty() || (node.IsSequence() && node.IsFlow());
}

void WriteMap(std::string& out, const DataNode& map, u32 indent, bool firstOnCurrentLine);
void WriteSequence(std::string& out, const DataNode& sequence, u32 indent);

// Writes what follows "key:" or "-".
void WriteValue(std::string& out, const DataNode& value, u32 childIndent)
{
    if (WritesInline(value))
    {
        out += ' ';
        AppendFlow(out, value);
        out += '\n';
    }
    else if (value.IsMap())
    {
        out += '\n';
        WriteMap(out, value, childIndent, false);
    }
    else
    {
        out += '\n';
        WriteSequence(out, value, childIndent);
    }
}

void WriteMap(std::string& out, const DataNode& map, u32 indent, bool firstOnCurrentLine)
{
    for (usize i = 0; i < map.Size(); ++i)
    {
        if (i > 0 || !firstOnCurrentLine)
        {
            Indent(out, indent);
        }
        AppendKey(out, map.KeyAt(i));
        out += ':';
        WriteValue(out, map.At(i), indent + 2);
    }
}

void WriteSequence(std::string& out, const DataNode& sequence, u32 indent)
{
    for (usize i = 0; i < sequence.Size(); ++i)
    {
        const DataNode& item = sequence.At(i);
        Indent(out, indent);
        out += '-';
        if (item.IsMap() && !item.Empty())
        {
            // "- key: value" with the remaining keys lined up under the first.
            out += ' ';
            WriteMap(out, item, indent + 2, true);
        }
        else
        {
            WriteValue(out, item, indent + 2);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------------------------------------

struct Line
{
    u32 indent = 0;
    std::string content;
    u32 number = 0;
};

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

std::string_view TrimRight(std::string_view text)
{
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
    {
        text.remove_suffix(1);
    }
    return text;
}

std::string_view TrimLeft(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
    {
        text.remove_prefix(1);
    }
    return text;
}

std::string_view Trim(std::string_view text)
{
    return TrimLeft(TrimRight(text));
}

// A quote opens a quoted scalar only where a token starts: "Connor's cube" is a plain scalar.
bool QuoteCanStartAt(std::string_view text, usize i)
{
    if (i == 0)
    {
        return true;
    }
    const char previous = text[i - 1];
    return previous == ' ' || previous == '[' || previous == ',';
}

// Removes a trailing comment: '#' at the start or after a space, outside quotes.
std::string_view StripComment(std::string_view text)
{
    char quote = 0;
    for (usize i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (quote == '"')
        {
            if (c == '\\')
            {
                ++i;
            }
            else if (c == '"')
            {
                quote = 0;
            }
        }
        else if (quote == '\'')
        {
            if (c == '\'')
            {
                if (i + 1 < text.size() && text[i + 1] == '\'')
                {
                    ++i;
                }
                else
                {
                    quote = 0;
                }
            }
        }
        else if ((c == '"' || c == '\'') && QuoteCanStartAt(text, i))
        {
            quote = c;
        }
        else if (c == '#' && (i == 0 || text[i - 1] == ' '))
        {
            return text.substr(0, i);
        }
    }
    return text;
}

// Position of the ':' that separates a key from its value, or npos.
usize FindMapSeparator(std::string_view text)
{
    if (text.empty() || text.front() == '[' || text.front() == '{')
    {
        return std::string_view::npos;
    }
    char quote = 0;
    for (usize i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (quote == '"')
        {
            if (c == '\\')
            {
                ++i;
            }
            else if (c == '"')
            {
                quote = 0;
            }
        }
        else if (quote == '\'')
        {
            if (c == '\'')
            {
                quote = 0;
            }
        }
        else if ((c == '"' || c == '\'') && i == 0)
        {
            quote = c;
        }
        else if (c == ':' && (i + 1 == text.size() || text[i + 1] == ' '))
        {
            return i;
        }
    }
    return std::string_view::npos;
}

void AppendUtf8(std::string& out, u32 codepoint)
{
    if (codepoint < 0x80)
    {
        out += static_cast<char>(codepoint);
    }
    else if (codepoint < 0x800)
    {
        out += static_cast<char>(0xc0 | (codepoint >> 6));
        out += static_cast<char>(0x80 | (codepoint & 0x3f));
    }
    else if (codepoint < 0x10000)
    {
        out += static_cast<char>(0xe0 | (codepoint >> 12));
        out += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (codepoint & 0x3f));
    }
    else
    {
        out += static_cast<char>(0xf0 | (codepoint >> 18));
        out += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (codepoint & 0x3f));
    }
}

class Parser
{
public:
    Parser(std::vector<Line> lines, YamlError* error)
        : m_lines(std::move(lines))
        , m_error(error)
    {
    }

    std::optional<DataNode> ParseDocument()
    {
        if (m_lines.empty())
        {
            return DataNode::MakeMap();
        }
        if (m_lines[0].indent != 0)
        {
            Fail(m_lines[0].number, "the first line must not be indented");
            return std::nullopt;
        }
        if (IsSequenceItem(m_lines[0]))
        {
            Fail(m_lines[0].number, "the document must be a map of 'key: value' lines, not a list");
            return std::nullopt;
        }
        DataNode root;
        if (!ParseMap(0, root))
        {
            return std::nullopt;
        }
        if (m_pos < m_lines.size())
        {
            Fail(m_lines[m_pos].number, "unexpected indentation");
            return std::nullopt;
        }
        return root;
    }

private:
    bool Fail(u32 line, std::string message)
    {
        if (m_error)
        {
            m_error->line = line;
            m_error->message = std::move(message);
        }
        return false;
    }

    static bool IsSequenceItem(const Line& line)
    {
        return line.content == "-" || StartsWith(line.content, "- ");
    }

    bool ParseBlock(u32 indent, DataNode& out)
    {
        return IsSequenceItem(m_lines[m_pos]) ? ParseSequence(indent, out) : ParseMap(indent, out);
    }

    bool ParseMap(u32 indent, DataNode& out)
    {
        out = DataNode::MakeMap();
        out.SetLine(m_lines[m_pos].number);
        while (m_pos < m_lines.size())
        {
            const Line& line = m_lines[m_pos];
            if (line.indent < indent)
            {
                break;
            }
            if (line.indent > indent)
            {
                return Fail(line.number, "unexpected indentation");
            }
            if (IsSequenceItem(line))
            {
                return Fail(line.number, "a list item ('- ') where a 'key: value' line was expected");
            }
            const usize separator = FindMapSeparator(line.content);
            if (separator == std::string_view::npos)
            {
                return Fail(line.number, std::format("expected 'key: value', found '{}'", line.content));
            }
            std::string key;
            if (!ParseKey(Trim(std::string_view(line.content).substr(0, separator)), line.number, key))
            {
                return false;
            }
            if (out.Find(key) != nullptr)
            {
                return Fail(line.number, std::format("the key '{}' appears twice", key));
            }
            const std::string_view rest = Trim(std::string_view(line.content).substr(separator + 1));
            const u32 lineNumber = line.number;
            ++m_pos;

            DataNode value;
            if (rest.empty())
            {
                if (m_pos < m_lines.size() && m_lines[m_pos].indent > indent)
                {
                    if (!ParseBlock(m_lines[m_pos].indent, value))
                    {
                        return false;
                    }
                }
                else if (m_pos < m_lines.size() && m_lines[m_pos].indent == indent &&
                         IsSequenceItem(m_lines[m_pos]))
                {
                    // A list at the same indentation as its key is valid YAML too.
                    if (!ParseSequence(indent, value))
                    {
                        return false;
                    }
                }
            }
            else if (!ParseInline(rest, lineNumber, value))
            {
                return false;
            }
            value.SetLine(lineNumber);
            out.Set(key, std::move(value));
        }
        return true;
    }

    bool ParseSequence(u32 indent, DataNode& out)
    {
        out = DataNode::MakeSequence();
        out.SetLine(m_lines[m_pos].number);
        while (m_pos < m_lines.size() && m_lines[m_pos].indent == indent && IsSequenceItem(m_lines[m_pos]))
        {
            Line& line = m_lines[m_pos];
            const std::string_view afterDash = std::string_view(line.content).substr(1);
            const std::string_view rest = TrimLeft(afterDash);
            const u32 lineNumber = line.number;
            DataNode item;
            if (rest.empty())
            {
                ++m_pos;
                if (m_pos < m_lines.size() && m_lines[m_pos].indent > indent)
                {
                    if (!ParseBlock(m_lines[m_pos].indent, item))
                    {
                        return false;
                    }
                }
            }
            else if (FindMapSeparator(rest) != std::string_view::npos || rest == "-" ||
                     StartsWith(rest, "- "))
            {
                // "- key: value" or "- - item": the rest of the line opens a block at its own column.
                const u32 column = indent + static_cast<u32>(line.content.size() - rest.size());
                line.indent = column;
                line.content = std::string(rest);
                if (!ParseBlock(column, item))
                {
                    return false;
                }
            }
            else
            {
                ++m_pos;
                if (!ParseInline(rest, lineNumber, item))
                {
                    return false;
                }
            }
            item.SetLine(lineNumber);
            out.Append(std::move(item));
        }
        // A non-item line at this indentation belongs to the parent map ("key:\n- a\nnext: 1").
        return true;
    }

    bool ParseKey(std::string_view text, u32 line, std::string& key)
    {
        if (text.empty())
        {
            return Fail(line, "empty key");
        }
        if (text.front() == '"' || text.front() == '\'')
        {
            usize pos = 0;
            if (!ParseQuoted(text, pos, line, key))
            {
                return false;
            }
            if (pos != text.size())
            {
                return Fail(line, "unexpected text after a quoted key");
            }
            return true;
        }
        key = std::string(text);
        return true;
    }

    bool ParseQuoted(std::string_view text, usize& pos, u32 line, std::string& out)
    {
        const char quote = text[pos++];
        while (pos < text.size())
        {
            const char c = text[pos++];
            if (quote == '\'')
            {
                if (c == '\'')
                {
                    if (pos < text.size() && text[pos] == '\'')
                    {
                        out += '\'';
                        ++pos;
                        continue;
                    }
                    return true;
                }
                out += c;
                continue;
            }
            if (c == '"')
            {
                return true;
            }
            if (c != '\\')
            {
                out += c;
                continue;
            }
            if (pos >= text.size())
            {
                break;
            }
            const char escape = text[pos++];
            switch (escape)
            {
            case '"':
                out += '"';
                break;
            case '\\':
                out += '\\';
                break;
            case '/':
                out += '/';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case '0':
                out += '\0';
                break;
            case 'x':
            case 'u':
            case 'U':
            {
                const usize digits = escape == 'x' ? 2 : (escape == 'u' ? 4 : 8);
                if (pos + digits > text.size())
                {
                    return Fail(line, "incomplete escape sequence");
                }
                u32 codepoint = 0;
                for (usize i = 0; i < digits; ++i)
                {
                    const char h = text[pos++];
                    codepoint <<= 4;
                    if (h >= '0' && h <= '9')
                    {
                        codepoint |= static_cast<u32>(h - '0');
                    }
                    else if (h >= 'a' && h <= 'f')
                    {
                        codepoint |= static_cast<u32>(h - 'a' + 10);
                    }
                    else if (h >= 'A' && h <= 'F')
                    {
                        codepoint |= static_cast<u32>(h - 'A' + 10);
                    }
                    else
                    {
                        return Fail(line, "bad hex digit in an escape sequence");
                    }
                }
                AppendUtf8(out, codepoint);
                break;
            }
            default:
                return Fail(line, std::format("unknown escape sequence '\\{}'", escape));
            }
        }
        return Fail(line, "missing closing quote");
    }

    bool ParseInline(std::string_view text, u32 line, DataNode& out)
    {
        usize pos = 0;
        if (!ParseFlowValue(text, pos, line, out, false))
        {
            return false;
        }
        while (pos < text.size() && text[pos] == ' ')
        {
            ++pos;
        }
        if (pos != text.size())
        {
            return Fail(line, std::format("unexpected text '{}'", text.substr(pos)));
        }
        return true;
    }

    // Parses one value starting at text[pos]. Inside a flow sequence plain scalars end at ',' or ']'.
    bool ParseFlowValue(std::string_view text, usize& pos, u32 line, DataNode& out, bool inFlow)
    {
        if (pos >= text.size())
        {
            return Fail(line, "missing value");
        }
        const char first = text[pos];
        if (first == '[')
        {
            ++pos;
            out = DataNode::MakeSequence(true);
            out.SetLine(line);
            SkipSpaces(text, pos);
            if (pos < text.size() && text[pos] == ']')
            {
                ++pos;
                return true;
            }
            while (true)
            {
                SkipSpaces(text, pos);
                DataNode item;
                if (!ParseFlowValue(text, pos, line, item, true))
                {
                    return false;
                }
                item.SetLine(line);
                out.Append(std::move(item));
                SkipSpaces(text, pos);
                if (pos >= text.size())
                {
                    return Fail(line, "missing ']'");
                }
                if (text[pos] == ']')
                {
                    ++pos;
                    return true;
                }
                if (text[pos] != ',')
                {
                    return Fail(line, "expected ',' or ']' in a list");
                }
                ++pos;
            }
        }
        if (first == '{')
        {
            ++pos;
            SkipSpaces(text, pos);
            if (pos < text.size() && text[pos] == '}')
            {
                ++pos;
                out = DataNode::MakeMap();
                return true;
            }
            return Fail(line, "maps written as {...} are not supported; use one 'key: value' per line");
        }
        if (first == '"' || first == '\'')
        {
            std::string value;
            if (!ParseQuoted(text, pos, line, value))
            {
                return false;
            }
            out = DataNode::MakeString(value);
            return true;
        }
        if (first == '|' || first == '>')
        {
            return Fail(line, "multi-line text ('|' or '>') is not supported; use a quoted string with \\n");
        }
        if (first == '&' || first == '*')
        {
            return Fail(line, "YAML anchors and aliases ('&', '*') are not supported");
        }
        if (first == '!')
        {
            return Fail(line, "YAML tags ('!') are not supported");
        }

        const usize start = pos;
        while (pos < text.size() && !(inFlow && (text[pos] == ',' || text[pos] == ']')))
        {
            ++pos;
        }
        const std::string_view plain = Trim(text.substr(start, pos - start));
        if (plain.empty())
        {
            return Fail(line, "missing value");
        }
        if (plain == "~" || plain == "null" || plain == "Null" || plain == "NULL")
        {
            out = DataNode();
        }
        else
        {
            out = DataNode::MakeScalar(plain);
        }
        return true;
    }

    static void SkipSpaces(std::string_view text, usize& pos)
    {
        while (pos < text.size() && text[pos] == ' ')
        {
            ++pos;
        }
    }

    std::vector<Line> m_lines;
    usize m_pos = 0;
    YamlError* m_error = nullptr;
};

} // namespace

std::string WriteYaml(const DataNode& root, std::string_view headerComment)
{
    std::string out;
    while (!headerComment.empty())
    {
        const usize end = headerComment.find('\n');
        const std::string_view line = headerComment.substr(0, end);
        out += line.empty() ? "#" : "# ";
        out += line;
        out += '\n';
        if (end == std::string_view::npos)
        {
            break;
        }
        headerComment.remove_prefix(end + 1);
    }
    if (root.IsMap())
    {
        WriteMap(out, root, 0, false);
    }
    return out;
}

std::optional<DataNode> ParseYaml(std::string_view text, YamlError* error)
{
    // Skip a UTF-8 byte order mark (Notepad used to add one).
    if (StartsWith(text, "\xEF\xBB\xBF"))
    {
        text.remove_prefix(3);
    }

    std::vector<Line> lines;
    u32 number = 0;
    bool sawContent = false;
    while (!text.empty())
    {
        ++number;
        const usize end = text.find('\n');
        std::string_view raw = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (!raw.empty() && raw.back() == '\r')
        {
            raw.remove_suffix(1);
        }

        if (StartsWith(raw, "<<<<<<<") || StartsWith(raw, ">>>>>>>") || raw == "=======" ||
            StartsWith(raw, "======= "))
        {
            if (error)
            {
                error->line = number;
                error->message = "unresolved Git merge conflict marker; finish the merge and remove the "
                                 "'<<<<<<<', '=======' and '>>>>>>>' lines";
            }
            return std::nullopt;
        }

        u32 indent = 0;
        while (indent < raw.size() && (raw[indent] == ' ' || raw[indent] == '\t'))
        {
            if (raw[indent] == '\t')
            {
                if (error)
                {
                    error->line = number;
                    error->message = "tab used for indentation; indent with spaces";
                }
                return std::nullopt;
            }
            ++indent;
        }
        const std::string_view content = TrimRight(StripComment(raw.substr(indent)));
        if (content.empty())
        {
            continue;
        }
        if (indent == 0 && (content == "---" || content == "..."))
        {
            if (sawContent)
            {
                if (error)
                {
                    error->line = number;
                    error->message = "a file holds one document; found a second '---' or '...'";
                }
                return std::nullopt;
            }
            continue;
        }
        sawContent = true;
        lines.push_back({indent, std::string(content), number});
    }

    Parser parser(std::move(lines), error);
    return parser.ParseDocument();
}

} // namespace aether::refl
