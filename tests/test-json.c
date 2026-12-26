/* test_json.c
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Unit tests for JSON-GLib interoperability.
 */

#include <glib.h>
#include <json-glib/json-glib.h>
#include <math.h>
#include "yaml-glib.h"

/* Test converting YamlNode to JsonNode - scalar */
static void
test_yaml_to_json_scalar(void)
{
    YamlNode *yaml_node;
    JsonNode *json_node;

    /* String */
    yaml_node = yaml_node_new_string("hello");
    json_node = yaml_node_to_json_node(yaml_node);
    g_assert_nonnull(json_node);
    g_assert_cmpint(json_node_get_node_type(json_node), ==, JSON_NODE_VALUE);
    g_assert_cmpstr(json_node_get_string(json_node), ==, "hello");
    json_node_unref(json_node);
    yaml_node_unref(yaml_node);

    /* Integer */
    yaml_node = yaml_node_new_int(42);
    json_node = yaml_node_to_json_node(yaml_node);
    g_assert_cmpint(json_node_get_int(json_node), ==, 42);
    json_node_unref(json_node);
    yaml_node_unref(yaml_node);

    /* Double */
    yaml_node = yaml_node_new_double(3.14);
    json_node = yaml_node_to_json_node(yaml_node);
    g_assert_cmpfloat_with_epsilon(json_node_get_double(json_node), 3.14, 0.01);
    json_node_unref(json_node);
    yaml_node_unref(yaml_node);

    /* Boolean */
    yaml_node = yaml_node_new_boolean(TRUE);
    json_node = yaml_node_to_json_node(yaml_node);
    g_assert_true(json_node_get_boolean(json_node));
    json_node_unref(json_node);
    yaml_node_unref(yaml_node);
}

/* Test converting YamlNode to JsonNode - null */
static void
test_yaml_to_json_null(void)
{
    YamlNode *yaml_node;
    JsonNode *json_node;

    yaml_node = yaml_node_new_null();
    json_node = yaml_node_to_json_node(yaml_node);
    g_assert_nonnull(json_node);
    g_assert_cmpint(json_node_get_node_type(json_node), ==, JSON_NODE_NULL);

    json_node_unref(json_node);
    yaml_node_unref(yaml_node);
}

/* Test converting YamlNode to JsonNode - mapping */
static void
test_yaml_to_json_mapping(void)
{
    YamlMapping *mapping;
    YamlNode *yaml_node;
    JsonNode *json_node;
    JsonObject *json_obj;

    mapping = yaml_mapping_new();
    yaml_mapping_set_string_member(mapping, "name", "Alice");
    yaml_mapping_set_int_member(mapping, "age", 30);

    yaml_node = yaml_node_new_mapping(mapping);
    json_node = yaml_node_to_json_node(yaml_node);

    g_assert_cmpint(json_node_get_node_type(json_node), ==, JSON_NODE_OBJECT);

    json_obj = json_node_get_object(json_node);
    g_assert_cmpstr(json_object_get_string_member(json_obj, "name"), ==, "Alice");
    g_assert_cmpint(json_object_get_int_member(json_obj, "age"), ==, 30);

    json_node_unref(json_node);
    yaml_node_unref(yaml_node);
    yaml_mapping_unref(mapping);
}

/* Test converting YamlNode to JsonNode - sequence */
static void
test_yaml_to_json_sequence(void)
{
    YamlSequence *sequence;
    YamlNode *yaml_node;
    JsonNode *json_node;
    JsonArray *json_array;

    sequence = yaml_sequence_new();
    yaml_sequence_add_string_element(sequence, "one");
    yaml_sequence_add_string_element(sequence, "two");
    yaml_sequence_add_string_element(sequence, "three");

    yaml_node = yaml_node_new_sequence(sequence);
    json_node = yaml_node_to_json_node(yaml_node);

    g_assert_cmpint(json_node_get_node_type(json_node), ==, JSON_NODE_ARRAY);

    json_array = json_node_get_array(json_node);
    g_assert_cmpuint(json_array_get_length(json_array), ==, 3);
    g_assert_cmpstr(json_array_get_string_element(json_array, 0), ==, "one");
    g_assert_cmpstr(json_array_get_string_element(json_array, 1), ==, "two");
    g_assert_cmpstr(json_array_get_string_element(json_array, 2), ==, "three");

    json_node_unref(json_node);
    yaml_node_unref(yaml_node);
    yaml_sequence_unref(sequence);
}

