/* yaml-node.c
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * YamlNode implementation.
 */

#include "yaml-node.h"
#include "yaml-mapping.h"
#include "yaml-sequence.h"
#include "yaml-private.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>

G_DEFINE_BOXED_TYPE(YamlNode, yaml_node,
                    yaml_node_ref, yaml_node_unref)

/*
 * Internal helper to clear node contents without freeing the node.
 */
void
yaml_node_clear_internal(YamlNode *node)
{
    g_return_if_fail(node != NULL);

    g_clear_pointer(&node->tag, g_free);
    g_clear_pointer(&node->anchor, g_free);
    g_clear_pointer(&node->leading_comments, g_ptr_array_unref);
    g_clear_pointer(&node->trailing_comment, g_free);
    g_clear_pointer(&node->foot_comments, g_ptr_array_unref);

    switch (node->type)
    {
        case YAML_NODE_MAPPING:
            g_clear_pointer(&node->data.mapping, yaml_mapping_unref);
            break;

        case YAML_NODE_SEQUENCE:
            g_clear_pointer(&node->data.sequence, yaml_sequence_unref);
            break;

        case YAML_NODE_SCALAR:
            g_clear_pointer(&node->data.scalar.value, g_free);
            break;

        case YAML_NODE_NULL:
        default:
            break;
    }
}

/*
 * parse_core_int:
 * @text: a plain scalar
 * @out: (out): the value
 *
 * Integers of the YAML 1.2 core schema: decimal with an optional sign,
 * 0x hexadecimal and 0o octal. The whole scalar must be the number, and
 * values outside gint64 are not integers.
 *
 * Returns: %TRUE when @text is an integer
 */
static gboolean
parse_core_int(
    const gchar *text,
    gint64      *out
)
{
    guint64 magnitude;

    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'o'))
    {
        if (!g_ascii_string_to_unsigned(text + 2, text[1] == 'x' ? 16 : 8,
                                        0, G_MAXINT64, &magnitude, NULL))
            return FALSE;
        /* the unsigned parser takes a leading sign; the core schema does not */
        if (text[2] == '+' || text[2] == '-')
            return FALSE;
        *out = (gint64)magnitude;
        return TRUE;
    }
    return g_ascii_string_to_signed(text, 10, G_MININT64, G_MAXINT64, out, NULL);
}

/*
 * parse_core_float:
 * @text: a plain scalar
 * @out: (out): the value
 *
 * Reads @text as a YAML 1.2 core-schema float, the whole scalar or
 * nothing:
 *
 *   [-+]? ( \. [0-9]+ | [0-9]+ ( \. [0-9]* )? ) ( [eE] [-+]? [0-9]+ )?
 *   [-+]? \. ( inf | Inf | INF )
 *   \. ( nan | NaN | NAN )
 *
 * g_ascii_strtod() alone also takes nan, inf, Infinity, hex floats and
 * leading blanks, so a person named Nan or a description reading
 * "Infinity" became a double -- and json-glib writes a non-finite double
 * as nan.0 / inf.0, which is not JSON, so one such field made a whole
 * JSON reply unparseable (VENTURE #904).
 *
 * Returns: %TRUE when @text is a float
 */
static gboolean
parse_core_float(
    const gchar *text,
    gdouble     *out
)
{
    const gchar *p;
    gboolean negative;
    gboolean digits;

    p = text;
    negative = (*p == '-');
    if (*p == '-' || *p == '+')
        p++;

    /* the non-finite spellings; only infinity takes a sign */
    if (*p == '.' && (g_str_equal(p + 1, "inf") || g_str_equal(p + 1, "Inf") ||
                      g_str_equal(p + 1, "INF")))
    {
        *out = negative ? -INFINITY : INFINITY;
        return TRUE;
    }
    if (p == text && (g_str_equal(p, ".nan") || g_str_equal(p, ".NaN") ||
                      g_str_equal(p, ".NAN")))
    {
        *out = NAN;
        return TRUE;
    }

    /* mantissa: digits with an optional fraction, or a fraction alone */
    digits = FALSE;
    while (g_ascii_isdigit(*p))
    {
        p++;
        digits = TRUE;
    }
    if (*p == '.')
    {
        p++;
        if (!digits && !g_ascii_isdigit(*p))
            return FALSE;
        while (g_ascii_isdigit(*p))
        {
            p++;
            digits = TRUE;
        }
    }
    if (!digits)
        return FALSE;

    /* exponent */
    if (*p == 'e' || *p == 'E')
    {
        p++;
        if (*p == '-' || *p == '+')
            p++;
        if (!g_ascii_isdigit(*p))
            return FALSE;
        while (g_ascii_isdigit(*p))
            p++;
    }
    if (*p != '\0')
        return FALSE;

    /* the grammar is a subset of what strtod reads, so it reads it all */
    *out = g_ascii_strtod(text, NULL);
    return TRUE;
}

/*
 * parse_plain_boolean:
 * @text: a plain scalar
 * @out: (out): the value
 *
 * The spellings a plain scalar is read as a boolean by: the YAML 1.2
 * core forms plus the YAML 1.1 yes/no/on/off, which this library has
 * always accepted.
 *
 * Returns: %TRUE when @text is a boolean
 */
static gboolean
parse_plain_boolean(
    const gchar *text,
    gboolean    *out
)
{
    if (g_str_equal(text, "true") || g_str_equal(text, "True") ||
        g_str_equal(text, "TRUE") || g_str_equal(text, "yes") ||
        g_str_equal(text, "Yes") || g_str_equal(text, "YES") ||
        g_str_equal(text, "on") || g_str_equal(text, "On") ||
        g_str_equal(text, "ON"))
    {
        *out = TRUE;
        return TRUE;
    }

    if (g_str_equal(text, "false") || g_str_equal(text, "False") ||
        g_str_equal(text, "FALSE") || g_str_equal(text, "no") ||
        g_str_equal(text, "No") || g_str_equal(text, "NO") ||
        g_str_equal(text, "off") || g_str_equal(text, "Off") ||
        g_str_equal(text, "OFF"))
    {
        *out = FALSE;
        return TRUE;
    }

    return FALSE;
}

/*
 * Internal helper to parse scalar string to typed values.
 */
