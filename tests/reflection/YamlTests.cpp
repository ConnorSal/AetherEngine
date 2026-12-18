#include <aether/reflection/Yaml.h>

#include <doctest/doctest.h>

#include <string>

using namespace aether;
using namespace aether::refl;

namespace
{

DataNode ParseOk(std::string_view text)
{
    YamlError error;
    std::optional<DataNode> node = ParseYaml(text, &error);
    INFO("line ", error.line, ": ", error.message);
    REQUIRE(node.has_value());
    return *node;
}

YamlError ParseFails(std::string_view text)
{
    YamlError error;
    CHECK_FALSE(ParseYaml(text, &error).has_value());
    return error;
}

} // namespace

TEST_SUITE("Yaml")
{
    TEST_CASE("Maps, nested maps, flow lists and block lists are read")
    {
        const DataNode root = ParseOk("name: Level 1\n"
                                      "count: 3\n"
                                      "position: [1, -2.5, 3e2]\n"
                                      "nested:\n"
                                      "  inner: true\n"
                                      "  deeper:\n"
                                      "    value: x\n"
                                      "items:\n"
                                      "  - one\n"
                                      "  - two\n"
                                      "empty: []\n"
                                      "none: {}\n"
                                      "nothing:\n");
        CHECK(root.Find("name")->Text() == "Level 1");
        CHECK(root.Find("count")->AsInt() == 3);
        const DataNode* position = root.Find("position");
        REQUIRE(position->IsSequence());
        CHECK(position->IsFlow());
        REQUIRE(position->Size() == 3);
        CHECK(position->At(1).AsFloat() == doctest::Approx(-2.5));
        CHECK(position->At(2).AsFloat() == doctest::Approx(300.0));
        CHECK(root.Find("nested")->Find("inner")->AsBool() == true);
        CHECK(root.Find("nested")->Find("deeper")->Find("value")->Text() == "x");
        REQUIRE(root.Find("items")->Size() == 2);
        CHECK(root.Find("items")->At(1).Text() == "two");
        CHECK(root.Find("empty")->IsSequence());
        CHECK(root.Find("empty")->Empty());
        CHECK(root.Find("none")->IsMap());
        CHECK(root.Find("nothing")->IsNull());
        CHECK(root.Find("count")->Line() == 2);
    }

    TEST_CASE("Lists of maps, with or without indentation under their key")
    {
        const DataNode indented = ParseOk("objects:\n"
                                          "  - id: a\n"
                                          "    tags: [x]\n"
                                          "  - id: b\n"
                                          "after: 1\n");
        const DataNode flush = ParseOk("objects:\n"
                                       "- id: a\n"
                                       "  tags: [x]\n"
                                       "- id: b\n"
                                       "after: 1\n");
        for (const DataNode* root : {&indented, &flush})
        {
            const DataNode* objects = root->Find("objects");
            REQUIRE(objects->Size() == 2);
            CHECK(objects->At(0).Find("id")->Text() == "a");
            CHECK(objects->At(0).Find("tags")->At(0).Text() == "x");
            CHECK(objects->At(1).Find("id")->Text() == "b");
            CHECK(root->Find("after")->AsInt() == 1);
        }
        CHECK(indented == flush);
    }

    TEST_CASE("Comments, quotes and escapes")
    {
        const DataNode root = ParseOk("# a header comment\n"
                                      "a: \"quoted # not a comment\" # a comment\n"
                                      "b: 'it''s'\n"
                                      "c: Connor's cube # apostrophes inside plain text are fine\n"
                                      "d: \"line\\nbreak \\\"q\\\" \\u00e9\"\n"
                                      "\"odd key: yes\": 1\n"
                                      "e: ~\n"
                                      "f: null\n");
        CHECK(root.Find("a")->Text() == "quoted # not a comment");
        CHECK(root.Find("a")->Style() == DataNode::ScalarStyle::String);
        CHECK(root.Find("b")->Text() == "it's");
        CHECK(root.Find("c")->Text() == "Connor's cube");
        CHECK(root.Find("d")->Text() == "line\nbreak \"q\" \xC3\xA9");
        CHECK(root.Find("odd key: yes")->AsInt() == 1);
        CHECK(root.Find("e")->IsNull());
        CHECK(root.Find("f")->IsNull());
    }

    TEST_CASE("Windows line endings and a byte order mark are accepted")
    {
        const DataNode root = ParseOk("\xEF\xBB\xBF"
                                      "a: 1\r\nb:\r\n  c: 2\r\n");
        CHECK(root.Find("a")->AsInt() == 1);
        CHECK(root.Find("b")->Find("c")->AsInt() == 2);
    }

    TEST_CASE("Writing is deterministic and reads back the same tree")
    {
        DataNode root = DataNode::MakeMap();
        root.Set("format", DataNode::MakeScalar("Test"));
        root.Set("title", DataNode::MakeString("Hello: world"));
        root.Set("plain", DataNode::MakeString("just text"));
        root.Set("number-like", DataNode::MakeString("123"));
        root.Set("word", DataNode::MakeString("true"));
        root.Set("empty", DataNode::MakeString(""));
        root.Set("tricky", DataNode::MakeString("tab\there \"quote\" back\\slash"));
        DataNode vec = DataNode::MakeSequence(true);
        vec.Append(DataNode::MakeScalar("1"));
        vec.Append(DataNode::MakeScalar("0.5"));
        root.Set("vec", vec);
        DataNode objects = DataNode::MakeSequence();
        DataNode first = DataNode::MakeMap();
        first.Set("id", DataNode::MakeScalar("0a"));
        DataNode components = DataNode::MakeMap();
        DataNode transform = DataNode::MakeMap();
        transform.Set("position", vec);
        components.Set("Transform", transform);
        first.Set("components", components);
        objects.Append(first);
        objects.Append(DataNode::MakeMap());
        objects.Append(DataNode::MakeScalar("scalar"));
        root.Set("objects", objects);
        root.Set("none", DataNode());

        const std::string text = WriteYaml(root, "Header line\n\nafter a blank line");
        CHECK(text == "# Header line\n"
                      "#\n"
                      "# after a blank line\n"
                      "format: Test\n"
                      "title: \"Hello: world\"\n"
                      "plain: just text\n"
                      "number-like: \"123\"\n"
                      "word: \"true\"\n"
                      "empty: \"\"\n"
                      "tricky: \"tab\\there \\\"quote\\\" back\\\\slash\"\n"
                      "vec: [1, 0.5]\n"
                      "objects:\n"
                      "  - id: 0a\n"
                      "    components:\n"
                      "      Transform:\n"
                      "        position: [1, 0.5]\n"
                      "  - {}\n"
                      "  - scalar\n"
                      "none: null\n");

        const DataNode back = ParseOk(text);
        CHECK(back == root);
        CHECK(back.Find("number-like")->Text() == "123");
        CHECK(WriteYaml(back, "Header line\n\nafter a blank line") == text);
    }

    TEST_CASE("Errors name the line")
    {
        CHECK(ParseFails("a: 1\n\tb: 2\n").line == 2);
        CHECK(ParseFails("a: 1\na: 2\n").message.find("twice") != std::string::npos);
        CHECK(ParseFails("a: 1\n  b: 2\n").line == 2);
        CHECK(ParseFails("a: [1, 2\n").line == 1);
        CHECK(ParseFails("a: {b: 1}\n").line == 1);
        CHECK(ParseFails("a: |\n  text\n").line == 1);
        CHECK(ParseFails("a: &anchor 1\n").line == 1);
        CHECK(ParseFails("just a line\n").line == 1);
        CHECK(ParseFails("- a\n- b\n").line == 1);
        CHECK(ParseFails("a: \"unterminated\n").line == 1);
        CHECK(ParseFails("a: 1\n---\nb: 2\n").line == 2);
    }

    TEST_CASE("Unresolved Git conflicts are reported as such")
    {
        const YamlError error = ParseFails("a: 1\n"
                                           "<<<<<<< HEAD\n"
                                           "b: 2\n"
                                           "=======\n"
                                           "b: 3\n"
                                           ">>>>>>> branch\n");
        CHECK(error.line == 2);
        CHECK(error.message.find("merge conflict") != std::string::npos);
    }

    TEST_CASE("Floats are written in their shortest exact form")
    {
        CHECK(FormatFloat(1.0f) == "1");
        CHECK(FormatFloat(0.1f) == "0.1");
        CHECK(FormatFloat(-2.5f) == "-2.5");
        CHECK(FormatFloat(-0.0f) == "0");
        CHECK(FormatFloat(1e-7f) == "1e-07");
        for (const f32 value : {0.1f, 1.0f / 3.0f, 123456.789f, 1e-20f, -3.4e38f})
        {
            const DataNode node = DataNode::MakeScalar(FormatFloat(value));
            CHECK(static_cast<f32>(*node.AsFloat()) == value);
        }
    }
}