/* Test converting JsonNode to YamlNode - scalar */
static void
test_json_to_yaml_scalar(void)
{
    JsonNode *json_node;
    YamlNode *yaml_node;

    /* String */
    json_node = json_node_new(JSON_NODE_VALUE);
    json_node_set_string(json_node, "hello");
    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_cmpint(yaml_node_get_node_type(yaml_node), ==, YAML_NODE_SCALAR);
    g_assert_cmpstr(yaml_node_get_scalar(yaml_node), ==, "hello");
    yaml_node_unref(yaml_node);
    json_node_unref(json_node);

    /* Integer */
    json_node = json_node_new(JSON_NODE_VALUE);
    json_node_set_int(json_node, 42);
    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_cmpint(yaml_node_get_int(yaml_node), ==, 42);
    yaml_node_unref(yaml_node);
    json_node_unref(json_node);

    /* Double */
    json_node = json_node_new(JSON_NODE_VALUE);
    json_node_set_double(json_node, 3.14);
    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_cmpfloat_with_epsilon(yaml_node_get_double(yaml_node), 3.14, 0.01);
    yaml_node_unref(yaml_node);
    json_node_unref(json_node);

    /* Boolean */
    json_node = json_node_new(JSON_NODE_VALUE);
    json_node_set_boolean(json_node, TRUE);
    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_true(yaml_node_get_boolean(yaml_node));
    yaml_node_unref(yaml_node);
    json_node_unref(json_node);
}

/* Test converting JsonNode to YamlNode - null */
static void
test_json_to_yaml_null(void)
{
    JsonNode *json_node;
    YamlNode *yaml_node;

    json_node = json_node_new(JSON_NODE_NULL);
    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_cmpint(yaml_node_get_node_type(yaml_node), ==, YAML_NODE_NULL);

    yaml_node_unref(yaml_node);
    json_node_unref(json_node);
}

/* Test converting JsonNode to YamlNode - object */
static void
test_json_to_yaml_object(void)
{
    JsonNode *json_node;
    JsonObject *json_obj;
    YamlNode *yaml_node;
    YamlMapping *mapping;

    json_obj = json_object_new();
    json_object_set_string_member(json_obj, "name", "Bob");
    json_object_set_int_member(json_obj, "age", 25);

    json_node = json_node_new(JSON_NODE_OBJECT);
    json_node_take_object(json_node, json_obj);

    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_cmpint(yaml_node_get_node_type(yaml_node), ==, YAML_NODE_MAPPING);

    mapping = yaml_node_get_mapping(yaml_node);
    g_assert_cmpstr(yaml_mapping_get_string_member(mapping, "name"), ==, "Bob");
    g_assert_cmpint(yaml_mapping_get_int_member(mapping, "age"), ==, 25);

    yaml_node_unref(yaml_node);
    json_node_unref(json_node);
}

/* Test converting JsonNode to YamlNode - array */
static void
test_json_to_yaml_array(void)
{
    JsonNode *json_node;
    JsonArray *json_array;
    YamlNode *yaml_node;
    YamlSequence *sequence;
    YamlNode *element;

    json_array = json_array_new();
    json_array_add_string_element(json_array, "a");
    json_array_add_string_element(json_array, "b");
    json_array_add_string_element(json_array, "c");

    json_node = json_node_new(JSON_NODE_ARRAY);
    json_node_take_array(json_node, json_array);

    yaml_node = yaml_node_from_json_node(json_node);
    g_assert_cmpint(yaml_node_get_node_type(yaml_node), ==, YAML_NODE_SEQUENCE);

    sequence = yaml_node_get_sequence(yaml_node);
    g_assert_cmpuint(yaml_sequence_get_length(sequence), ==, 3);

    element = yaml_sequence_get_element(sequence, 0);
    g_assert_cmpstr(yaml_node_get_scalar(element), ==, "a");

    yaml_node_unref(yaml_node);
    json_node_unref(json_node);
}