void
yaml_node_parse_scalar_internal(YamlNode *node)
{
    const gchar *value;

    g_return_if_fail(node != NULL);
    g_return_if_fail(node->type == YAML_NODE_SCALAR);

    value = node->data.scalar.value;
    if (value == NULL)
        return;

    /* Reset cached values */
    node->data.scalar.has_int = FALSE;
    node->data.scalar.has_double = FALSE;
    node->data.scalar.has_boolean = FALSE;

    /* Try boolean */
    if (parse_plain_boolean(value, &node->data.scalar.boolean_value))
    {
        node->data.scalar.has_boolean = TRUE;
        return;
    }

    /* Try integer */
    if (parse_core_int(value, &node->data.scalar.int_value))
    {
        node->data.scalar.has_int = TRUE;
        node->data.scalar.has_double = TRUE;
        node->data.scalar.double_value = (gdouble)node->data.scalar.int_value;
        return;
    }

    /* Try double */
    if (parse_core_float(value, &node->data.scalar.double_value))
    {
        node->data.scalar.has_double = TRUE;
        return;
    }
}

gboolean
yaml_scalar_text_reads_as_null(const gchar *text)
{
    return text == NULL || text[0] == '\0' || g_str_equal(text, "~") ||
           g_ascii_strcasecmp(text, "null") == 0;
}

gboolean
yaml_scalar_text_is_typed(const gchar *text)
{
    gboolean boolean_value;
    gint64 int_value;
    gdouble double_value;

    return yaml_scalar_text_reads_as_null(text) ||
           parse_plain_boolean(text, &boolean_value) ||
           parse_core_int(text, &int_value) ||
           parse_core_float(text, &double_value);
}

void
yaml_node_mark_string_internal(YamlNode *node)
{
    g_return_if_fail(node != NULL);

    if (node->type != YAML_NODE_SCALAR)
        return;

    node->data.scalar.has_int = FALSE;
    node->data.scalar.has_double = FALSE;
    node->data.scalar.has_boolean = FALSE;
}

YamlNode *
yaml_node_alloc(void)
{
    YamlNode *node;

    node = g_slice_new0(YamlNode);
    node->ref_count = 1;
    node->type = YAML_NODE_NULL;
    node->immutable = FALSE;
    node->parent = NULL;
    node->tag = NULL;
    node->anchor = NULL;

    return node;
}

YamlNode *
yaml_node_new(YamlNodeType type)
{
    YamlNode *node;

    node = yaml_node_alloc();
    yaml_node_init(node, type);

    return node;
}

YamlNode *
yaml_node_init(
    YamlNode    *node,
    YamlNodeType type
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = type;

    switch (type)
    {
        case YAML_NODE_MAPPING:
            node->data.mapping = yaml_mapping_new();
            break;

        case YAML_NODE_SEQUENCE:
            node->data.sequence = yaml_sequence_new();
            break;

        case YAML_NODE_SCALAR:
            node->data.scalar.value = NULL;
            node->data.scalar.style = YAML_SCALAR_STYLE_ANY;
            node->data.scalar.has_int = FALSE;
            node->data.scalar.has_double = FALSE;
            node->data.scalar.has_boolean = FALSE;
            break;

        case YAML_NODE_NULL:
        default:
            break;
    }

    return node;
}

YamlNode *
yaml_node_init_mapping(
    YamlNode    *node,
    YamlMapping *mapping
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_MAPPING;

    if (mapping != NULL)
        node->data.mapping = yaml_mapping_ref(mapping);
    else
        node->data.mapping = yaml_mapping_new();

    return node;
}

YamlNode *
yaml_node_init_sequence(
    YamlNode     *node,
    YamlSequence *sequence
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_SEQUENCE;

    if (sequence != NULL)
        node->data.sequence = yaml_sequence_ref(sequence);
    else
        node->data.sequence = yaml_sequence_new();

    return node;
}

YamlNode *
yaml_node_init_string(
    YamlNode    *node,
    const gchar *value
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_SCALAR;
    node->data.scalar.value = g_strdup(value);
    node->data.scalar.style = YAML_SCALAR_STYLE_ANY;
    yaml_node_parse_scalar_internal(node);

    return node;
}

YamlNode *
yaml_node_init_int(
    YamlNode *node,
    gint64    value
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_SCALAR;
    node->data.scalar.value = g_strdup_printf("%" G_GINT64_FORMAT, value);
    node->data.scalar.style = YAML_SCALAR_STYLE_PLAIN;
    node->data.scalar.has_int = TRUE;
    node->data.scalar.int_value = value;
    node->data.scalar.has_double = TRUE;
    node->data.scalar.double_value = (gdouble)value;
    node->data.scalar.has_boolean = FALSE;

    return node;
}

/*
 * format_double:
 * @value: a finite number
 *
 * The shorter of the two spellings that read back as @value: fifteen
 * significant digits when they are enough, else the seventeen that always
 * are.  "%g" kept six, so 123456.78 was stored as 123457, and it wrote
 * the locale's decimal comma, which is not a YAML number.
 *
 * Returns: (transfer full): the text
 */
static gchar *
format_double(gdouble value)
{
    gchar buffer[G_ASCII_DTOSTR_BUF_SIZE];

    g_ascii_formatd(buffer, sizeof(buffer), "%.15g", value);
    if (g_ascii_strtod(buffer, NULL) != value)
        g_ascii_formatd(buffer, sizeof(buffer), "%.17g", value);

    return g_strdup(buffer);
}

YamlNode *
yaml_node_init_double(
    YamlNode *node,
    gdouble   value
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_SCALAR;
    /*
     * printf spells these nan and inf, which a parser reads back as the
     * strings "nan" and "inf"; YAML spells them .nan and .inf.
     */
    if (isnan(value))
        node->data.scalar.value = g_strdup(".nan");
    else if (isinf(value))
        node->data.scalar.value = g_strdup(value < 0 ? "-.inf" : ".inf");
    else
        node->data.scalar.value = format_double(value);
    node->data.scalar.style = YAML_SCALAR_STYLE_PLAIN;
    node->data.scalar.has_int = FALSE;
    node->data.scalar.has_double = TRUE;
    node->data.scalar.double_value = value;
    node->data.scalar.has_boolean = FALSE;

    return node;
}

