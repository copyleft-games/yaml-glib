/* test-writer.c
 *
 * Copyright 2026 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * What is written is what is read back.
 *
 * The comment-keeping writer is this library's own, so nothing but these
 * tests says its output is YAML.  Every string it accepts must come back
 * unchanged, wherever in a document it stands: one that does not is a
 * configuration file that will not load, or that loads as something else
 * (VENTURE #995).
 */

#include <yaml-glib.h>
#include <string.h>

/* Where a string is put in the document. */
typedef enum {
    PLACE_VALUE,
    PLACE_KEY,
    PLACE_ELEMENT,
    PLACE_NESTED,
    PLACE_ROOT,
    N_PLACES
} Place;

static gchar *
render(YamlNode *root, gboolean comments, guint indent, GError **error)
{
    g_autoptr(YamlGenerator) generator = yaml_generator_new();

    yaml_generator_set_emit_comments(generator, comments);
    yaml_generator_set_indent(generator, indent);
    yaml_generator_set_root(generator, root);

    return yaml_generator_to_data(generator, NULL, error);
}

static YamlNode *
parse(const gchar *text, gboolean comments)
{
    g_autoptr(YamlParser) parser = yaml_parser_new();
    g_autoptr(GError) error = NULL;
    YamlNode *root;

    yaml_parser_set_capture_comments(parser, comments);
    if (!yaml_parser_load_from_data(parser, text, -1, &error))
    {
        g_autofree gchar *escaped = g_strescape(text, NULL);

        g_error("does not read back: %s\n%s", error->message, escaped);
    }

    root = yaml_parser_dup_root(parser);
    g_assert_nonnull(root);

    return root;
}

/*
 * A document with @node (or, as a key, its text) at @place, and members
 * after it, so text that escapes its place has something to run into.
 */
static YamlNode *
build(YamlNode *node, Place place)
{
    g_autoptr(YamlMapping) mapping = NULL;
    g_autoptr(YamlMapping) entry = NULL;
    g_autoptr(YamlSequence) sequence = NULL;
    g_autoptr(YamlNode) after = yaml_node_new_string("after");
    g_autoptr(YamlNode) child = NULL;
    g_autoptr(YamlNode) list = NULL;

    if (place == PLACE_ROOT)
        return yaml_node_ref(node);

    mapping = yaml_mapping_new();
    sequence = yaml_sequence_new();
    entry = yaml_mapping_new();

    switch (place)
    {
        case PLACE_VALUE:
            yaml_mapping_set_member(mapping, "first", node);
            break;

        case PLACE_KEY:
            yaml_mapping_set_member(mapping, yaml_node_get_scalar(node), after);
            break;

        case PLACE_ELEMENT:
            yaml_sequence_add_element(sequence, node);
            yaml_sequence_add_element(sequence, after);
            list = yaml_node_new_sequence(sequence);
            yaml_mapping_set_member(mapping, "list", list);
            break;

        case PLACE_NESTED:
            yaml_mapping_set_member(entry, "text", node);
            yaml_mapping_set_member(entry, "next", after);
            child = yaml_node_new_mapping(entry);
            yaml_sequence_add_element(sequence, child);
            yaml_sequence_add_element(sequence, after);
            list = yaml_node_new_sequence(sequence);
            yaml_mapping_set_member(mapping, "list", list);
            break;

        case PLACE_ROOT:
        case N_PLACES:
        default:
            g_assert_not_reached();
    }

    /* a blank line above it, as a file with sections has */
    yaml_node_set_blank_before(after, TRUE);
    yaml_mapping_set_member(mapping, "last member", after);

    return yaml_node_new_mapping(mapping);
}

/*
 * Writes @value at every place, at @indent, in @style, and reads it back:
 * the same tree, and the same text when that is written again.
 */