/* Test nested structure conversion */
static void
test_nested_conversion(void)
{
    YamlParser *parser;
    YamlNode *yaml_root;
    JsonNode *json_node;
    YamlNode *yaml_converted;
    YamlMapping *mapping;
    GError *error = NULL;
    const gchar *yaml =
        "person:\n"
        "  name: Charlie\n"
        "  hobbies:\n"
        "    - reading\n"
        "    - coding\n";

    parser = yaml_parser_new();
    g_assert_true(yaml_parser_load_from_data(parser, yaml, -1, &error));

    yaml_root = yaml_parser_dup_root(parser);

    /* Convert to JSON and back */
    json_node = yaml_node_to_json_node(yaml_root);
    g_assert_nonnull(json_node);

    yaml_converted = yaml_node_from_json_node(json_node);
    g_assert_nonnull(yaml_converted);

    /* Verify structure is preserved */
    mapping = yaml_node_get_mapping(yaml_converted);
    g_assert_true(yaml_mapping_has_member(mapping, "person"));

    yaml_node_unref(yaml_root);
    yaml_node_unref(yaml_converted);
    json_node_unref(json_node);
    g_object_unref(parser);
}

/* Test document-level conversion */
static void
test_document_json_conversion(void)
{
    YamlParser *parser;
    YamlDocument *doc;
    JsonNode *json_node;
    YamlDocument *doc_from_json;
    YamlNode *root;
    YamlMapping *mapping;
    GError *error = NULL;
    const gchar *yaml = "key: value\n";

    parser = yaml_parser_new();
    g_assert_true(yaml_parser_load_from_data(parser, yaml, -1, &error));

    doc = yaml_parser_dup_document(parser, 0);

    /* Convert document to JSON */
    json_node = yaml_document_to_json_node(doc);
    g_assert_nonnull(json_node);

    /* Convert JSON back to document */
    doc_from_json = yaml_document_from_json_node(json_node);
    g_assert_nonnull(doc_from_json);

    root = yaml_document_get_root(doc_from_json);
    g_assert_cmpint(yaml_node_get_node_type(root), ==, YAML_NODE_MAPPING);

    mapping = yaml_node_get_mapping(root);
    g_assert_cmpstr(yaml_mapping_get_string_member(mapping, "key"), ==, "value");

    json_node_unref(json_node);
    g_object_unref(doc);
    g_object_unref(doc_from_json);
    g_object_unref(parser);
}

/*
 * A float is the core-schema grammar, the whole scalar or nothing, and no
 * non-finite number reaches JSON as one (VENTURE #904).  strtod took
 * nan, inf, Infinity and hex floats, and json-glib wrote the resulting
 * NaN and infinity as nan.0 and inf.0, so the whole reply failed to parse.
 */