YamlNode *
yaml_node_init_boolean(
    YamlNode *node,
    gboolean  value
)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_SCALAR;
    node->data.scalar.value = g_strdup(value ? "true" : "false");
    node->data.scalar.style = YAML_SCALAR_STYLE_PLAIN;
    node->data.scalar.has_int = FALSE;
    node->data.scalar.has_double = FALSE;
    node->data.scalar.has_boolean = TRUE;
    node->data.scalar.boolean_value = value;

    return node;
}

YamlNode *
yaml_node_init_null(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    node->type = YAML_NODE_NULL;

    return node;
}

YamlNode *
yaml_node_ref(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);
    g_return_val_if_fail(node->ref_count > 0, NULL);

    g_atomic_int_inc(&node->ref_count);

    return node;
}

void
yaml_node_unref(YamlNode *node)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(node->ref_count > 0);

    if (g_atomic_int_dec_and_test(&node->ref_count))
    {
        yaml_node_clear_internal(node);
        g_slice_free(YamlNode, node);
    }
}

/*
 * copy_node:
 * @node: the node to copy
 * @copies: source node -> its copy, for this one yaml_node_copy() call
 *
 * A node reached twice is copied once and shared, as it was in @node's
 * tree.  The parser makes an alias a second reference to the node it
 * names, so copying every reference separately turned nine levels of
 * nine aliases -- a 306-byte document -- into 9^9 nodes, and copying an
 * imported fleet pack ran clawtilla out of memory (VENTURE #746).  The
 * copy is registered before its children are copied, so a tree built by
 * hand that refers back to itself is copied as the same cycle rather than
 * recursing until the stack runs out.
 *
 * Returns: (transfer full): the copy
 */
static YamlNode *
copy_node(
    YamlNode   *node,
    GHashTable *copies
)
{
    YamlNode *copy;

    copy = g_hash_table_lookup(copies, node);
    if (copy != NULL)
        return yaml_node_ref(copy);

    copy = yaml_node_alloc();
    g_hash_table_insert(copies, node, copy);
    copy->type = node->type;
    copy->tag = g_strdup(node->tag);
    copy->anchor = g_strdup(node->anchor);
    copy->trailing_comment = g_strdup(node->trailing_comment);
    copy->blank_before = node->blank_before;
    copy->foot_blank_before = node->foot_blank_before;

    if (node->foot_comments != NULL)
    {
        guint foot_index;

        copy->foot_comments = g_ptr_array_new_with_free_func(g_free);
        for (foot_index = 0; foot_index < node->foot_comments->len;
             foot_index++)
            g_ptr_array_add(copy->foot_comments,
                            g_strdup(g_ptr_array_index(node->foot_comments,
                                                       foot_index)));
    }

    /*
     * Comments are part of the node's content, not incidental metadata: a
     * copy that dropped them would silently strip the author's notes the
     * first time anything round-tripped through yaml_node_copy().
     */
    if (node->leading_comments != NULL)
    {
        guint comment_index;

        copy->leading_comments =
            g_ptr_array_new_with_free_func(g_free);

        for (comment_index = 0;
             comment_index < node->leading_comments->len;
             comment_index++)
        {
            g_ptr_array_add(copy->leading_comments,
                            g_strdup(g_ptr_array_index(node->leading_comments,
                                                       comment_index)));
        }
    }

    switch (node->type)
    {
        case YAML_NODE_MAPPING:
            /* Deep copy mapping */
            copy->data.mapping = yaml_mapping_new();
            {
                GList *members = yaml_mapping_get_members(node->data.mapping);
                GList *l;
                for (l = members; l != NULL; l = l->next)
                {
                    const gchar *key = l->data;
                    YamlNode *value = yaml_mapping_get_member(node->data.mapping, key);
                    YamlNode *value_copy = copy_node(value, copies);
                    yaml_mapping_set_member(copy->data.mapping, key, value_copy);
                    yaml_node_unref(value_copy);
                }
                g_list_free(members);
            }
            break;

        case YAML_NODE_SEQUENCE:
            /* Deep copy sequence */
            copy->data.sequence = yaml_sequence_sized_new(
                yaml_sequence_get_length(node->data.sequence)
            );
            {
                guint i;
                guint len = yaml_sequence_get_length(node->data.sequence);
                for (i = 0; i < len; i++)
                {
                    YamlNode *elem = yaml_sequence_get_element(node->data.sequence, i);
                    YamlNode *elem_copy = copy_node(elem, copies);
                    yaml_sequence_add_element(copy->data.sequence, elem_copy);
                    yaml_node_unref(elem_copy);
                }
            }
            break;

        case YAML_NODE_SCALAR:
            copy->data.scalar.value = g_strdup(node->data.scalar.value);
            copy->data.scalar.style = node->data.scalar.style;
            copy->data.scalar.has_int = node->data.scalar.has_int;
            copy->data.scalar.int_value = node->data.scalar.int_value;
            copy->data.scalar.has_double = node->data.scalar.has_double;
            copy->data.scalar.double_value = node->data.scalar.double_value;
            copy->data.scalar.has_boolean = node->data.scalar.has_boolean;
            copy->data.scalar.boolean_value = node->data.scalar.boolean_value;
            break;

        case YAML_NODE_NULL:
        default:
            break;
    }

    return copy;
}

YamlNode *
yaml_node_copy(YamlNode *node)
{
    GHashTable *copies;
    YamlNode *copy;

    g_return_val_if_fail(node != NULL, NULL);

    /* borrowed on both sides: each copy is owned by its parent's copy */
    copies = g_hash_table_new(g_direct_hash, g_direct_equal);
    copy = copy_node(node, copies);
    g_hash_table_destroy(copies);

    return copy;
}

/*
 * ExpansionWalk:
 *
 * One yaml_node_check_expansion() pass.  @sizes maps each node seen to
 * its extent, or to NULL while its children are still being counted --
 * reaching a NULL entry again is a cycle.  @too_deep is set when a path
 * is longer than YAML_NODE_MAX_DEPTH, and ends the walk as a cycle does:
 * the walk recurses, so it must not follow such a path to its end.
 */
typedef struct
{
    GHashTable *sizes;
    gboolean    cycle;
    gboolean    too_deep;
} ExpansionWalk;

/* What one node's subtree comes to when every reference is followed. */
typedef struct
{
    guint64 size;    /* nodes */
    guint   height;  /* levels of collections, 0 for a scalar */
} ExpansionExtent;

