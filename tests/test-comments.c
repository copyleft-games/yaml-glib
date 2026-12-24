/* test-comments.c
 *
 * Copyright 2026 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Comment capture and emission.
 *
 * libyaml discards comments, so before this existed a parse/emit round-trip
 * silently deleted every comment in the file.  These tests are mostly about
 * the cases where naive comment handling goes wrong: a '#' that is content
 * rather than a comment, a comment claimed by the wrong node, and scalars
 * quietly changing type on the way through.
 */

#include <yaml-glib.h>
#include <string.h>

static YamlNode *
parse_with_comments(YamlParser **out_parser, const gchar *src)
{
    YamlParser *parser = yaml_parser_new();
    GError *error = NULL;

    yaml_parser_set_capture_comments(parser, TRUE);
    g_assert_true(yaml_parser_load_from_data(parser, src, -1, &error));
    g_assert_no_error(error);

    *out_parser = parser;
    return yaml_parser_get_root(parser);
}

static gchar *
render_with_comments(YamlNode *root)
{
    g_autoptr(YamlGenerator) generator = yaml_generator_new();

    yaml_generator_set_emit_comments(generator, TRUE);
    yaml_generator_set_root(generator, root);

    return yaml_generator_to_data(generator, NULL, NULL);
}

static const gchar *
nth_comment(YamlNode *node, guint index)
{
    GPtrArray *comments = yaml_node_get_leading_comments(node);

    g_assert_nonnull(comments);
    g_assert_cmpuint(comments->len, >, index);

    return g_ptr_array_index(comments, index);
}

/* Capture is opt-in, so an ordinary parse must behave exactly as before. */
static void
test_capture_is_opt_in(void)
{
    g_autoptr(YamlParser) parser = yaml_parser_new();
    YamlNode *root;
    YamlNode *key;

    g_assert_false(yaml_parser_get_capture_comments(parser));
    g_assert_true(yaml_parser_load_from_data(parser,
                                             "# a comment\nkey: value\n",
                                             -1, NULL));

    root = yaml_parser_get_root(parser);
    key = yaml_mapping_get_member(yaml_node_get_mapping(root), "key");

    g_assert_false(yaml_node_has_comments(key));
    g_assert_null(yaml_node_get_leading_comments(key));
}

static void
test_leading_and_trailing(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root;
    YamlNode *key;

    root = parse_with_comments(&parser,
                               "# first line\n"
                               "# second line\n"
                               "key: value   # on the same line\n");

    key = yaml_mapping_get_member(yaml_node_get_mapping(root), "key");

    g_assert_cmpstr(nth_comment(key, 0), ==, "first line");
    g_assert_cmpstr(nth_comment(key, 1), ==, "second line");
    g_assert_cmpstr(yaml_node_get_trailing_comment(key), ==, "on the same line");
}

/*
 * A blank line separates a file's header from the first key.  Without that
 * rule the first key swallows the header, and it reappears indented under
 * that key the first time the file is written back.
 */
static void
test_blank_line_separates_header_from_first_key(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root;
    YamlNode *key;

    root = parse_with_comments(&parser,
                               "# about the file\n"
                               "\n"
                               "# about the key\n"
                               "key: value\n");

    key = yaml_mapping_get_member(yaml_node_get_mapping(root), "key");

    g_assert_cmpstr(nth_comment(root, 0), ==, "about the file");
    g_assert_cmpuint(yaml_node_get_leading_comments(root)->len, ==, 1);

    g_assert_cmpstr(nth_comment(key, 0), ==, "about the key");
    g_assert_cmpuint(yaml_node_get_leading_comments(key)->len, ==, 1);
}

/*
 * Conversion is depth-first, so without care the innermost node reaches a
 * comment first: here the scalar `chief` would claim it rather than the
 * sequence entry the comment is plainly about.
 */
static void
test_sequence_entry_claims_its_comment(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root;
    YamlNode *agents;
    YamlNode *first;
    YamlNode *id;

    root = parse_with_comments(&parser,
                               "agents:\n"
                               "  # the first agent\n"
                               "  - id: chief\n");

    agents = yaml_mapping_get_member(yaml_node_get_mapping(root), "agents");
    first = yaml_sequence_get_element(yaml_node_get_sequence(agents), 0);
    id = yaml_mapping_get_member(yaml_node_get_mapping(first), "id");

    g_assert_cmpstr(nth_comment(first, 0), ==, "the first agent");
    g_assert_false(yaml_node_has_comments(id));
}

