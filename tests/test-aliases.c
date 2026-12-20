/* test-aliases.c
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Shared subtrees: the parser keeps an alias as a second reference to
 * the node its anchor names, so a few hundred bytes can describe a tree
 * of millions of nodes.  Copying keeps the sharing; writing the tree out
 * (YAML or JSON) counts the expansion first and refuses past
 * YAML_NODE_MAX_ALIAS_EXPANSION (VENTURE #746).
 *
 * The documents here are sized to fail cheaply if the bound is ever
 * removed: the over-budget one expands to about 1.4 million nodes, which
 * a regressed build writes out in a few hundred megabytes rather than
 * the 9^9 of the document that reported the bug.
 */

#include <glib.h>
#include <json-glib/json-glib.h>
#include <string.h>
#include "yaml-glib.h"

/*
 * laughs_document:
 * @levels: how many anchored levels
 * @width: how many references each level makes to the one below
 *
 * l0: &l0 [x, x, ...]           (@width scalars)
 * l1: &l1 [*l0, *l0, ...]       (@width aliases)
 * ...
 *
 * The last level expands to (width^(levels+1) - 1) / (width - 1) nodes.
 */
static gchar *
laughs_document(
    guint levels,
    guint width
)
{
    GString *text;
    guint level;
    guint i;

    text = g_string_new(NULL);
    for (level = 0; level < levels; level++)
    {
        g_string_append_printf(text, "l%u: &l%u [", level, level);
        for (i = 0; i < width; i++)
        {
            if (i > 0)
                g_string_append(text, ", ");
            if (level == 0)
                g_string_append(text, "x");
            else
                g_string_append_printf(text, "*l%u", level - 1);
        }
        g_string_append(text, "]\n");
    }

    return g_string_free(text, FALSE);
}

static YamlNode *
parse_root(const gchar *text)
{
    g_autoptr(YamlParser) parser = yaml_parser_new();
    g_autoptr(GError) error = NULL;

    /* these tests are about what happens after a hostile load succeeds */
    yaml_parser_set_max_alias_expansion(parser, 0);
    g_assert_true(yaml_parser_load_from_data(parser, text, -1, &error));
    g_assert_no_error(error);

    return yaml_parser_dup_root(parser);
}

/* the copy shares what the original shares, so it is no bigger */
static void
test_copy_keeps_sharing(void)
{
    g_autofree gchar *text = laughs_document(10, 4);
    g_autoptr(YamlNode) root = parse_root(text);
    g_autoptr(YamlNode) copy = NULL;
    YamlSequence *top;
    YamlSequence *source_top;

    copy = yaml_node_copy(root);
    g_assert_nonnull(copy);
    g_assert_true(copy != root);

    top = yaml_mapping_get_sequence_member(yaml_node_get_mapping(copy), "l9");
    source_top =
        yaml_mapping_get_sequence_member(yaml_node_get_mapping(root), "l9");
    g_assert_nonnull(top);
    g_assert_cmpuint(yaml_sequence_get_length(top), ==, 4);

    /* every alias in the copy is the one copied node, not four copies */
    g_assert_true(yaml_sequence_get_element(top, 0) ==
                  yaml_sequence_get_element(top, 3));
    /* and it is the copy of l8, not the original l8 */
    g_assert_true(yaml_sequence_get_element(top, 0) ==
                  yaml_mapping_get_member(yaml_node_get_mapping(copy), "l8"));
    g_assert_true(yaml_sequence_get_element(top, 0) !=
                  yaml_sequence_get_element(source_top, 0));
}

/* a tree built by hand that contains itself is copied as the same cycle */
static void
test_copy_cycle(void)
{
    g_autoptr(YamlNode) node = yaml_node_new_mapping(NULL);
    g_autoptr(YamlNode) copy = NULL;
    YamlMapping *copied;

    yaml_mapping_set_member(yaml_node_get_mapping(node), "self", node);

    copy = yaml_node_copy(node);
    copied = yaml_node_get_mapping(copy);
    g_assert_true(yaml_mapping_get_member(copied, "self") == copy);

    /* break both cycles, or neither tree is ever freed */
    yaml_mapping_remove_member(copied, "self");
    yaml_mapping_remove_member(yaml_node_get_mapping(node), "self");
}