static guint64
expansion_add(
    guint64 a,
    guint64 b
)
{
    return (a > G_MAXUINT64 - b) ? G_MAXUINT64 : a + b;
}

/*
 * expansion_size:
 *
 * How many nodes a walk that follows every reference separately would
 * visit under @node, counting each distinct node's subtree once and
 * reusing the count at every further reference, so the pass itself is
 * linear in the distinct nodes however much they are shared.  Saturates
 * at G_MAXUINT64 rather than wrapping.  @level is how many collections
 * enclose @node; @height is set to how many it adds.
 */
static guint64
expansion_size(
    ExpansionWalk *walk,
    YamlNode      *node,
    guint          level,
    guint         *height
)
{
    gpointer found;
    guint64 size;
    ExpansionExtent *stored;
    guint tallest = 0;
    guint child_height;
    gboolean collection;
    guint i;
    guint n;

    if (g_hash_table_lookup_extended(walk->sizes, node, NULL, &found))
    {
        if (found == NULL)
        {
            walk->cycle = TRUE;
            *height = 0;
            return G_MAXUINT64;
        }

        stored = found;
        *height = stored->height;
        if (level + stored->height > YAML_NODE_MAX_DEPTH)
            walk->too_deep = TRUE;
        return stored->size;
    }

    collection = (node->type == YAML_NODE_MAPPING ||
                  node->type == YAML_NODE_SEQUENCE);
    if (collection && level >= YAML_NODE_MAX_DEPTH)
    {
        walk->too_deep = TRUE;
        *height = 1;
        return 1;
    }

    g_hash_table_insert(walk->sizes, node, NULL);
    size = 1;

    switch (node->type)
    {
        case YAML_NODE_MAPPING:
            n = yaml_mapping_get_size(node->data.mapping);
            for (i = 0; i < n && !walk->cycle && !walk->too_deep; i++)
            {
                YamlNode *value = yaml_mapping_get_value(node->data.mapping, i);

                if (value == NULL)
                    continue;

                size = expansion_add(size, expansion_size(walk, value,
                                                          level + 1,
                                                          &child_height));
                tallest = MAX(tallest, child_height);
            }
            break;

        case YAML_NODE_SEQUENCE:
            n = yaml_sequence_get_length(node->data.sequence);
            for (i = 0; i < n && !walk->cycle && !walk->too_deep; i++)
            {
                YamlNode *element =
                    yaml_sequence_get_element(node->data.sequence, i);

                if (element == NULL)
                    continue;

                size = expansion_add(size, expansion_size(walk, element,
                                                          level + 1,
                                                          &child_height));
                tallest = MAX(tallest, child_height);
            }
            break;

        case YAML_NODE_SCALAR:
        case YAML_NODE_NULL:
        default:
            break;
    }

    *height = tallest + (collection ? 1 : 0);

    stored = g_new(ExpansionExtent, 1);
    stored->size = size;
    stored->height = *height;
    g_hash_table_insert(walk->sizes, node, stored);

    return size;
}

gboolean
yaml_node_count_expansion(
    YamlNode *node,
    guint64  *expanded,
    guint64  *distinct,
    gboolean *too_deep
)
{
    ExpansionWalk walk;
    guint height;

    walk.sizes = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                       NULL, g_free);
    walk.cycle = FALSE;
    walk.too_deep = FALSE;

    *expanded = expansion_size(&walk, node, 0, &height);
    *distinct = g_hash_table_size(walk.sizes);
    g_hash_table_destroy(walk.sizes);

    *too_deep = walk.too_deep;

    return !walk.cycle && !walk.too_deep;
}

gboolean
yaml_node_check_expansion(
    YamlNode  *node,
    GError   **error
)
{
    guint64 expanded;
    guint64 distinct;
    gboolean too_deep;

    g_return_val_if_fail(node != NULL, FALSE);

    if (!yaml_node_count_expansion(node, &expanded, &distinct, &too_deep))
    {
        if (too_deep)
        {
            g_set_error(error, YAML_GENERATOR_ERROR,
                        YAML_GENERATOR_ERROR_DEPTH,
                        "The node tree nests deeper than %d levels",
                        YAML_NODE_MAX_DEPTH);
            return FALSE;
        }

        g_set_error(error, YAML_GENERATOR_ERROR,
                    YAML_GENERATOR_ERROR_EXPANSION,
                    "The node tree refers back to itself and cannot be "
                    "written out in full");
        return FALSE;
    }

    /* only what sharing adds is limited: a plain tree is its own size */
    if (expanded - distinct > YAML_NODE_MAX_ALIAS_EXPANSION)
    {
        g_set_error(error, YAML_GENERATOR_ERROR,
                    YAML_GENERATOR_ERROR_EXPANSION,
                    "Aliases expand %" G_GUINT64_FORMAT " distinct nodes "
                    "into %s%" G_GUINT64_FORMAT " when written out; at most "
                    "%d repeats are allowed",
                    distinct,
                    expanded == G_MAXUINT64 ? "over " : "",
                    expanded,
                    YAML_NODE_MAX_ALIAS_EXPANSION);
        return FALSE;
    }

    return TRUE;
}

YamlNodeType
yaml_node_get_node_type(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, YAML_NODE_NULL);

    return node->type;
}

gboolean
yaml_node_is_null(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, TRUE);

    return node->type == YAML_NODE_NULL;
}

void
yaml_node_seal(YamlNode *node)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
        return;

    node->immutable = TRUE;

    switch (node->type)
    {
        case YAML_NODE_MAPPING:
            if (node->data.mapping != NULL)
                yaml_mapping_seal(node->data.mapping);
            break;

        case YAML_NODE_SEQUENCE:
            if (node->data.sequence != NULL)
                yaml_sequence_seal(node->data.sequence);
            break;

        default:
            break;
    }
}

gboolean
yaml_node_is_immutable(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, TRUE);

    return node->immutable;
}

/* Mapping accessors */

void
yaml_node_set_mapping(
    YamlNode    *node,
    YamlMapping *mapping
)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(mapping != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_mapping: node is immutable");
        return;
    }

    /* Referenced first: what is cleared may be all that holds @mapping. */
    yaml_mapping_ref(mapping);
    yaml_node_clear_internal(node);
    node->type = YAML_NODE_MAPPING;
    node->data.mapping = mapping;
}