static void
check_round_trip(
    const gchar     *value,
    YamlScalarStyle  style,
    guint            indent,
    gboolean         comments
)
{
    Place place;

    for (place = PLACE_VALUE; place < N_PLACES; place++)
    {
        g_autoptr(YamlNode) node = yaml_node_new_scalar(value, style);
        g_autoptr(YamlNode) root = NULL;
        g_autoptr(YamlNode) again = NULL;
        g_autoptr(GError) error = NULL;
        g_autofree gchar *text = NULL;
        g_autofree gchar *twice = NULL;

        if (comments && place != PLACE_ROOT)
            yaml_node_set_trailing_comment(node, "a note");

        root = build(node, place);
        text = render(root, comments, indent, &error);
        g_assert_no_error(error);
        g_assert_nonnull(text);

        again = parse(text, comments);
        if (!yaml_node_equal(root, again))
        {
            g_autofree gchar *escaped = g_strescape(text, NULL);
            g_autofree gchar *wanted = g_strescape(value, NULL);

            g_error("place %d, indent %u: \"%s\" is not what comes back "
                    "from\n%s", (gint)place, indent, wanted, escaped);
        }

        if (!comments)
            continue;

        /* a string stays one: nothing resolves it to a number or null */
        if (style == YAML_SCALAR_STYLE_ANY && place == PLACE_ROOT)
        {
            JsonNode *json = yaml_node_to_json_node(again);

            g_assert_cmpint(json_node_get_value_type(json), ==, G_TYPE_STRING);
            json_node_unref(json);
        }

        twice = render(again, TRUE, indent, NULL);
        g_assert_cmpstr(twice, ==, text);
    }
}

static void
test_awkward_strings(void)
{
    static const gchar *const values[] = {
        "plain", "", " ", "\t", "\n", "\n\n", " \n ", "\n \n",
        "a\nb", "a\nb\n", "a\n\n", "a\n\n\n", "\na", "\n\na\n",
        "  - check the mail\nthen report", "\tcode\nmore", "\n  a\nb",
        "    a\n  b\nc\n", "a\n  \nb", "a\n  ", "   \na", "\n\ta\n\n",
        "a\r\nb\r\n", "a\rb", "\r", "a\n\rkey: value", "a\nb\rc: d\re:\r  f: 1",
        "a\nb\302\205c: d", "a\nb\342\200\250c: d", "a\nb\342\200\251c: d",
        "a\302\205b", "a\342\200\250b", "a\342\200\251",
        "\033[31mred\033[0m", "a\033\nb", "\177", "\302\200", "\302\237",
        "\001\002\007\b\f\v", "\357\273\277a", "a\n\357\273\277b",
        "\357\277\276", "\357\277\277", "\357\277\275", "\302\240a\302\240",
        "\360\237\246\234 #x", "a #b", "a\t#b", "a: b", "a:\tb", "a:", "#", ":",
        "-", "--- a", "---", "...", "... a", "...a", "? a", "?", "- a", "| a",
        "|", ">", "%TAG", "@", "`", "!a", "&a", "*a", "[", "{", "a]", ",",
        "'", "''", "\"", "\\", "\\n", "it's \"so\"\n", "\"\n\\\n",
        "null", "~", "true", "no", "5", "-5", "0x1f", "0o17", "1e3", ".inf",
        "-.inf", ".nan", "nan", "inf", " 5", "5 ", "+1", "<<", "=",
        "a\nkey: value\n- item\n# not a comment\n...\n---\n",
        "# a\nb", "a # b\nc"
    };
    guint i;
    guint indent;

    for (i = 0; i < G_N_ELEMENTS(values); i++)
    {
        for (indent = 2; indent <= 9; indent++)
            check_round_trip(values[i], YAML_SCALAR_STYLE_ANY, indent, TRUE);

        check_round_trip(values[i], YAML_SCALAR_STYLE_SINGLE_QUOTED, 2, TRUE);
        check_round_trip(values[i], YAML_SCALAR_STYLE_LITERAL, 2, TRUE);
    }
}

/* Text that names keys stays text, whatever it uses to end a line. */
static void
test_text_never_becomes_structure(void)
{
    static const gchar *const breaks[] = {
        "\r", "\r\n", "\302\205", "\342\200\250", "\342\200\251", "\n"
    };
    guint i;

    for (i = 0; i < G_N_ELEMENTS(breaks); i++)
    {
        g_autofree gchar *value = g_strdup_printf(
            "name\nroom%sother:%s  setting: true%s", breaks[i], breaks[i],
            breaks[i]);
        g_autoptr(YamlNode) node = yaml_node_new_string(value);
        g_autoptr(YamlNode) root = build(node, PLACE_VALUE);
        g_autoptr(YamlNode) again = NULL;
        g_autofree gchar *text = NULL;

        /* the same, in the comments beside it */
        yaml_node_add_leading_comment(node, value);
        yaml_node_set_trailing_comment(node, value);

        text = render(root, TRUE, 2, NULL);
        again = parse(text, TRUE);

        g_assert_true(yaml_node_equal(root, again));
        g_assert_cmpuint(
            yaml_mapping_get_size(yaml_node_get_mapping(again)), ==, 2);
    }
}