/* the generator refuses with an error instead of writing it all out */
static void
test_generator_refuses_expansion(void)
{
    g_autofree gchar *text = laughs_document(10, 4);
    g_autoptr(YamlNode) root = parse_root(text);
    g_autoptr(YamlGenerator) generator = yaml_generator_new();
    g_autoptr(GError) error = NULL;
    g_autofree gchar *out = NULL;

    yaml_generator_set_root(generator, root);
    out = yaml_generator_to_data(generator, NULL, &error);
    g_assert_null(out);
    g_assert_error(error, YAML_GENERATOR_ERROR,
                   YAML_GENERATOR_ERROR_EXPANSION);

    /* the comment-preserving writer is the other path and is bounded too */
    g_clear_error(&error);
    yaml_generator_set_emit_comments(generator, TRUE);
    out = yaml_generator_to_data(generator, NULL, &error);
    g_assert_null(out);
    g_assert_error(error, YAML_GENERATOR_ERROR,
                   YAML_GENERATOR_ERROR_EXPANSION);
}

/* and so does the conversion to JSON */
static void
test_json_refuses_expansion(void)
{
    g_autofree gchar *text = laughs_document(10, 4);
    g_autoptr(YamlNode) root = parse_root(text);
    g_autoptr(GError) error = NULL;
    JsonNode *json;

    json = yaml_node_to_json_node_full(root, &error);
    g_assert_null(json);
    g_assert_error(error, YAML_GENERATOR_ERROR,
                   YAML_GENERATOR_ERROR_EXPANSION);
}

/* the old entry point says so and returns NULL rather than aborting */
static void
test_json_legacy_returns_null(void)
{
    if (g_test_subprocess())
    {
        g_autofree gchar *text = laughs_document(10, 4);
        g_autoptr(YamlNode) root = parse_root(text);

        /* the warning is the report; it must not be what stops us here */
        g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
        g_assert_null(yaml_node_to_json_node(root));
        return;
    }

    g_test_trap_subprocess(NULL, 60 * G_USEC_PER_SEC, 0);
    g_test_trap_assert_passed();
    g_test_trap_assert_stderr("*yaml_node_to_json_node*Aliases expand*");
}

/* a cycle cannot be written out at all, and is an error, not a crash */
static void
test_cycle_refused(void)
{
    g_autoptr(YamlNode) node = yaml_node_new_mapping(NULL);
    g_autoptr(YamlGenerator) generator = yaml_generator_new();
    g_autoptr(GError) error = NULL;
    g_autofree gchar *out = NULL;
    JsonNode *json;

    yaml_mapping_set_member(yaml_node_get_mapping(node), "self", node);

    yaml_generator_set_root(generator, node);
    out = yaml_generator_to_data(generator, NULL, &error);
    g_assert_null(out);
    g_assert_error(error, YAML_GENERATOR_ERROR,
                   YAML_GENERATOR_ERROR_EXPANSION);
    g_clear_error(&error);

    json = yaml_node_to_json_node_full(node, &error);
    g_assert_null(json);
    g_assert_error(error, YAML_GENERATOR_ERROR,
                   YAML_GENERATOR_ERROR_EXPANSION);

    g_clear_object(&generator);
    yaml_mapping_remove_member(yaml_node_get_mapping(node), "self");
}