void
yaml_node_take_mapping(
    YamlNode    *node,
    YamlMapping *mapping
)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(mapping != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_take_mapping: node is immutable");
        yaml_mapping_unref(mapping);
        return;
    }

    yaml_node_clear_internal(node);
    node->type = YAML_NODE_MAPPING;
    node->data.mapping = mapping;  /* Take ownership */
}

YamlMapping *
yaml_node_get_mapping(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_MAPPING)
        return NULL;

    return node->data.mapping;
}

YamlMapping *
yaml_node_dup_mapping(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_MAPPING || node->data.mapping == NULL)
        return NULL;

    return yaml_mapping_ref(node->data.mapping);
}

/* Sequence accessors */

void
yaml_node_set_sequence(
    YamlNode     *node,
    YamlSequence *sequence
)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(sequence != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_sequence: node is immutable");
        return;
    }

    /* Referenced first: what is cleared may be all that holds @sequence. */
    yaml_sequence_ref(sequence);
    yaml_node_clear_internal(node);
    node->type = YAML_NODE_SEQUENCE;
    node->data.sequence = sequence;
}

void
yaml_node_take_sequence(
    YamlNode     *node,
    YamlSequence *sequence
)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(sequence != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_take_sequence: node is immutable");
        yaml_sequence_unref(sequence);
        return;
    }

    yaml_node_clear_internal(node);
    node->type = YAML_NODE_SEQUENCE;
    node->data.sequence = sequence;  /* Take ownership */
}

YamlSequence *
yaml_node_get_sequence(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_SEQUENCE)
        return NULL;

    return node->data.sequence;
}

YamlSequence *
yaml_node_dup_sequence(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_SEQUENCE || node->data.sequence == NULL)
        return NULL;

    return yaml_sequence_ref(node->data.sequence);
}

/* Scalar accessors */

void
yaml_node_set_string(
    YamlNode    *node,
    const gchar *value
)
{
    gchar *copy;

    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_string: node is immutable");
        return;
    }

    /* Copied first: @value may be text this node holds. */
    copy = g_strdup(value);
    yaml_node_clear_internal(node);
    node->type = YAML_NODE_SCALAR;
    node->data.scalar.value = copy;
    node->data.scalar.style = YAML_SCALAR_STYLE_ANY;
    yaml_node_parse_scalar_internal(node);
}

const gchar *
yaml_node_get_string(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_SCALAR)
        return NULL;

    return node->data.scalar.value;
}

gchar *
yaml_node_dup_string(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_SCALAR)
        return NULL;

    return g_strdup(node->data.scalar.value);
}

void
yaml_node_set_int(
    YamlNode *node,
    gint64    value
)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_int: node is immutable");
        return;
    }

    yaml_node_clear_internal(node);
    yaml_node_init_int(node, value);
}

gint64
yaml_node_get_int(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, 0);

    if (node->type != YAML_NODE_SCALAR)
        return 0;

    if (node->data.scalar.has_int)
        return node->data.scalar.int_value;

    if (node->data.scalar.value != NULL)
    {
        gint64 parsed;

        /*
         * The whole scalar or nothing: a strtoll fallback read "3x" as 3
         * and saturated an overflowing decimal to G_MAXINT64, so a typo
         * in a limit became a working value and a huge one became the
         * largest (VENTURE #834).
         */
        if (parse_core_int(node->data.scalar.value, &parsed))
            return parsed;
    }

    return 0;
}

void
yaml_node_set_double(
    YamlNode *node,
    gdouble   value
)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_double: node is immutable");
        return;
    }

    yaml_node_clear_internal(node);
    yaml_node_init_double(node, value);
}

gdouble
yaml_node_get_double(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, 0.0);

    if (node->type != YAML_NODE_SCALAR)
        return 0.0;

    if (node->data.scalar.has_double)
        return node->data.scalar.double_value;

    /* the whole scalar or nothing, as for yaml_node_get_int() */
    if (node->data.scalar.value != NULL)
    {
        gint64 whole;
        gdouble parsed;

        /* the same grammar as a plain scalar: "Infinity" is not a number */
        if (parse_core_int(node->data.scalar.value, &whole))
            return (gdouble)whole;
        if (parse_core_float(node->data.scalar.value, &parsed))
            return parsed;
    }

    return 0.0;
}

void
yaml_node_set_boolean(
    YamlNode *node,
    gboolean  value
)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_boolean: node is immutable");
        return;
    }

    yaml_node_clear_internal(node);
    yaml_node_init_boolean(node, value);
}

gboolean
yaml_node_get_boolean(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, FALSE);

    if (node->type != YAML_NODE_SCALAR)
        return FALSE;

    if (node->data.scalar.has_boolean)
        return node->data.scalar.boolean_value;

    /*
     * A scalar kept as a string (a JSON string, an explicit !!str) still
     * reads as the boolean it spells, as yaml_node_get_int() and
     * yaml_node_get_double() read the number theirs spells.
     */
    if (node->data.scalar.value != NULL)
    {
        gboolean parsed;

        if (parse_plain_boolean(node->data.scalar.value, &parsed))
            return parsed;
    }

    return FALSE;
}

/* YAML-specific metadata */

/*
 * replace_text:
 * @field: a string the node owns
 * @text: (nullable): what it becomes
 *
 * The old string is freed after the new one is copied: a setter may be
 * given what its getter returned.
 */
static void
replace_text(
    gchar       **field,
    const gchar  *text
)
{
    gchar *old = *field;

    *field = g_strdup(text);
    g_free(old);
}

void
yaml_node_set_tag(
    YamlNode    *node,
    const gchar *tag
)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_tag: node is immutable");
        return;
    }

    replace_text(&node->tag, tag);
}

const gchar *
yaml_node_get_tag(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    return node->tag;
}

void
yaml_node_set_anchor(
    YamlNode    *node,
    const gchar *anchor
)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_anchor: node is immutable");
        return;
    }

    replace_text(&node->anchor, anchor);
}

const gchar *
yaml_node_get_anchor(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    return node->anchor;
}

void
yaml_node_set_scalar_style(
    YamlNode       *node,
    YamlScalarStyle style
)
{
    g_return_if_fail(node != NULL);

    if (node->immutable)
    {
        g_warning("yaml_node_set_scalar_style: node is immutable");
        return;
    }

    if (node->type == YAML_NODE_SCALAR)
        node->data.scalar.style = style;
}