/* A '#' inside a quoted scalar is content, not a comment. */
static void
test_hash_inside_quoted_scalar_is_not_a_comment(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root;
    YamlNode *motd;

    root = parse_with_comments(&parser, "motd: \"has a # inside\"\n");
    motd = yaml_mapping_get_member(yaml_node_get_mapping(root), "motd");

    g_assert_cmpstr(yaml_node_get_string(motd), ==, "has a # inside");
    g_assert_null(yaml_node_get_trailing_comment(motd));
}

/* Lines inside a block scalar are content, however much they look like
 * comments -- a shell script's shebang is the obvious case. */
static void
test_block_scalar_content_is_not_comments(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root;
    YamlNode *script;

    root = parse_with_comments(&parser,
                               "script: |\n"
                               "  #!/bin/sh\n"
                               "  # a shell comment\n"
                               "  echo hi\n"
                               "after: 1\n");

    script = yaml_mapping_get_member(yaml_node_get_mapping(root), "script");

    g_assert_cmpstr(yaml_node_get_string(script), ==,
                    "#!/bin/sh\n# a shell comment\necho hi\n");
    g_assert_false(yaml_node_has_comments(
        yaml_mapping_get_member(yaml_node_get_mapping(root), "after")));
}

/*
 * The bug this guards: yaml-glib models every scalar as a string, so a
 * writer that guesses will quote anything that could be read back as
 * another type -- turning `enabled: true` into `enabled: 'true'` and
 * changing a boolean into a string.
 */
static void
test_round_trip_preserves_scalar_types(void)
{
    g_autoptr(YamlParser) parser = NULL;
    g_autofree gchar *out = NULL;
    YamlNode *root;

    root = parse_with_comments(&parser,
                               "enabled: true\n"
                               "retries: 3\n"
                               "version: '1.0'\n"
                               "name: plain\n");

    out = render_with_comments(root);

    g_assert_nonnull(strstr(out, "enabled: true"));
    g_assert_nonnull(strstr(out, "retries: 3"));
    g_assert_null(strstr(out, "'true'"));
    g_assert_null(strstr(out, "'3'"));

    /* And a quoted string stays quoted, or it comes back as a number. */
    g_assert_nonnull(strstr(out, "version: '1.0'"));
}

/* Backslashes must survive; single-quoted style is what makes that free. */
static void
test_round_trip_preserves_backslashes(void)
{
    g_autoptr(YamlParser) parser = NULL;
    g_autoptr(YamlParser) reparsed = NULL;
    g_autofree gchar *out = NULL;
    YamlNode *root;
    YamlNode *again;

    root = parse_with_comments(&parser, "path: 'C:\\dir\\file'\n");
    out = render_with_comments(root);

    again = parse_with_comments(&reparsed, out);
    g_assert_cmpstr(
        yaml_node_get_string(
            yaml_mapping_get_member(yaml_node_get_mapping(again), "path")),
        ==, "C:\\dir\\file");
}

/*
 * Writing the file twice must produce the same bytes.  A round-trip that
 * drifts -- a blank line gained, a comment marker doubled -- turns every
 * save into a spurious diff.
 */
static void
test_round_trip_is_idempotent(void)
{
    static const gchar *src =
        "# header\n"
        "\n"
        "# about daemon\n"
        "daemon:\n"
        "  socket: /run/x.sock  # where clients dial in\n"
        "  #\n"
        "  # a block with an empty line in it\n"
        "  level: info\n"
        "\n"
        "agents:\n"
        "  # first\n"
        "  - id: chief\n"
        "    tools: []\n"
        "  - id: other\n"
        "    env: {}\n";
    g_autoptr(YamlParser) first = NULL;
    g_autoptr(YamlParser) second = NULL;
    g_autofree gchar *out1 = NULL;
    g_autofree gchar *out2 = NULL;

    out1 = render_with_comments(parse_with_comments(&first, src));
    out2 = render_with_comments(parse_with_comments(&second, out1));

    g_assert_cmpstr(out1, ==, out2);

    /* And the things we care about are actually still in there. */
    g_assert_nonnull(strstr(out1, "# header"));
    g_assert_nonnull(strstr(out1, "# about daemon"));
    g_assert_nonnull(strstr(out1, "# where clients dial in"));
    g_assert_nonnull(strstr(out1, "# first"));
    g_assert_nonnull(strstr(out1, "tools: []"));
    g_assert_nonnull(strstr(out1, "env: {}"));
}