/*
 * Random strings, from pieces that have each been trouble, in every
 * place, by both writers.  Seeded by GTest: a failure prints the seed.
 */
static void
test_fuzz_strings(void)
{
    static const gchar *const pieces[] = {
        " ", " ", "  ", "\t", "\n", "\n", "\n", "\r", "\r\n", "a", "word",
        "#", " #", ":", ": ", "-", "- ", "'", "\"", "\\", "|", ">", "?", "? ",
        "...", "---", "[", "]", "{", "}", ",", "&", "*", "!", "%", "@", "`",
        "\302\205", "\342\200\250", "\342\200\251", "\357\273\277",
        "\302\240", "\303\251", "\360\237\246\234", "\033", "\177", "\302\200",
        "\001", "0", "1", ".", "e", "~", "null", "true",
        "\357\277\277", "\356\200\200"
    };
    gint round;

    for (round = 0; round < 6000; round++)
    {
        g_autoptr(GString) value = g_string_new(NULL);
        gint n = g_test_rand_int_range(0, 14);
        YamlScalarStyle style = YAML_SCALAR_STYLE_ANY;

        while (n-- > 0)
            g_string_append(value, pieces[g_test_rand_int_range(
                0, G_N_ELEMENTS(pieces))]);

        /* PLAIN is a caller's word that the text is typed, so not here. */
        if (g_test_rand_bit())
            style = g_test_rand_int_range(YAML_SCALAR_STYLE_SINGLE_QUOTED,
                                          YAML_SCALAR_STYLE_FOLDED + 1);

        check_round_trip(value->str, style,
                         (guint)g_test_rand_int_range(2, 10),
                         g_test_rand_int_range(0, 4) != 0);
    }
}

/* A key longer than a reader looks for the ':' of. */
static void
test_long_key(void)
{
    static const guint lengths[] = { 999, 1000, 1001, 1024, 1025, 5000 };
    guint i;

    for (i = 0; i < G_N_ELEMENTS(lengths); i++)
    {
        g_autofree gchar *key = g_strnfill(lengths[i], 'k');
        g_autofree gchar *with_break = g_strconcat(key, "\n", NULL);

        check_round_trip(key, YAML_SCALAR_STYLE_ANY, 2, TRUE);
        check_round_trip(with_break, YAML_SCALAR_STYLE_ANY, 4, TRUE);
    }
}

/* Ordinary text keeps the form a person can read. */
static void
test_readable_forms(void)
{
    static const struct {
        const gchar *value;
        const gchar *text;
    } forms[] = {
        { "one\ntwo\n",     "k: |\n  one\n  two\n\n" },
        { "one\ntwo",       "k: |-\n  one\n  two\n\n" },
        { "one\n\n",        "k: |+\n  one\n\n" },
        { "  one\ntwo",     "k: |2-\n    one\n  two\n\n" },
        { "one",            "k: one\n" },
        { "a # b",          "k: 'a # b'\n" },
        { "a\033b",         "k: \"a\\x1Bb\"\n" },
        { "a\r\nb",         "k: \"a\\r\\nb\"\n" }
    };
    guint i;

    for (i = 0; i < G_N_ELEMENTS(forms); i++)
    {
        g_autoptr(YamlMapping) mapping = yaml_mapping_new();
        g_autoptr(YamlNode) root = NULL;
        g_autofree gchar *text = NULL;

        yaml_mapping_set_string_member(mapping, "k", forms[i].value);
        root = yaml_node_new_mapping(mapping);
        text = render(root, TRUE, 2, NULL);
        g_assert_cmpstr(text, ==, forms[i].text);
    }
}

/*
 * Bytes that are not UTF-8 have no spelling in YAML, so both writers
 * refuse them, as a value and as a key.  The key comes after another
 * entry: libyaml's emitter was given the event it had already freed.
 */