YamlScalarStyle
yaml_node_get_scalar_style(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, YAML_SCALAR_STYLE_ANY);

    if (node->type != YAML_NODE_SCALAR)
        return YAML_SCALAR_STYLE_ANY;

    return node->data.scalar.style;
}

/* Parent relationship */

void
yaml_node_set_parent(
    YamlNode *node,
    YamlNode *parent
)
{
    g_return_if_fail(node != NULL);

    /* Parent is a weak reference to avoid cycles */
    node->parent = parent;
}

YamlNode *
yaml_node_get_parent(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    return node->parent;
}

/* Equality and hashing */

/*
 * YamlPtrPair: one (a, b) pointer pair in a yaml_ptr_pair_set.
 */
typedef struct
{
    gconstpointer a;
    gconstpointer b;
} YamlPtrPair;

static guint
ptr_pair_hash(gconstpointer key)
{
    const YamlPtrPair *pair = key;

    return g_direct_hash(pair->a) * 31u + g_direct_hash(pair->b);
}

static gboolean
ptr_pair_equal(
    gconstpointer x,
    gconstpointer y
)
{
    const YamlPtrPair *p = x;
    const YamlPtrPair *q = y;

    return p->a == q->a && p->b == q->b;
}

GHashTable *
yaml_ptr_pair_set_new(void)
{
    return g_hash_table_new_full(ptr_pair_hash, ptr_pair_equal, g_free, NULL);
}

gboolean
yaml_ptr_pair_set_add(
    GHashTable    *set,
    gconstpointer  a,
    gconstpointer  b
)
{
    YamlPtrPair probe;
    YamlPtrPair *pair;

    probe.a = a;
    probe.b = b;
    if (g_hash_table_contains(set, &probe))
        return FALSE;

    pair = g_new(YamlPtrPair, 1);
    *pair = probe;
    g_hash_table_add(set, pair);

    return TRUE;
}

/*
 * The hash of a node depends only on the node, so a node the tree shares
 * is hashed once: yaml_sequence_hash() hashes its first five elements,
 * and five aliases to the level below, nested twenty deep, was 5^20
 * calls (VENTURE #835).  A node met again while its own hash is still
 * being computed -- a cycle built by hand -- contributes 0 rather than
 * recursing for ever.  @hashes maps a node to a heap guint, or to NULL
 * while that node is in progress.
 */
guint
yaml_node_hash_memo(
    YamlNode   *node,
    GHashTable *hashes
)
{
    gpointer found;
    guint hash;
    guint *stored;

    if (node == NULL)
        return 0;

    if (node->type != YAML_NODE_SEQUENCE)
        return yaml_node_hash(node);

    if (g_hash_table_lookup_extended(hashes, node, NULL, &found))
        return found == NULL ? 0 : *(guint *)found;

    g_hash_table_insert(hashes, node, NULL);

    hash = g_direct_hash(GINT_TO_POINTER(node->type));
    if (node->data.sequence != NULL)
        hash ^= yaml_sequence_hash_memo(node->data.sequence, hashes);

    stored = g_new(guint, 1);
    *stored = hash;
    g_hash_table_insert(hashes, node, stored);

    return hash;
}

guint
yaml_node_hash(gconstpointer key)
{
    YamlNode *node = (YamlNode *)key;
    guint hash;

    if (node == NULL)
        return 0;

    if (node->type == YAML_NODE_SEQUENCE)
    {
        GHashTable *hashes;

        hashes = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                       NULL, g_free);
        hash = yaml_node_hash_memo(node, hashes);
        g_hash_table_destroy(hashes);

        return hash;
    }

    hash = g_direct_hash(GINT_TO_POINTER(node->type));

    switch (node->type)
    {
        case YAML_NODE_MAPPING:
            if (node->data.mapping != NULL)
                hash ^= yaml_mapping_hash(node->data.mapping);
            break;

        case YAML_NODE_SCALAR:
            if (node->data.scalar.value != NULL)
                hash ^= g_str_hash(node->data.scalar.value);
            break;

        default:
            break;
    }

    return hash;
}

/*
 * Two nodes compared once are compared: @pairs holds every (a, b) whose
 * comparison has begun, and meeting one again answers TRUE.  That is
 * sound because the first comparison is still deciding -- if it finds a
 * difference, the whole yaml_node_equal() call returns FALSE through it
 * -- and it is what keeps two documents of nine levels of nine aliases
 * from 9^9 comparisons (VENTURE #835).  It also ends the recursion on
 * trees that contain themselves.
 */
gboolean
yaml_node_equal_memo(
    YamlNode   *na,
    YamlNode   *nb,
    GHashTable *pairs
)
{
    if (na == nb)
        return TRUE;

    if (na == NULL || nb == NULL)
        return FALSE;

    if (na->type != nb->type)
        return FALSE;

    switch (na->type)
    {
        case YAML_NODE_MAPPING:
            if (!yaml_ptr_pair_set_add(pairs, na, nb))
                return TRUE;
            return yaml_mapping_equal_memo(na->data.mapping,
                                           nb->data.mapping, pairs);

        case YAML_NODE_SEQUENCE:
            if (!yaml_ptr_pair_set_add(pairs, na, nb))
                return TRUE;
            return yaml_sequence_equal_memo(na->data.sequence,
                                            nb->data.sequence, pairs);

        default:
            return yaml_node_equal(na, nb);
    }
}

gboolean
yaml_node_equal(
    gconstpointer a,
    gconstpointer b
)
{
    YamlNode *na = (YamlNode *)a;
    YamlNode *nb = (YamlNode *)b;

    if (na == nb)
        return TRUE;

    if (na == NULL || nb == NULL)
        return FALSE;

    if (na->type != nb->type)
        return FALSE;

    switch (na->type)
    {
        case YAML_NODE_MAPPING:
        case YAML_NODE_SEQUENCE:
        {
            GHashTable *pairs = yaml_ptr_pair_set_new();
            gboolean equal;

            equal = yaml_node_equal_memo(na, nb, pairs);
            g_hash_table_destroy(pairs);

            return equal;
        }

        case YAML_NODE_SCALAR:
            return g_strcmp0(na->data.scalar.value, nb->data.scalar.value) == 0;

        case YAML_NODE_NULL:
            return TRUE;

        default:
            return FALSE;
    }
}