/* Blank lines between sections are structure, not noise. */
static void
test_blank_lines_between_sections_survive(void)
{
    g_autoptr(YamlParser) parser = NULL;
    g_autofree gchar *out = NULL;

    out = render_with_comments(parse_with_comments(&parser,
                                                   "a: 1\n"
                                                   "\n"
                                                   "b: 2\n"));

    g_assert_nonnull(strstr(out, "a: 1\n\nb: 2"));

    /* But never a leading blank line. */
    g_assert_cmpint(out[0], !=, '\n');
}

/* An explicitly empty collection must not come back as null. */
static void
test_empty_collections_round_trip(void)
{
    g_autoptr(YamlParser) parser = NULL;
    g_autoptr(YamlParser) reparsed = NULL;
    g_autofree gchar *out = NULL;
    YamlNode *root;

    out = render_with_comments(parse_with_comments(&parser,
                                                   "tools: []\n"
                                                   "env: {}\n"));

    root = parse_with_comments(&reparsed, out);

    g_assert_cmpint(yaml_node_get_node_type(
        yaml_mapping_get_member(yaml_node_get_mapping(root), "tools")),
        ==, YAML_NODE_SEQUENCE);
    g_assert_cmpint(yaml_node_get_node_type(
        yaml_mapping_get_member(yaml_node_get_mapping(root), "env")),
        ==, YAML_NODE_MAPPING);
}

/* Comments set programmatically are emitted too. */
static void
test_comments_can_be_set_by_hand(void)
{
    /* the mapping is transfer none: NULL lets the node make its own */
    g_autoptr(YamlNode) root = yaml_node_new_mapping(NULL);
    g_autoptr(YamlNode) value = yaml_node_new_string("info");
    g_autofree gchar *out = NULL;

    yaml_node_add_leading_comment(value, "How chatty the log is.");
    yaml_node_set_trailing_comment(value, "default: info");
    yaml_mapping_set_member(yaml_node_get_mapping(root), "log_level", value);

    out = render_with_comments(root);

    g_assert_nonnull(strstr(out, "# How chatty the log is."));
    g_assert_nonnull(strstr(out, "# default: info"));
}

/* An empty trailing comment is no comment, or a bare '#' accumulates. */
static void
test_empty_trailing_comment_is_cleared(void)
{
    g_autoptr(YamlNode) node = yaml_node_new_string("x");

    yaml_node_set_trailing_comment(node, "");
    g_assert_null(yaml_node_get_trailing_comment(node));

    yaml_node_set_trailing_comment(node, "real");
    g_assert_cmpstr(yaml_node_get_trailing_comment(node), ==, "real");

    yaml_node_set_trailing_comment(node, NULL);
    g_assert_null(yaml_node_get_trailing_comment(node));
}

/* Copies carry comments, or a round-trip through yaml_node_copy() strips
 * them without anybody asking. */
static void
test_copy_carries_comments(void)
{
    g_autoptr(YamlNode) node = yaml_node_new_string("x");
    g_autoptr(YamlNode) copy = NULL;

    yaml_node_add_leading_comment(node, "kept");
    yaml_node_set_trailing_comment(node, "also kept");
    yaml_node_set_blank_before(node, TRUE);

    copy = yaml_node_copy(node);

    g_assert_cmpstr(nth_comment(copy, 0), ==, "kept");
    g_assert_cmpstr(yaml_node_get_trailing_comment(copy), ==, "also kept");
    g_assert_true(yaml_node_get_blank_before(copy));
}

/* A file that is nothing but comments has no node to hang them on; it must
 * not crash, which is the only promise worth making here. */
static void
test_comment_only_document(void)
{
    g_autoptr(YamlParser) parser = yaml_parser_new();

    yaml_parser_set_capture_comments(parser, TRUE);
    yaml_parser_load_from_data(parser, "# just a comment\n", -1, NULL);
    g_assert_null(yaml_parser_get_root(parser));
}

/* An empty document, and a document that is a bare scalar. */
static void
test_degenerate_documents(void)
{
    g_autoptr(YamlParser) parser = yaml_parser_new();
    g_autofree gchar *out = NULL;
    YamlNode *root;

    yaml_parser_set_capture_comments(parser, TRUE);
    g_assert_true(yaml_parser_load_from_data(parser, "# lead\njust-a-scalar\n",
                                             -1, NULL));
    root = yaml_parser_get_root(parser);
    g_assert_nonnull(root);

    out = render_with_comments(root);
    g_assert_nonnull(strstr(out, "just-a-scalar"));
}