static void
test_not_utf8_is_refused(void)
{
    static const gchar *const values[] = {
        "a\377", "\300\200", "a\n\342\200", "\033\377", "\355\240\200"
    };
    guint i;
    guint comments;

    for (i = 0; i < G_N_ELEMENTS(values); i++)
    {
        for (comments = 0; comments < 2; comments++)
        {
            g_autoptr(YamlNode) node = yaml_node_new_string(values[i]);
            g_autoptr(YamlNode) as_value = build(node, PLACE_VALUE);
            g_autoptr(YamlMapping) mapping = yaml_mapping_new();
            g_autoptr(YamlNode) as_key = NULL;
            g_autoptr(GError) error = NULL;

            g_assert_null(render(as_value, comments == 1, 2, &error));
            g_assert_error(error, YAML_GENERATOR_ERROR,
                           YAML_GENERATOR_ERROR_EMIT);
            g_clear_error(&error);

            yaml_mapping_set_string_member(mapping, "first", "value");
            yaml_mapping_set_string_member(mapping, values[i], "value");
            as_key = yaml_node_new_mapping(mapping);

            g_assert_null(render(as_key, comments == 1, 2, &error));
            g_assert_error(error, YAML_GENERATOR_ERROR,
                           YAML_GENERATOR_ERROR_EMIT);
        }
    }
}

/*
 * Random documents: whatever is read, its values survive being written,
 * and writing what was just written changes nothing -- no comment is
 * made out of a value, and none is written twice.
 */
static void
test_fuzz_documents(void)
{
    static const gchar *const lines[] = {
        "k%u: v  # note\n",
        "k%u: \"\360\237\246\234\360\237\246\234\360\237\246\234 #chan\"\n",
        "k%u: '\303\251\303\251\303\251\303\251 #x'  # \303\251\n",
        "k%u: \"foo # bar\n  baz\n  # last\"\n",
        "k%u: |  # what to say\n  hello\n  # text\n",
        "k%u: |+\n  kept\n\n\n",
        "k%u: >-  # folded\n  a\n  b\n\n",
        "k%u: [1, # one\n  2]  # two\n",
        "k%u: [1, 2]  # both\n",
        "k%u: {a: 1, b: [x]}  # map\n",
        "k%u:\n  - id: a  # why\n    n: 1\n  - b # bee\n  # foot\n",
        "k%u:  # section\n  in: 1\n  # closing\n",
        "k%u:\n  # only comments\n",
        "k%u: plain\n  goes on  # here\n",
        "# whole line\n",
        "# mac\rk%u: 1  # after\r",
        "# nel\302\205",
        "#\n",
        "\n"
    };
    gint round;

    for (round = 0; round < 4000; round++)
    {
        g_autoptr(GString) source = g_string_new("start: 1\n");
        g_autoptr(YamlNode) first = NULL;
        g_autoptr(YamlNode) second = NULL;
        g_autofree gchar *once = NULL;
        g_autofree gchar *twice = NULL;
        guint n = (guint)g_test_rand_int_range(1, 8);
        guint i;

        for (i = 0; i < n; i++)
        {
            const gchar *line = lines[g_test_rand_int_range(
                0, G_N_ELEMENTS(lines))];
            g_auto(GStrv) parts = g_strsplit(line, "%u", 2);

            g_string_append(source, parts[0]);
            if (parts[1] != NULL)
                g_string_append_printf(source, "%u%s", i, parts[1]);
        }

        /* a file need not end in a newline */
        if (g_test_rand_bit())
            g_string_truncate(source, source->len - 1);
        if (!g_utf8_validate(source->str, -1, NULL))
            continue;

        first = parse(source->str, TRUE);
        once = render(first, TRUE, 2, NULL);
        second = parse(once, TRUE);
        twice = render(second, TRUE, 2, NULL);

        if (!yaml_node_equal(first, second) || g_strcmp0(once, twice) != 0)
            g_error("not stable:\n%s\n=== once\n%s\n=== twice\n%s",
                    source->str, once, twice);
    }
}

int
main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/writer/awkward-strings", test_awkward_strings);
    g_test_add_func("/writer/text-never-becomes-structure",
                    test_text_never_becomes_structure);
    g_test_add_func("/writer/fuzz-strings", test_fuzz_strings);
    g_test_add_func("/writer/long-key", test_long_key);
    g_test_add_func("/writer/readable-forms", test_readable_forms);
    g_test_add_func("/writer/not-utf8-is-refused", test_not_utf8_is_refused);
    g_test_add_func("/writer/fuzz-documents", test_fuzz_documents);

    return g_test_run();
}