/* JSON-GLib interoperability */

YamlNode *
yaml_node_from_json_node(JsonNode *json_node)
{
    YamlNode *node;

    g_return_val_if_fail(json_node != NULL, NULL);

    node = yaml_node_alloc();

    switch (json_node_get_node_type(json_node))
    {
        case JSON_NODE_OBJECT:
        {
            JsonObject *object = json_node_get_object(json_node);
            GList *members;
            GList *l;

            yaml_node_init(node, YAML_NODE_MAPPING);
            members = json_object_get_members(object);

            for (l = members; l != NULL; l = l->next)
            {
                const gchar *name = l->data;
                JsonNode *child = json_object_get_member(object, name);
                YamlNode *yaml_child = yaml_node_from_json_node(child);

                yaml_mapping_set_member(node->data.mapping, name, yaml_child);
                yaml_node_unref(yaml_child);
            }

            g_list_free(members);
            break;
        }

        case JSON_NODE_ARRAY:
        {
            JsonArray *array = json_node_get_array(json_node);
            guint len = json_array_get_length(array);
            guint i;

            yaml_node_init(node, YAML_NODE_SEQUENCE);

            for (i = 0; i < len; i++)
            {
                JsonNode *child = json_array_get_element(array, i);
                YamlNode *yaml_child = yaml_node_from_json_node(child);

                yaml_sequence_add_element(node->data.sequence, yaml_child);
                yaml_node_unref(yaml_child);
            }
            break;
        }

        case JSON_NODE_VALUE:
        {
            GType value_type = json_node_get_value_type(json_node);

            if (value_type == G_TYPE_STRING)
            {
                /*
                 * A JSON string is a string: resolving its text made the
                 * string "yes" come back from yaml_node_to_json_node() as
                 * true and "0x10" as 16 (VENTURE #905).  The generator
                 * quotes such text, so it is written as a string too.
                 */
                yaml_node_init_string(node, json_node_get_string(json_node));
                yaml_node_mark_string_internal(node);
            }
            else if (value_type == G_TYPE_INT64)
            {
                yaml_node_init_int(node, json_node_get_int(json_node));
            }
            else if (value_type == G_TYPE_DOUBLE)
            {
                yaml_node_init_double(node, json_node_get_double(json_node));
            }
            else if (value_type == G_TYPE_BOOLEAN)
            {
                yaml_node_init_boolean(node, json_node_get_boolean(json_node));
            }
            else
            {
                yaml_node_init_null(node);
            }
            break;
        }

        case JSON_NODE_NULL:
        default:
            yaml_node_init_null(node);
            break;
    }

    return node;
}

/*
 * scalar_is_text:
 * @node: a scalar
 *
 * Whether the style says what the text would not: a quoted or a block
 * scalar is the string it spells.  The parser already drops the type of
 * the ones it reads; this is for the ones a program builds.  A scalar with
 * no style of its own keeps the type its text resolves to.
 *
 * Returns: %TRUE when @node is a string whatever it spells
 */
static gboolean
scalar_is_text(YamlNode *node)
{
    switch (node->data.scalar.style)
    {
        case YAML_SCALAR_STYLE_SINGLE_QUOTED:
        case YAML_SCALAR_STYLE_DOUBLE_QUOTED:
        case YAML_SCALAR_STYLE_LITERAL:
        case YAML_SCALAR_STYLE_FOLDED:
            return TRUE;

        case YAML_SCALAR_STYLE_ANY:
        case YAML_SCALAR_STYLE_PLAIN:
        default:
            return FALSE;
    }
}

/*
 * to_json_node:
 *
 * The conversion itself.  JSON has no aliases, so every reference to a
 * shared node becomes a copy of it here; callers bound that first with
 * yaml_node_check_expansion().
 */
static JsonNode *
to_json_node(YamlNode *node)
{
    JsonNode *json_node;

    switch (node->type)
    {
        case YAML_NODE_MAPPING:
        {
            JsonObject *object = json_object_new();
            GList *members;
            GList *l;

            members = yaml_mapping_get_members(node->data.mapping);

            for (l = members; l != NULL; l = l->next)
            {
                const gchar *name = l->data;
                YamlNode *child = yaml_mapping_get_member(node->data.mapping, name);
                JsonNode *json_child = to_json_node(child);

                json_object_set_member(object, name, json_child);
            }

            g_list_free(members);

            json_node = json_node_new(JSON_NODE_OBJECT);
            json_node_take_object(json_node, object);
            break;
        }

        case YAML_NODE_SEQUENCE:
        {
            JsonArray *array = json_array_new();
            guint len = yaml_sequence_get_length(node->data.sequence);
            guint i;

            for (i = 0; i < len; i++)
            {
                YamlNode *child = yaml_sequence_get_element(node->data.sequence, i);
                JsonNode *json_child = to_json_node(child);

                json_array_add_element(array, json_child);
            }

            json_node = json_node_new(JSON_NODE_ARRAY);
            json_node_take_array(json_node, array);
            break;
        }

        case YAML_NODE_SCALAR:
        {
            json_node = json_node_new(JSON_NODE_VALUE);

            if (scalar_is_text(node))
            {
                json_node_set_string(json_node, node->data.scalar.value);
            }
            else if (node->data.scalar.has_boolean)
            {
                json_node_set_boolean(json_node, node->data.scalar.boolean_value);
            }
            else if (node->data.scalar.has_int)
            {
                json_node_set_int(json_node, node->data.scalar.int_value);
            }
            /*
             * JSON has no spelling for a non-finite number: json-glib
             * writes nan.0 and inf.0, and no parser reads the reply that
             * carries them.  .inf and .nan go out as their YAML text.
             */
            else if (node->data.scalar.has_double &&
                     isfinite(node->data.scalar.double_value))
            {
                json_node_set_double(json_node, node->data.scalar.double_value);
            }
            else
            {
                json_node_set_string(json_node, node->data.scalar.value);
            }
            break;
        }

        case YAML_NODE_NULL:
        default:
            json_node = json_node_new(JSON_NODE_NULL);
            break;
    }

    return json_node;
}

JsonNode *
yaml_node_to_json_node_full(
    YamlNode  *node,
    GError   **error
)
{
    g_return_val_if_fail(node != NULL, NULL);
    g_return_val_if_fail(error == NULL || *error == NULL, NULL);

    if (!yaml_node_check_expansion(node, error))
        return NULL;

    return to_json_node(node);
}