static void
test_yaml_to_json_non_finite(void)
{
    g_autoptr(YamlParser) parser = yaml_parser_new();
    g_autoptr(GError) error = NULL;
    g_autoptr(JsonNode) json = NULL;
    g_autoptr(JsonParser) json_parser = json_parser_new();
    g_autofree gchar *text = NULL;
    g_autoptr(YamlNode) built_nan = NULL;
    g_autoptr(YamlNode) built_inf = NULL;
    g_autoptr(JsonNode) built_json = NULL;
    YamlMapping *mapping;
    JsonObject *object;
    static const gchar *const strings[] = {
        "nan", "inf", "Infinity", "hex", "lone_dot", "exponent_only", NULL
    };
    guint i;

    g_assert_true(yaml_parser_load_from_data(parser,
        "nan: nan\n"
        "inf: inf\n"
        "Infinity: Infinity\n"
        "hex: 0x1p4\n"
        "lone_dot: .\n"
        "exponent_only: 1e\n"
        "yaml_nan: .nan\n"
        "yaml_inf: .inf\n"
        "yaml_ninf: -.Inf\n"
        "half: .5\n"
        "trailing_dot: 5.\n"
        "exponent: -1.5E+3\n",
        -1, &error));
    g_assert_no_error(error);

    json = yaml_node_to_json_node(yaml_parser_get_root(parser));
    text = json_to_string(json, FALSE);
    g_assert_true(json_parser_load_from_data(json_parser, text, -1, &error));
    g_assert_no_error(error);

    object = json_node_get_object(json);
    for (i = 0; strings[i] != NULL; i++)
    {
        JsonNode *member = json_object_get_member(object, strings[i]);

        g_assert_cmpint(json_node_get_value_type(member), ==, G_TYPE_STRING);
    }

    /* the YAML spellings are floats, and go out as their text */
    g_assert_cmpstr(json_object_get_string_member(object, "yaml_nan"), ==,
                    ".nan");
    g_assert_cmpstr(json_object_get_string_member(object, "yaml_inf"), ==,
                    ".inf");
    g_assert_cmpstr(json_object_get_string_member(object, "yaml_ninf"), ==,
                    "-.Inf");
    g_assert_cmpfloat(json_object_get_double_member(object, "half"), ==, 0.5);
    g_assert_cmpfloat(json_object_get_double_member(object, "trailing_dot"),
                      ==, 5.0);
    g_assert_cmpfloat(json_object_get_double_member(object, "exponent"), ==,
                      -1500.0);

    mapping = yaml_node_get_mapping(yaml_parser_get_root(parser));
    g_assert_true(isnan(yaml_mapping_get_double_member(mapping, "yaml_nan")));
    g_assert_true(isinf(yaml_mapping_get_double_member(mapping, "yaml_inf")));
    g_assert_cmpfloat(yaml_mapping_get_double_member(mapping, "yaml_ninf"),
                      <, 0.0);
    g_assert_cmpfloat(yaml_mapping_get_double_member(mapping, "Infinity"),
                      ==, 0.0);
    g_assert_cmpfloat(yaml_mapping_get_double_member(mapping, "hex"), ==, 0.0);

    /* a non-finite double built in code is spelled the YAML way */
    built_nan = yaml_node_new_double(NAN);
    built_inf = yaml_node_new_double(-INFINITY);
    g_assert_cmpstr(yaml_node_get_string(built_nan), ==, ".nan");
    g_assert_cmpstr(yaml_node_get_string(built_inf), ==, "-.inf");
    built_json = yaml_node_to_json_node(built_inf);
    g_assert_cmpstr(json_node_get_string(built_json), ==, "-.inf");
}

/*
 * A JSON string stays a string, and a quoted YAML scalar is the string it
 * spells, while the typed getters still read what the text says
 * (VENTURE #905).  "yes" came back from JSON as true and "0x10" as 16.
 */
static void
test_json_strings_stay_strings(void)
{
    g_autoptr(JsonNode) input = json_from_string(
        "[\"yes\",\"0x10\",\"true\",\"\",\"null\",7,false]", NULL);
    g_autoptr(YamlNode) yaml = yaml_node_from_json_node(input);
    g_autoptr(JsonNode) back = yaml_node_to_json_node(yaml);
    g_autoptr(YamlParser) parser = yaml_parser_new();
    g_autoptr(GError) error = NULL;
    g_autoptr(JsonNode) parsed_json = NULL;
    g_autofree gchar *text = NULL;
    YamlSequence *sequence;
    YamlMapping *mapping;
    JsonObject *object;

    text = json_to_string(back, FALSE);
    g_assert_cmpstr(text, ==,
                    "[\"yes\",\"0x10\",\"true\",\"\",\"null\",7,false]");

    /* the getters read what the text spells */
    sequence = yaml_node_get_sequence(yaml);
    g_assert_true(yaml_node_get_boolean(yaml_sequence_get_element(sequence,
                                                                  0)));
    g_assert_cmpint(yaml_node_get_int(yaml_sequence_get_element(sequence, 1)),
                    ==, 16);

    g_assert_true(yaml_parser_load_from_data(parser,
        "single: 'yes'\n"
        "double: \"42\"\n"
        "block: |-\n"
        "  true\n"
        "plain_bool: yes\n"
        "plain_int: 42\n",
        -1, &error));
    g_assert_no_error(error);
    parsed_json = yaml_node_to_json_node(yaml_parser_get_root(parser));
    object = json_node_get_object(parsed_json);
    g_assert_cmpstr(json_object_get_string_member(object, "single"), ==,
                    "yes");
    g_assert_cmpstr(json_object_get_string_member(object, "double"), ==,
                    "42");
    g_assert_cmpstr(json_object_get_string_member(object, "block"), ==,
                    "true");
    g_assert_true(json_object_get_boolean_member(object, "plain_bool"));
    g_assert_cmpint(json_object_get_int_member(object, "plain_int"), ==, 42);

    mapping = yaml_node_get_mapping(yaml_parser_get_root(parser));
    g_assert_true(yaml_mapping_get_boolean_member(mapping, "single"));
    g_assert_cmpint(yaml_mapping_get_int_member(mapping, "double"), ==, 42);
    g_assert_true(yaml_mapping_get_boolean_member(mapping, "block"));
}