/*
 * A comment block with a blank line between it and the next key -- the
 * way a generated config comments out an option it leaves at its
 * default -- survives a round-trip, blocks apart as they were.  It used
 * to belong to nothing: the walk upward stopped at the blank line, and
 * the next write dropped every such block (clawtilla VENTURE #453).  The
 * header is still the header, not the first key's.
 */
static gchar *
round_trip(const gchar *src)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root = parse_with_comments(&parser, src);

    return render_with_comments(root);
}

static void
test_blank_separated_blocks_survive(void)
{
    const gchar *input =
        "# the file\n"
        "\n"
        "daemon:\n"
        "  # about state_dir\n"
        "  state_dir: x\n"
        "\n"
        "  # # an option left at its default\n"
        "  # pod_module_dir: null\n"
        "\n"
        "  # about log_level\n"
        "  log_level: info\n";
    g_autofree gchar *once = round_trip(input);
    g_autofree gchar *twice = round_trip(once);

    g_assert_cmpstr(once, ==, input);
    g_assert_cmpstr(twice, ==, once);
}

/*
 * A commented-out option after a section's last member stays in that
 * section, at its indentation -- the section's foot comments -- rather
 * than becoming the next key's and moving to its column, where
 * uncommenting it would put it in the wrong section.  Nested too: an
 * inner section's foot is its own, the outer's is the outer's.
 */
static void
test_a_section_keeps_its_closing_comments(void)
{
    const gchar *input =
        "daemon:\n"
        "  state_dir: x\n"
        "\n"
        "  # # an option at the end of daemon\n"
        "  # allow_unconfined_host: false\n"
        "\n"
        "defaults:\n"
        "  inner:\n"
        "    a: 1\n"
        "    # inner's last word\n"
        "  # defaults' last word\n"
        "\n"
        "egress:\n"
        "  # # every option commented out\n"
        "  # allow: []\n"
        "\n"
        "# about tail\n"
        "tail: 1\n"
        "# the end of the file\n";
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root = parse_with_comments(&parser, input);
    YamlNode *daemon;
    YamlNode *tail;
    g_autofree gchar *once = round_trip(input);
    g_autofree gchar *twice = round_trip(once);

    g_assert_cmpstr(once, ==, input);
    g_assert_cmpstr(twice, ==, once);

    daemon = yaml_mapping_get_member(yaml_node_get_mapping(root), "daemon");
    g_assert_nonnull(yaml_node_get_foot_comments(daemon));
    g_assert_cmpstr(g_ptr_array_index(yaml_node_get_foot_comments(daemon), 1),
                    ==, "allow_unconfined_host: false");
    g_assert_true(yaml_node_get_foot_blank_before(daemon));

    tail = yaml_mapping_get_member(yaml_node_get_mapping(root), "tail");
    g_assert_cmpuint(yaml_node_get_leading_comments(tail)->len, ==, 1);
    g_assert_cmpstr(nth_comment(tail, 0), ==, "about tail");
}

/*
 * A '#' in a value is never copied out as a comment.  A token's column
 * counts characters and was used as a count of bytes, so text with wide
 * characters before a '#' was searched from the middle; and the first and
 * last lines of a scalar that spans several were read as if they were not
 * its text.
 */
static void
test_scalar_text_is_never_a_comment(void)
{
    static const struct {
        const gchar *source;
        const gchar *written;
    } cases[] = {
        { "name: \"\360\237\246\234\360\237\246\234\360\237\246\234 #chan\"\n",
          "name: '\360\237\246\234\360\237\246\234\360\237\246\234 #chan'\n" },
        { "name: '\303\251\303\251\303\251 #x'  # \303\251t\303\251\n",
          "name: '\303\251\303\251\303\251 #x'  # \303\251t\303\251\n" },
        { "a: \"foo\n  # bar\"\n",       "a: 'foo # bar'\n" },
        { "a: \"foo # bar\n  baz\"\n",   "a: 'foo # bar baz'\n" },
        { "a: \"foo\n  # bar\"  # why\nb: 1\n",
          "a: 'foo # bar'\nb: 1\n" },
        { "a: |\n  foo\n  # last",       "a: |-\n  foo\n  # last\n\n" }
    };
    guint i;

    for (i = 0; i < G_N_ELEMENTS(cases); i++)
    {
        g_autofree gchar *text = round_trip(cases[i].source);

        g_assert_cmpstr(text, ==, cases[i].written);
    }
}