/* ordinary aliases, well inside the budget, are still written out in full */
static void
test_ordinary_aliases_expand(void)
{
    g_autoptr(YamlNode) root = parse_root(
        "base: &b {a: 1}\n"
        "x: *b\n"
        "y: *b\n");
    g_autoptr(YamlGenerator) generator = yaml_generator_new();
    g_autoptr(GError) error = NULL;
    g_autofree gchar *out = NULL;
    g_autoptr(JsonNode) json = NULL;
    JsonObject *object;

    yaml_generator_set_root(generator, root);
    out = yaml_generator_to_data(generator, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(out);
    g_assert_nonnull(strstr(out, "x:"));
    g_assert_nonnull(strstr(strstr(out, "y:"), "a: 1"));

    json = yaml_node_to_json_node_full(root, &error);
    g_assert_no_error(error);
    object = json_node_get_object(json);
    g_assert_cmpint(json_object_get_int_member(
        json_object_get_object_member(object, "y"), "a"), ==, 1);
}

/* just under the budget is allowed: the limit is on the expansion only */
static void
test_under_budget_expands(void)
{
    g_autofree gchar *text = laughs_document(9, 4);
    g_autoptr(YamlNode) root = parse_root(text);
    g_autoptr(GError) error = NULL;
    g_autoptr(JsonNode) json = NULL;
    JsonArray *top;

    json = yaml_node_to_json_node_full(root, &error);
    g_assert_no_error(error);
    top = json_object_get_array_member(json_node_get_object(json), "l8");
    g_assert_cmpuint(json_array_get_length(top), ==, 4);
}

/*
 * Equality, hashing and schema validation follow references too, and
 * without memoising them a bomb costs exponential time rather than
 * memory (VENTURE #835).  Each runs in a subprocess with a deadline, so
 * a regression is a failure, not a test that runs for hours: width 9
 * nested 12 deep is 9^12 visits the old way and a few dozen now.
 */
#define BOMB_LEVELS (12)
#define BOMB_WIDTH (9)
#define BOMB_DEADLINE (10 * G_USEC_PER_SEC)

static void
test_equal_memoised(void)
{
    g_autofree gchar *text = NULL;
    g_autofree gchar *other_text = NULL;
    g_autoptr(YamlNode) a = NULL;
    g_autoptr(YamlNode) b = NULL;
    g_autoptr(YamlNode) c = NULL;

    if (!g_test_subprocess())
    {
        g_test_trap_subprocess(NULL, BOMB_DEADLINE, 0);
        g_test_trap_assert_passed();
        return;
    }

    text = laughs_document(BOMB_LEVELS, BOMB_WIDTH);
    a = parse_root(text);
    b = parse_root(text);
    g_assert_true(a != b);
    g_assert_true(yaml_node_equal(a, b));
    g_assert_true(yaml_mapping_equal(yaml_node_get_mapping(a),
                                     yaml_node_get_mapping(b)));

    /* still a comparison: one leaf differs, under every alias */
    other_text = g_strdup(text);
    *strchr(other_text, 'x') = 'y';
    c = parse_root(other_text);
    g_assert_false(yaml_node_equal(a, c));
    g_assert_false(yaml_sequence_equal(
        yaml_mapping_get_sequence_member(yaml_node_get_mapping(a), "l11"),
        yaml_mapping_get_sequence_member(yaml_node_get_mapping(c), "l11")));
}

static void
test_hash_memoised(void)
{
    g_autofree gchar *text = NULL;
    g_autoptr(YamlNode) a = NULL;
    g_autoptr(YamlNode) b = NULL;
    YamlSequence *top;

    if (!g_test_subprocess())
    {
        g_test_trap_subprocess(NULL, BOMB_DEADLINE, 0);
        g_test_trap_assert_passed();
        return;
    }

    text = laughs_document(BOMB_LEVELS, BOMB_WIDTH);
    a = parse_root(text);
    b = parse_root(text);
    top = yaml_mapping_get_sequence_member(yaml_node_get_mapping(a), "l11");

    /* equal trees hash alike, through either entry point */
    g_assert_cmpuint(yaml_node_hash(a), ==, yaml_node_hash(b));
    g_assert_cmpuint(yaml_sequence_hash(top), ==, yaml_sequence_hash(
        yaml_mapping_get_sequence_member(yaml_node_get_mapping(b), "l11")));
}

static void
test_schema_memoised(void)
{
    g_autofree gchar *text = NULL;
    g_autoptr(YamlNode) root = NULL;
    g_autoptr(GPtrArray) schemas = NULL;
    g_autoptr(GError) error = NULL;
    YamlSchema *schema;
    YamlNode *top;
    guint level;

    if (!g_test_subprocess())
    {
        g_test_trap_subprocess(NULL, BOMB_DEADLINE, 0);
        g_test_trap_assert_passed();
        return;
    }

    text = laughs_document(BOMB_LEVELS, BOMB_WIDTH);
    root = parse_root(text);
    top = yaml_mapping_get_member(yaml_node_get_mapping(root), "l11");

    /* one schema per level: a sequence of the level below */
    schemas = g_ptr_array_new_with_free_func(g_object_unref);
    schema = yaml_schema_new_for_sequence();
    yaml_schema_set_element_type(schema, YAML_NODE_SCALAR);
    g_ptr_array_add(schemas, schema);
    for (level = 1; level < BOMB_LEVELS; level++)
    {
        schema = yaml_schema_new_for_sequence();
        yaml_schema_set_element_type(schema, YAML_NODE_SEQUENCE);
        yaml_schema_set_element_schema(
            schema, g_ptr_array_index(schemas, level - 1));
        g_ptr_array_add(schemas, schema);
    }

    g_assert_true(yaml_schema_validate(schema, top, &error));
    g_assert_no_error(error);

    /* and a failure deep under every alias is still found, with a path */
    yaml_schema_set_max_length(g_ptr_array_index(schemas, 0), 2);
    g_assert_false(yaml_schema_validate(schema, top, &error));
    g_assert_error(error, YAML_SCHEMA_ERROR,
                   YAML_SCHEMA_ERROR_CONSTRAINT_VIOLATION);
    g_assert_nonnull(strstr(error->message, "$[0][0]"));
}

/* two different trees that each contain themselves compare and hash */
static void
test_equal_hash_cycles(void)
{
    g_autoptr(YamlNode) a = yaml_node_new_sequence(NULL);
    g_autoptr(YamlNode) b = yaml_node_new_sequence(NULL);

    yaml_sequence_add_element(yaml_node_get_sequence(a), a);
    yaml_sequence_add_element(yaml_node_get_sequence(b), b);

    g_assert_true(yaml_node_equal(a, b));
    g_assert_cmpuint(yaml_node_hash(a), ==, yaml_node_hash(b));

    /* break both cycles, or neither tree is ever freed */
    yaml_sequence_remove_element(yaml_node_get_sequence(a), 0);
    yaml_sequence_remove_element(yaml_node_get_sequence(b), 0);
}

int
main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/aliases/copy-keeps-sharing", test_copy_keeps_sharing);
    g_test_add_func("/aliases/copy-cycle", test_copy_cycle);
    g_test_add_func("/aliases/generator-refuses-expansion",
                    test_generator_refuses_expansion);
    g_test_add_func("/aliases/json-refuses-expansion",
                    test_json_refuses_expansion);
    g_test_add_func("/aliases/json-legacy-returns-null",
                    test_json_legacy_returns_null);
    g_test_add_func("/aliases/cycle-refused", test_cycle_refused);
    g_test_add_func("/aliases/ordinary-aliases-expand",
                    test_ordinary_aliases_expand);
    g_test_add_func("/aliases/under-budget-expands",
                    test_under_budget_expands);
    g_test_add_func("/aliases/equal-memoised", test_equal_memoised);
    g_test_add_func("/aliases/hash-memoised", test_hash_memoised);
    g_test_add_func("/aliases/schema-memoised", test_schema_memoised);
    g_test_add_func("/aliases/equal-hash-cycles", test_equal_hash_cycles);

    return g_test_run();
}
