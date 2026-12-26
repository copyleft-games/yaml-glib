/* yaml-private.h
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Private declarations shared between yaml-glib source files.
 * This header should not be installed or used by external code.
 */

#ifndef __YAML_PRIVATE_H__
#define __YAML_PRIVATE_H__

#include <glib.h>
#include "yaml-types.h"
#include "yaml-node.h"
#include "yaml-mapping.h"
#include "yaml-sequence.h"

G_BEGIN_DECLS

/*
 * YamlNode internal structure.
 * This is the actual layout of a YamlNode.
 */
struct _YamlNode
{
    volatile gint ref_count;
    YamlNodeType  type;
    gboolean      immutable;

    /* Parent node (weak reference, not ref-counted to avoid cycles) */
    YamlNode     *parent;

    /* YAML-specific metadata */
    gchar        *tag;
    gchar        *anchor;

    /*
     * Comments attached to this node.
     *
     * libyaml discards comments entirely -- they are not tokens and never
     * reach the document API -- so these are recovered by the parser from
     * the source text, anchored by line number, and are only populated when
     * yaml_parser_set_capture_comments() asked for them.
     *
     * leading_comments holds the whole-line comments above the node, in
     * source order, without the leading '#'.  A bare '#' is an empty
     * string; a blank line between two comment blocks is a NULL element.
     *
     * trailing_comment is a comment that shared the node's own line.
     *
     * foot_comments, on a mapping, are the comments after its last member
     * and indented as its members -- a commented-out option at the end of
     * a section -- in the same form as leading_comments, with
     * foot_blank_before saying whether a blank line sat above them.
     */
    GPtrArray    *leading_comments;  /* gchar*, or NULL when there are none */
    gchar        *trailing_comment;
    GPtrArray    *foot_comments;     /* gchar*, or NULL when there are none */
    gboolean      foot_blank_before;

    /*
     * Whether a blank line sat above this node (or above its comment block)
     * in the source.  Without it, every blank line between sections is lost
     * on the first write-back and a config file people navigate visually
     * collapses into one dense block.
     */
    gboolean      blank_before;

    /* Type-specific data */
    union {
        YamlMapping  *mapping;
        YamlSequence *sequence;
        struct {
            gchar           *value;
            YamlScalarStyle  style;
            /* Cached typed value for scalars */
            gboolean         has_int;
            gint64           int_value;
            gboolean         has_double;
            gdouble          double_value;
            gboolean         has_boolean;
            gboolean         boolean_value;
        } scalar;
    } data;
};

/*
 * YamlMapping internal structure.
 */
struct _YamlMapping
{
    volatile gint  ref_count;
    gboolean       immutable;
    GHashTable    *members;  /* gchar* -> YamlNode* */
    /* Preserve insertion order for consistent output */
    GPtrArray     *keys_order;
};

/*
 * YamlSequence internal structure.
 */
struct _YamlSequence
{
    volatile gint  ref_count;
    gboolean       immutable;
    GPtrArray     *elements;  /* YamlNode* */
};

/*
 * Internal helper to free node contents without freeing the node itself.
 * Used during reinitialization.
 */
void
yaml_node_clear_internal(YamlNode *node);

/*
 * Internal helper to parse scalar string to typed values.
 * Populates the cached int/double/boolean values.
 */
void
yaml_node_parse_scalar_internal(YamlNode *node);

/*
 * Whether a plain scalar spelling @text is read as null: "", "~" and
 * "null" in any case.  The parser and the generator both ask this, so
 * what one reads as null the other never writes bare.
 */
gboolean
yaml_scalar_text_reads_as_null(const gchar *text);

/*
 * Whether a plain scalar spelling @text is read as anything but a
 * string: null, a boolean, an integer or a float.
 */
gboolean
yaml_scalar_text_is_typed(const gchar *text);

/*
 * How many bytes the line break at @text takes, or 0 when there is none.
 * YAML 1.1, and so libyaml, breaks a line at CR, CRLF, NEL (U+0085), LS
 * (U+2028) and PS (U+2029) as well as at LF.
 */
gsize
yaml_text_break_width(const gchar *text);

/*
 * Drops the type a scalar's text was resolved to, so @node is the
 * string it spells wherever a type is reported (yaml_node_to_json_node()).
 */
void
yaml_node_mark_string_internal(YamlNode *node);

/*
 * Internal helper to set parent on child nodes.
 */
void
yaml_node_set_parent_internal(
    YamlNode *child,
    YamlNode *parent
);

/*
 * Internal: refuse a tree whose shared subtrees would expand past
 * YAML_NODE_MAX_ALIAS_EXPANSION nodes, that nests deeper than
 * YAML_NODE_MAX_DEPTH, or that refers back to itself, before anything
 * walks it in full.  Linear in the distinct nodes.
 */
gboolean
yaml_node_check_expansion(
    YamlNode  *node,
    GError   **error
);

/*
 * Internal: count what a walk following every reference would visit
 * under @node (@expanded) and how many distinct nodes it holds
 * (@distinct).  Returns FALSE when the tree refers back to itself or
 * nests deeper than YAML_NODE_MAX_DEPTH; @too_deep says which.
 */
gboolean
yaml_node_count_expansion(
    YamlNode *node,
    guint64  *expanded,
    guint64  *distinct,
    gboolean *too_deep
);

/**
 * yaml_ptr_pair_set_new: (skip)
 *
 * Internal: a set of (a, b) pointer pairs.  yaml_ptr_pair_set_add() returns
 * %FALSE when the pair was already present.  Shared by the memoised equality
 * walks and schema validation, which all answer the same question once per
 * pair.
 *
 * Returns: (transfer full) (element-type gpointer gpointer): an empty set
 */
GHashTable *
yaml_ptr_pair_set_new(void);

gboolean
yaml_ptr_pair_set_add(
    GHashTable    *set,
    gconstpointer  a,
    gconstpointer  b
);

/* Internal: the memoised walks behind the public equal and hash. */
gboolean
yaml_node_equal_memo(
    YamlNode   *na,
    YamlNode   *nb,
    GHashTable *pairs
);

gboolean
yaml_mapping_equal_memo(
    YamlMapping *ma,
    YamlMapping *mb,
    GHashTable  *pairs
);

gboolean
yaml_sequence_equal_memo(
    YamlSequence *sa,
    YamlSequence *sb,
    GHashTable   *pairs
);

guint
yaml_node_hash_memo(
    YamlNode   *node,
    GHashTable *hashes
);

guint
yaml_sequence_hash_memo(
    YamlSequence *sequence,
    GHashTable   *hashes
);

G_END_DECLS

#endif /* __YAML_PRIVATE_H__ */