/* Its header is the only line of a block scalar a comment can be on. */
static void
test_block_scalar_header_comment(void)
{
    g_autofree gchar *once = round_trip("prompt: |  # what to say\n"
                                        "  hello\n"
                                        "list:\n"
                                        "  - |-  # an entry\n"
                                        "    a\n"
                                        "    b\n");
    g_autofree gchar *twice = round_trip(once);

    g_assert_cmpstr(once, ==, "prompt: |  # what to say\n"
                              "  hello\n"
                              "\n"
                              "list:\n"
                              "  - |-  # an entry\n"
                              "    a\n"
                              "    b\n"
                              "\n");
    g_assert_cmpstr(twice, ==, once);
}

/* A comment after a flow collection is the key's, not each item's too. */
static void
test_trailing_comment_is_written_once(void)
{
    g_autofree gchar *flow = round_trip("f: [1, # one\n  2]  # two\n"
                                        "z: [1, 2]  # both\n");
    g_autofree gchar *entry = round_trip("l:\n  - id: a  # why\n    m: 1\n");
    g_autofree gchar *empty = round_trip("l:\n  - [[], {}]  # none\n");

    g_assert_cmpstr(flow, ==, "f:  # one\n  - 1\n  - 2  # two\n"
                              "z:  # both\n  - 1\n  - 2\n");
    g_assert_cmpstr(entry, ==, "l:\n  - id: a  # why\n    m: 1\n");
    g_assert_cmpstr(empty, ==, "l:\n  - - []  # none\n    - {}\n");
}

/* Lines are counted as libyaml counts them, or comments change owners. */
static void
test_comments_after_other_line_breaks(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root = parse_with_comments(&parser,
                                         "\357\273\277a: 1  # one\r"
                                         "# about b\r"
                                         "b: 2  # two\r\n"
                                         "c: 3  # three\n");
    YamlMapping *mapping = yaml_node_get_mapping(root);
    YamlNode *b = yaml_mapping_get_member(mapping, "b");

    g_assert_cmpstr(yaml_node_get_trailing_comment(
        yaml_mapping_get_member(mapping, "a")), ==, "one");
    g_assert_cmpstr(nth_comment(b, 0), ==, "about b");
    g_assert_cmpstr(yaml_node_get_trailing_comment(b), ==, "two");
    g_assert_cmpstr(yaml_node_get_trailing_comment(
        yaml_mapping_get_member(mapping, "c")), ==, "three");
}

/*
 * An entry can leave its dash on a line of its own.  The dash's line was
 * read as somebody else's content, so a comment on it, and every comment
 * directly above it, belonged to nothing and was gone after one write
 * (clawtilla VENTURE #1024).  Written again, the text stays as it is.
 */
static void
test_comments_around_a_dash_on_its_own_line(void)
{
    static const struct {
        const gchar *source;
        const gchar *written;
    } cases[] = {
        /* the reported file */
        { "agents:\n  # before chief\n  - # The chief\n    id: chief\n"
          "  # before two\n  - id: two\n",
          "agents:\n  # before chief\n  # The chief\n  - id: chief\n"
          "  # before two\n  - id: two\n" },
        { "- # only this\n  id: a\n",        "# only this\n- id: a\n" },
        { "l:\n  # above\n  -\n    id: a\n", "l:\n  # above\n  - id: a\n" },
        { "l:\n  # above\n\n  - # beside\n\n    # below\n    id: a  # last\n",
          "l:\n  # above\n\n  # beside\n\n  # below\n  - id: a  # last\n" },
        { "l:\n  - a\n\n  -\n    id: b\n",  "l:\n  - a\n\n  - id: b\n" },
        /* every kind of entry */
        { "- # s\n  text  # t\n",           "# s\n- text  # t\n" },
        { "- # f\n  [a, b]\n",              "# f\n- - a\n  - b\n" },
        { "- [ # f\n  a]\n",                "# f\n- - a\n" },
        { "- # e\n  {}  # t\n",             "# e\n- {}  # t\n" },
        { "- &x # x\n  id: a\n",            "# x\n- id: a\n" },
        /* a list in a list, each with a dash and a comment */
        { "- # one\n  # two\n  - # three\n    # four\n    a\n  - b\n",
          "# one\n# two\n# three\n# four\n- - a\n  - b\n" },
        { "k:\n  - - # in\n      id: a\n",  "k:\n  # in\n  - - id: a\n" },
        /* an empty entry's comment is its own, not the next one's */
        { "- # none\n- id: a\n",            "- null  # none\n- id: a\n" },
        { "- # none\n  # opt: 1\n- id: a\n",
          "-  # none\n  # opt: 1\n- id: a\n" },
        /* a key's value on a line below it */
        { "k: # t\n  # above\n  v\n",       "# above\nk: v  # t\n" },
        { "k:\n  # above\n  v  # t\n",      "# above\nk: v  # t\n" },
        { "k: # t\n  v  # u\n",             "# u\nk: v  # t\n" }
    };
    guint i;

    for (i = 0; i < G_N_ELEMENTS(cases); i++)
    {
        g_autofree gchar *once = round_trip(cases[i].source);
        g_autofree gchar *twice = round_trip(once);

        g_assert_cmpstr(once, ==, cases[i].written);
        g_assert_cmpstr(twice, ==, once);
    }
}