JsonNode *
yaml_node_to_json_node(YamlNode *node)
{
    g_autoptr(GError) error = NULL;
    JsonNode *json_node;

    g_return_val_if_fail(node != NULL, NULL);

    json_node = yaml_node_to_json_node_full(node, &error);
    if (json_node == NULL)
        g_warning("yaml_node_to_json_node: %s", error->message);

    return json_node;
}

/* Convenience constructors */

YamlNode *
yaml_node_new_mapping(YamlMapping *mapping)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_mapping(node, mapping);
}

YamlNode *
yaml_node_new_sequence(YamlSequence *sequence)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_sequence(node, sequence);
}

YamlNode *
yaml_node_new_string(const gchar *value)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_string(node, value);
}

YamlNode *
yaml_node_new_int(gint64 value)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_int(node, value);
}

YamlNode *
yaml_node_new_double(gdouble value)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_double(node, value);
}

YamlNode *
yaml_node_new_boolean(gboolean value)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_boolean(node, value);
}

YamlNode *
yaml_node_new_null(void)
{
    YamlNode *node = yaml_node_alloc();
    return yaml_node_init_null(node);
}

YamlNode *
yaml_node_new_scalar(
    const gchar    *value,
    YamlScalarStyle style
)
{
    YamlNode *node = yaml_node_alloc();
    yaml_node_init_string(node, value);
    yaml_node_set_scalar_style(node, style);
    return node;
}

const gchar *
yaml_node_get_scalar(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    if (node->type != YAML_NODE_SCALAR)
        return NULL;

    return node->data.scalar.value;
}

/* Error domain quark implementations */

GQuark
yaml_glib_parser_error_quark(void)
{
    return g_quark_from_static_string("yaml-glib-parser-error-quark");
}

GQuark
yaml_generator_error_quark(void)
{
    return g_quark_from_static_string("yaml-generator-error-quark");
}

GQuark
yaml_schema_error_quark(void)
{
    return g_quark_from_static_string("yaml-schema-error-quark");
}

/* ── Comments ─────────────────────────────────────────────────────────
 *
 * Storage lives in YamlNode; the parser fills it in from the source text
 * and the generator writes it back out.  See yaml-private.h for why this
 * cannot come from libyaml itself.
 */

GPtrArray *
yaml_node_get_leading_comments(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    return node->leading_comments;
}

/*
 * copy_comment_lines:
 * @comments: (nullable) (element-type utf8): comment lines
 *
 * Copied rather than referenced.  Sharing the caller's array would let a
 * later change on their side mutate a sealed document's comments, and the
 * arrays are a handful of short strings.  A setter copies before it frees
 * what it replaces, which may be the array it was given.
 *
 * Returns: (transfer full) (nullable): the copy, or %NULL when there are
 *   no lines
 */
static GPtrArray *
copy_comment_lines(GPtrArray *comments)
{
    GPtrArray *copy;
    guint i;

    if (comments == NULL || comments->len == 0)
        return NULL;

    copy = g_ptr_array_new_with_free_func(g_free);

    /* NULL is a blank line between two blocks, and stays one. */
    for (i = 0; i < comments->len; i++)
        g_ptr_array_add(copy, g_strdup(g_ptr_array_index(comments, i)));

    return copy;
}

void
yaml_node_set_leading_comments(YamlNode  *node,
                               GPtrArray *comments)
{
    GPtrArray *copy;

    g_return_if_fail(node != NULL);
    g_return_if_fail(!node->immutable);

    copy = copy_comment_lines(comments);
    g_clear_pointer(&node->leading_comments, g_ptr_array_unref);
    node->leading_comments = copy;
}

void
yaml_node_add_leading_comment(YamlNode    *node,
                              const gchar *comment)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(!node->immutable);
    g_return_if_fail(comment != NULL);

    if (node->leading_comments == NULL)
        node->leading_comments = g_ptr_array_new_with_free_func(g_free);

    g_ptr_array_add(node->leading_comments, g_strdup(comment));
}

const gchar *
yaml_node_get_trailing_comment(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    return node->trailing_comment;
}

void
yaml_node_set_trailing_comment(YamlNode    *node,
                               const gchar *comment)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(!node->immutable);

    /*
     * An empty trailing comment is stored as NULL rather than "": emitting
     * a bare '#' at the end of a line is not what an empty string means,
     * and it would accumulate one per round-trip.
     */
    if (comment != NULL && *comment == '\0')
        comment = NULL;

    replace_text(&node->trailing_comment, comment);
}

void
yaml_node_clear_comments(YamlNode *node)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(!node->immutable);

    g_clear_pointer(&node->leading_comments, g_ptr_array_unref);
    g_clear_pointer(&node->trailing_comment, g_free);
    g_clear_pointer(&node->foot_comments, g_ptr_array_unref);
    node->foot_blank_before = FALSE;
}

GPtrArray *
yaml_node_get_foot_comments(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, NULL);

    return node->foot_comments;
}

void
yaml_node_set_foot_comments(YamlNode  *node,
                            GPtrArray *comments,
                            gboolean   blank_before)
{
    GPtrArray *copy;

    g_return_if_fail(node != NULL);
    g_return_if_fail(!node->immutable);

    copy = copy_comment_lines(comments);
    g_clear_pointer(&node->foot_comments, g_ptr_array_unref);
    node->foot_comments = copy;
    node->foot_blank_before = (copy != NULL) ? blank_before : FALSE;
}

gboolean
yaml_node_get_foot_blank_before(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, FALSE);

    return node->foot_blank_before;
}

gboolean
yaml_node_get_blank_before(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, FALSE);

    return node->blank_before;
}

void
yaml_node_set_blank_before(YamlNode *node, gboolean blank_before)
{
    g_return_if_fail(node != NULL);
    g_return_if_fail(!node->immutable);

    node->blank_before = blank_before;
}

gboolean
yaml_node_has_comments(YamlNode *node)
{
    g_return_val_if_fail(node != NULL, FALSE);

    return (node->leading_comments != NULL && node->leading_comments->len > 0) ||
           node->trailing_comment != NULL ||
           (node->foot_comments != NULL && node->foot_comments->len > 0);
}