/*
 * A scalar in a quoted or block style is the string it spells, whether the
 * parser met it or the program built it; the generator writes it so too.
 */
static void
test_yaml_to_json_quoted(void)
{
    static const YamlScalarStyle styles[] = {
        YAML_SCALAR_STYLE_SINGLE_QUOTED, YAML_SCALAR_STYLE_DOUBLE_QUOTED,
        YAML_SCALAR_STYLE_LITERAL, YAML_SCALAR_STYLE_FOLDED
    };
    static const gchar *const texts[] = { "0123", "true", "1.5" };
    guint i;
    guint j;

    for (i = 0; i < G_N_ELEMENTS(styles); i++)
    {
        for (j = 0; j < G_N_ELEMENTS(texts); j++)
        {
            g_autoptr(YamlNode) built = yaml_node_new_scalar(texts[j],
                                                             styles[i]);
            g_autoptr(YamlNode) copy = yaml_node_copy(built);
            g_autoptr(JsonNode) json = yaml_node_to_json_node(copy);

            g_assert_true(json_node_get_value_type(json) == G_TYPE_STRING);
            g_assert_cmpstr(json_node_get_string(json), ==, texts[j]);
        }
    }

    {
        g_autoptr(YamlParser) parser = yaml_parser_new();
        g_autoptr(GError) error = NULL;
        g_autoptr(JsonNode) json = NULL;
        JsonObject *object;

        g_assert_true(yaml_parser_load_from_data(
            parser,
            "id: \"0123\"\nflag: 'true'\nblock: |-\n  42\nplain: 42\n",
            -1, &error));
        json = yaml_node_to_json_node(yaml_parser_get_root(parser));
        object = json_node_get_object(json);
        g_assert_cmpstr(json_object_get_string_member(object, "id"),
                        ==, "0123");
        g_assert_cmpstr(json_object_get_string_member(object, "flag"),
                        ==, "true");
        g_assert_cmpstr(json_object_get_string_member(object, "block"),
                        ==, "42");
        g_assert_cmpint(json_object_get_int_member(object, "plain"), ==, 42);
    }
}

int
main(
    int   argc,
    char *argv[]
)
{
    g_test_init(&argc, &argv, NULL);

    /* YAML to JSON tests */
    g_test_add_func("/json/yaml_to_json/scalar", test_yaml_to_json_scalar);
    g_test_add_func("/json/yaml_to_json/null", test_yaml_to_json_null);
    g_test_add_func("/json/yaml_to_json/mapping", test_yaml_to_json_mapping);
    g_test_add_func("/json/yaml_to_json/sequence", test_yaml_to_json_sequence);
    g_test_add_func("/json/yaml_to_json/non-finite",
                    test_yaml_to_json_non_finite);

    /* JSON to YAML tests */
    g_test_add_func("/json/json_to_yaml/scalar", test_json_to_yaml_scalar);
    g_test_add_func("/json/json_to_yaml/null", test_json_to_yaml_null);
    g_test_add_func("/json/json_to_yaml/object", test_json_to_yaml_object);
    g_test_add_func("/json/json_to_yaml/array", test_json_to_yaml_array);
    g_test_add_func("/json/json_to_yaml/strings-stay-strings",
                    test_json_strings_stay_strings);

    /* Integration tests */
    g_test_add_func("/json/nested_conversion", test_nested_conversion);
    g_test_add_func("/json/document_conversion", test_document_json_conversion);
    g_test_add_func("/json/yaml_to_json/quoted-is-a-string",
                    test_yaml_to_json_quoted);

    return g_test_run();
}