/* An entry's first member's comment goes above the dash, and stays there. */
static void
test_first_member_comment_set_by_hand(void)
{
    g_autoptr(YamlParser) parser = NULL;
    YamlNode *root = parse_with_comments(&parser, "- - id: a\n    m: 1\n");
    YamlNode *entry;
    g_autofree gchar *once = NULL;
    g_autofree gchar *twice = NULL;

    entry = yaml_sequence_get_element(
        yaml_node_get_sequence(yaml_sequence_get_element(
            yaml_node_get_sequence(root), 0)), 0);
    yaml_node_add_leading_comment(
        yaml_mapping_get_member(yaml_node_get_mapping(entry), "id"), "why");

    once = render_with_comments(root);
    twice = round_trip(once);

    g_assert_cmpstr(once, ==, "# why\n- - id: a\n    m: 1\n");
    g_assert_cmpstr(twice, ==, once);
}

int
main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/comments/capture-is-opt-in", test_capture_is_opt_in);
    g_test_add_func("/comments/leading-and-trailing", test_leading_and_trailing);
    g_test_add_func("/comments/header-separated-by-blank",
                    test_blank_line_separates_header_from_first_key);
    g_test_add_func("/comments/sequence-entry-claims",
                    test_sequence_entry_claims_its_comment);
    g_test_add_func("/comments/hash-in-quoted-scalar",
                    test_hash_inside_quoted_scalar_is_not_a_comment);
    g_test_add_func("/comments/block-scalar-content",
                    test_block_scalar_content_is_not_comments);
    g_test_add_func("/comments/preserves-scalar-types",
                    test_round_trip_preserves_scalar_types);
    g_test_add_func("/comments/preserves-backslashes",
                    test_round_trip_preserves_backslashes);
    g_test_add_func("/comments/idempotent", test_round_trip_is_idempotent);
    g_test_add_func("/comments/blank-lines-survive",
                    test_blank_lines_between_sections_survive);
    g_test_add_func("/comments/empty-collections",
                    test_empty_collections_round_trip);
    g_test_add_func("/comments/set-by-hand", test_comments_can_be_set_by_hand);
    g_test_add_func("/comments/empty-trailing-cleared",
                    test_empty_trailing_comment_is_cleared);
    g_test_add_func("/comments/copy-carries", test_copy_carries_comments);
    g_test_add_func("/comments/comment-only-document",
                    test_comment_only_document);
    g_test_add_func("/comments/blank-separated-blocks-survive",
                    test_blank_separated_blocks_survive);
    g_test_add_func("/comments/a-section-keeps-its-closing-comments",
                    test_a_section_keeps_its_closing_comments);
    g_test_add_func("/comments/degenerate-documents",
                    test_degenerate_documents);
    g_test_add_func("/comments/scalar-text-is-never-a-comment",
                    test_scalar_text_is_never_a_comment);
    g_test_add_func("/comments/block-scalar-header",
                    test_block_scalar_header_comment);
    g_test_add_func("/comments/trailing-written-once",
                    test_trailing_comment_is_written_once);
    g_test_add_func("/comments/dash-on-its-own-line",
                    test_comments_around_a_dash_on_its_own_line);
    g_test_add_func("/comments/first-member-of-an-entry",
                    test_first_member_comment_set_by_hand);
    g_test_add_func("/comments/other-line-breaks",
                    test_comments_after_other_line_breaks);

    return g_test_run();
}
