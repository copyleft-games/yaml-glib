/* yaml-node.h
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * YamlNode - A generic container for YAML data.
 */

#ifndef __YAML_NODE_H__
#define __YAML_NODE_H__

#include <glib.h>
#include <glib-object.h>
#include <json-glib/json-glib.h>
#include "yaml-types.h"
#include "yaml-mapping.h"
#include "yaml-sequence.h"

G_BEGIN_DECLS

#define YAML_TYPE_NODE (yaml_node_get_type())

/**
 * YamlNode:
 *
 * A generic container for YAML data. Unlike GObject-based types,
 * #YamlNode is a reference-counted boxed type that can contain
 * a #YamlMapping, #YamlSequence, a scalar value, or null.
 *
 * Nodes can be made immutable (sealed) for thread-safety and performance.
 * Once sealed, a node and all its children cannot be modified.
 *
 * Since: 1.0
 */

GType yaml_node_get_type(void) G_GNUC_CONST;

/* Construction */

/**
 * yaml_node_alloc:
 *
 * Allocates a new #YamlNode without initializing it.
 * This is the first step for custom node initialization.
 * You must call one of the yaml_node_init_* functions before using it.
 *
 * Returns: (transfer full): an uninitialized #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_alloc(void);

/**
 * yaml_node_new:
 * @type: the type of node to create
 *
 * Creates a new #YamlNode of the specified type.
 * For %YAML_NODE_MAPPING and %YAML_NODE_SEQUENCE, the node is
 * initialized with an empty mapping or sequence.
 * For %YAML_NODE_SCALAR and %YAML_NODE_NULL, use the specific
 * init functions to set values.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new(YamlNodeType type);

/**
 * yaml_node_init:
 * @node: an uninitialized #YamlNode
 * @type: the type to initialize
 *
 * Initializes a #YamlNode with the given type.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init(
    YamlNode    *node,
    YamlNodeType type
);

/**
 * yaml_node_init_mapping:
 * @node: an uninitialized #YamlNode
 * @mapping: (transfer none) (nullable): a #YamlMapping, or %NULL
 *
 * Initializes @node as a mapping node.
 * If @mapping is %NULL, an empty mapping is created.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_mapping(
    YamlNode    *node,
    YamlMapping *mapping
);

/**
 * yaml_node_init_sequence:
 * @node: an uninitialized #YamlNode
 * @sequence: (transfer none) (nullable): a #YamlSequence, or %NULL
 *
 * Initializes @node as a sequence node.
 * If @sequence is %NULL, an empty sequence is created.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_sequence(
    YamlNode     *node,
    YamlSequence *sequence
);

/**
 * yaml_node_init_string:
 * @node: an uninitialized #YamlNode
 * @value: the string value
 *
 * Initializes @node as a string scalar node.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_string(
    YamlNode    *node,
    const gchar *value
);

/**
 * yaml_node_init_int:
 * @node: an uninitialized #YamlNode
 * @value: the integer value
 *
 * Initializes @node as an integer scalar node.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_int(
    YamlNode *node,
    gint64    value
);

/**
 * yaml_node_init_double:
 * @node: an uninitialized #YamlNode
 * @value: the double value
 *
 * Initializes @node as a double scalar node.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_double(
    YamlNode *node,
    gdouble   value
);

/**
 * yaml_node_init_boolean:
 * @node: an uninitialized #YamlNode
 * @value: the boolean value
 *
 * Initializes @node as a boolean scalar node.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_boolean(
    YamlNode *node,
    gboolean  value
);

/**
 * yaml_node_init_null:
 * @node: an uninitialized #YamlNode
 *
 * Initializes @node as a null node.
 *
 * Returns: (transfer none): the initialized @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_init_null(YamlNode *node);

/* Convenience constructors */

/**
 * yaml_node_new_mapping:
 * @mapping: (transfer none) (nullable): a #YamlMapping, or %NULL
 *
 * Creates a new mapping node.
 * If @mapping is %NULL, an empty mapping is created.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_mapping(YamlMapping *mapping);

/**
 * yaml_node_new_sequence:
 * @sequence: (transfer none) (nullable): a #YamlSequence, or %NULL
 *
 * Creates a new sequence node.
 * If @sequence is %NULL, an empty sequence is created.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_sequence(YamlSequence *sequence);

/**
 * yaml_node_new_string:
 * @value: the string value
 *
 * Creates a new string scalar node. The text is resolved as a plain
 * scalar's is, so "true" reads as a boolean and "5" as a number from
 * yaml_node_to_json_node() and the typed getters. The generator writes
 * such text, and "", "~" and "null", quoted, so it reads back as the
 * string it spells.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_string(const gchar *value);

/**
 * yaml_node_new_int:
 * @value: the integer value
 *
 * Creates a new integer scalar node.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_int(gint64 value);

/**
 * yaml_node_new_double:
 * @value: the double value
 *
 * Creates a new double scalar node.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_double(gdouble value);

/**
 * yaml_node_new_boolean:
 * @value: the boolean value
 *
 * Creates a new boolean scalar node.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_boolean(gboolean value);

/**
 * yaml_node_new_null:
 *
 * Creates a new null node.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_null(void);

/**
 * yaml_node_new_scalar:
 * @value: the scalar string value
 * @style: the preferred scalar style
 *
 * Creates a new scalar node with the specified style.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_new_scalar(
    const gchar    *value,
    YamlScalarStyle style
);

/* Reference counting */

/**
 * yaml_node_ref:
 * @node: a #YamlNode
 *
 * Increases the reference count of @node by one.
 *
 * Returns: (transfer full): the passed @node
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_ref(YamlNode *node);

/**
 * yaml_node_unref:
 * @node: a #YamlNode
 *
 * Decreases the reference count of @node by one.
 * When the reference count reaches zero, the node is freed.
 *
 * Since: 1.0
 */
void
yaml_node_unref(YamlNode *node);

/**
 * yaml_node_copy:
 * @node: a #YamlNode
 *
 * Creates a deep copy of @node.
 *
 * A node that @node's tree reaches more than once -- the parser makes an
 * alias a second reference to the node its anchor names -- is copied
 * once and shared in the copy the same way, so the copy is the size of
 * the original rather than the size of its expansion.  A change made
 * through one reference in the copy is seen through the others, exactly
 * as in the original.  Nothing outside @node's tree is shared.
 *
 * Returns: (transfer full): a new #YamlNode with copied content
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_copy(YamlNode *node);

/* Type queries */

/**
 * yaml_node_get_node_type:
 * @node: a #YamlNode
 *
 * Gets the type of content stored in @node.
 *
 * Returns: the #YamlNodeType
 *
 * Since: 1.0
 */
YamlNodeType
yaml_node_get_node_type(YamlNode *node);

/**
 * yaml_node_is_null:
 * @node: a #YamlNode
 *
 * Checks whether @node contains a null value.
 *
 * Returns: %TRUE if the node is null
 *
 * Since: 1.0
 */
gboolean
yaml_node_is_null(YamlNode *node);

/* Immutability */

/**
 * yaml_node_seal:
 * @node: a #YamlNode
 *
 * Makes @node and all its children immutable.
 * After calling this function, any attempt to modify the node
 * or its children will be silently ignored.
 *
 * Since: 1.0
 */
void
yaml_node_seal(YamlNode *node);

/**
 * yaml_node_is_immutable:
 * @node: a #YamlNode
 *
 * Checks whether @node is immutable (sealed).
 *
 * Returns: %TRUE if the node is immutable
 *
 * Since: 1.0
 */
gboolean
yaml_node_is_immutable(YamlNode *node);

/* Mapping accessors */

/**
 * yaml_node_set_mapping:
 * @node: a #YamlNode
 * @mapping: (transfer none): a #YamlMapping
 *
 * Sets the mapping content of @node.
 * This changes the node type to %YAML_NODE_MAPPING.
 *
 * Since: 1.0
 */
void
yaml_node_set_mapping(
    YamlNode    *node,
    YamlMapping *mapping
);

/**
 * yaml_node_take_mapping:
 * @node: a #YamlNode
 * @mapping: (transfer full): a #YamlMapping
 *
 * Sets the mapping content of @node, taking ownership of @mapping.
 *
 * Since: 1.0
 */
void
yaml_node_take_mapping(
    YamlNode    *node,
    YamlMapping *mapping
);

/**
 * yaml_node_get_mapping:
 * @node: a #YamlNode
 *
 * Gets the mapping content of @node.
 *
 * Returns: (transfer none) (nullable): the #YamlMapping, or %NULL
 *          if @node is not a mapping node
 *
 * Since: 1.0
 */
YamlMapping *
yaml_node_get_mapping(YamlNode *node);

/**
 * yaml_node_dup_mapping:
 * @node: a #YamlNode
 *
 * Gets a reference to the mapping content of @node.
 *
 * Returns: (transfer full) (nullable): a new reference to the
 *          #YamlMapping, or %NULL if @node is not a mapping node.
 *          Use yaml_mapping_unref() when done.
 *
 * Since: 1.0
 */
YamlMapping *
yaml_node_dup_mapping(YamlNode *node);

/* Sequence accessors */

/**
 * yaml_node_set_sequence:
 * @node: a #YamlNode
 * @sequence: (transfer none): a #YamlSequence
 *
 * Sets the sequence content of @node.
 * This changes the node type to %YAML_NODE_SEQUENCE.
 *
 * Since: 1.0
 */
void
yaml_node_set_sequence(
    YamlNode     *node,
    YamlSequence *sequence
);

/**
 * yaml_node_take_sequence:
 * @node: a #YamlNode
 * @sequence: (transfer full): a #YamlSequence
 *
 * Sets the sequence content of @node, taking ownership of @sequence.
 *
 * Since: 1.0
 */
void
yaml_node_take_sequence(
    YamlNode     *node,
    YamlSequence *sequence
);

/**
 * yaml_node_get_sequence:
 * @node: a #YamlNode
 *
 * Gets the sequence content of @node.
 *
 * Returns: (transfer none) (nullable): the #YamlSequence, or %NULL
 *          if @node is not a sequence node
 *
 * Since: 1.0
 */
YamlSequence *
yaml_node_get_sequence(YamlNode *node);

/**
 * yaml_node_dup_sequence:
 * @node: a #YamlNode
 *
 * Gets a reference to the sequence content of @node.
 *
 * Returns: (transfer full) (nullable): a new reference to the
 *          #YamlSequence, or %NULL if @node is not a sequence node.
 *          Use yaml_sequence_unref() when done.
 *
 * Since: 1.0
 */
YamlSequence *
yaml_node_dup_sequence(YamlNode *node);

/* Scalar accessors */

/**
 * yaml_node_set_string:
 * @node: a #YamlNode
 * @value: the string value
 *
 * Sets @node to a string scalar.
 *
 * Since: 1.0
 */
void
yaml_node_set_string(
    YamlNode    *node,
    const gchar *value
);

/**
 * yaml_node_get_string:
 * @node: a #YamlNode
 *
 * Gets the string value of a scalar @node.
 *
 * Returns: (transfer none) (nullable): the string value, or %NULL
 *
 * Since: 1.0
 */
const gchar *
yaml_node_get_string(YamlNode *node);

/**
 * yaml_node_get_scalar:
 * @node: a #YamlNode
 *
 * Gets the raw scalar value of @node as a string.
 * This is the underlying string representation regardless of type.
 *
 * Returns: (transfer none) (nullable): the scalar string, or %NULL
 *
 * Since: 1.0
 */
const gchar *
yaml_node_get_scalar(YamlNode *node);

/**
 * yaml_node_dup_string:
 * @node: a #YamlNode
 *
 * Gets a copy of the string value.
 *
 * Returns: (transfer full) (nullable): a newly allocated string,
 *          or %NULL. Free with g_free().
 *
 * Since: 1.0
 */
gchar *
yaml_node_dup_string(YamlNode *node);

/**
 * yaml_node_set_int:
 * @node: a #YamlNode
 * @value: the integer value
 *
 * Sets @node to an integer scalar.
 *
 * Since: 1.0
 */
void
yaml_node_set_int(
    YamlNode *node,
    gint64    value
);

/**
 * yaml_node_get_int:
 * @node: a #YamlNode
 *
 * Gets the integer value of a scalar @node. Integers follow the YAML 1.2
 * core schema: decimal with an optional sign, `0x` hexadecimal and `0o`
 * octal, within the range of #gint64. The whole scalar must be the
 * number: `3x` is not 3, and a value outside #gint64 is not clamped to
 * its limit.
 *
 * Returns: the integer value, or 0 if not an integer
 *
 * Since: 1.0
 */
gint64
yaml_node_get_int(YamlNode *node);

/**
 * yaml_node_set_double:
 * @node: a #YamlNode
 * @value: the double value
 *
 * Sets @node to a double scalar.
 *
 * Since: 1.0
 */
void
yaml_node_set_double(
    YamlNode *node,
    gdouble   value
);

/**
 * yaml_node_get_double:
 * @node: a #YamlNode
 *
 * Gets the double value of a scalar @node. The whole scalar must be the
 * number: `3.5x` is not 3.5. Floats follow the YAML 1.2 core schema, so
 * the non-finite values are `.inf`, `-.inf` and `.nan`; `nan`, `inf`,
 * `Infinity` and hex floats are strings and read as 0.0.
 *
 * Returns: the double value, or 0.0 if not a number
 *
 * Since: 1.0
 */
gdouble
yaml_node_get_double(YamlNode *node);

/**
 * yaml_node_set_boolean:
 * @node: a #YamlNode
 * @value: the boolean value
 *
 * Sets @node to a boolean scalar.
 *
 * Since: 1.0
 */
void
yaml_node_set_boolean(
    YamlNode *node,
    gboolean  value
);

/**
 * yaml_node_get_boolean:
 * @node: a #YamlNode
 *
 * Gets the boolean value of a scalar @node. A scalar kept as a string
 * (quoted, or a JSON string) reads as the boolean its text spells.
 *
 * Returns: the boolean value, or %FALSE if not a boolean
 *
 * Since: 1.0
 */
gboolean
yaml_node_get_boolean(YamlNode *node);

/* YAML-specific metadata */

/**
 * yaml_node_set_tag:
 * @node: a #YamlNode
 * @tag: (nullable): the YAML tag, or %NULL
 *
 * Sets the YAML tag for @node.
 * Common tags include "!!str", "!!int", "!!bool", etc.
 *
 * Since: 1.0
 */
void
yaml_node_set_tag(
    YamlNode    *node,
    const gchar *tag
);

/**
 * yaml_node_get_tag:
 * @node: a #YamlNode
 *
 * Gets the YAML tag of @node.
 *
 * Returns: (transfer none) (nullable): the tag, or %NULL
 *
 * Since: 1.0
 */
const gchar *
yaml_node_get_tag(YamlNode *node);

/**
 * yaml_node_set_anchor:
 * @node: a #YamlNode
 * @anchor: (nullable): the anchor name, or %NULL
 *
 * Sets the anchor name for @node.
 * Anchors can be referenced elsewhere using aliases.
 *
 * Since: 1.0
 */
void
yaml_node_set_anchor(
    YamlNode    *node,
    const gchar *anchor
);

/**
 * yaml_node_get_anchor:
 * @node: a #YamlNode
 *
 * Gets the anchor name of @node.
 *
 * Returns: (transfer none) (nullable): the anchor, or %NULL
 *
 * Since: 1.0
 */
const gchar *
yaml_node_get_anchor(YamlNode *node);

/**
 * yaml_node_set_scalar_style:
 * @node: a #YamlNode
 * @style: the scalar style
 *
 * Sets the preferred output style for a scalar @node.
 *
 * Since: 1.0
 */
void
yaml_node_set_scalar_style(
    YamlNode       *node,
    YamlScalarStyle style
);

/**
 * yaml_node_get_scalar_style:
 * @node: a #YamlNode
 *
 * Gets the preferred output style for a scalar @node.
 *
 * Returns: the #YamlScalarStyle
 *
 * Since: 1.0
 */
YamlScalarStyle
yaml_node_get_scalar_style(YamlNode *node);

/* Parent relationship */

/**
 * yaml_node_set_parent:
 * @node: a #YamlNode
 * @parent: (nullable): the parent node, or %NULL
 *
 * Sets the parent of @node. This is typically managed automatically.
 *
 * Since: 1.0
 */
void
yaml_node_set_parent(
    YamlNode *node,
    YamlNode *parent
);

/**
 * yaml_node_get_parent:
 * @node: a #YamlNode
 *
 * Gets the parent of @node.
 *
 * Returns: (transfer none) (nullable): the parent node, or %NULL
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_get_parent(YamlNode *node);

/* Equality and hashing */

/**
 * yaml_node_hash:
 * @key: (type YamlNode): a #YamlNode
 *
 * Computes a hash value for the node. A node the tree shares is hashed
 * once per call, so nested aliases hash in time linear in the distinct
 * nodes; a sequence that contains itself contributes 0 where it recurs.
 *
 * Returns: a hash value
 *
 * Since: 1.0
 */
guint
yaml_node_hash(gconstpointer key);

/**
 * yaml_node_equal:
 * @a: (type YamlNode): a #YamlNode
 * @b: (type YamlNode): another #YamlNode
 *
 * Checks if two nodes have equal content.
 *
 * Each pair of collections is compared once per call: a pair met again,
 * through an alias or a tree that contains itself, is taken as equal,
 * since the first comparison of it is still deciding and any difference
 * it finds makes the whole call return %FALSE.  Nested aliases compare
 * in time proportional to the distinct nodes, not to their expansion.
 *
 * Returns: %TRUE if the nodes are equal
 *
 * Since: 1.0
 */
gboolean
yaml_node_equal(
    gconstpointer a,
    gconstpointer b
);

/* JSON-GLib interoperability */

/**
 * yaml_node_from_json_node:
 * @json_node: a #JsonNode
 *
 * Creates a #YamlNode from a #JsonNode.
 * This performs a deep conversion of the JSON structure. A JSON string
 * stays a string: its text is not resolved to a boolean or a number.
 *
 * Returns: (transfer full): a new #YamlNode
 *
 * Since: 1.0
 */
YamlNode *
yaml_node_from_json_node(JsonNode *json_node);

/**
 * yaml_node_to_json_node:
 * @node: a #YamlNode
 *
 * Creates a #JsonNode from a #YamlNode.
 * This performs a deep conversion to JSON.
 *
 * JSON has no aliases, so a node the tree shares is written out at every
 * reference.  A tree whose sharing would expand past
 * %YAML_NODE_MAX_ALIAS_EXPANSION nodes, or that refers back to itself, is
 * refused: this logs a warning and returns %NULL.  Use
 * yaml_node_to_json_node_full() to be told why instead.
 *
 * JSON cannot spell a non-finite number, so `.inf`, `-.inf` and `.nan`
 * become JSON strings holding their YAML text.
 *
 * Returns: (transfer full) (nullable): a new #JsonNode, or %NULL when the
 *   tree was refused
 *
 * Since: 1.0
 */
JsonNode *
yaml_node_to_json_node(YamlNode *node);

/**
 * yaml_node_to_json_node_full:
 * @node: a #YamlNode
 * @error: return location for a #GError, or %NULL
 *
 * Creates a #JsonNode from a #YamlNode, as yaml_node_to_json_node()
 * does, but reports a refused expansion as an error: a tree whose shared
 * subtrees (aliases) would expand past %YAML_NODE_MAX_ALIAS_EXPANSION
 * nodes, or that refers back to itself, fails with
 * %YAML_GENERATOR_ERROR_EXPANSION before anything is built.  The count
 * is taken first and costs one pass over the distinct nodes.  A tree that
 * nests deeper than %YAML_NODE_MAX_DEPTH fails with
 * %YAML_GENERATOR_ERROR_DEPTH.
 *
 * Returns: (transfer full) (nullable): a new #JsonNode, or %NULL with
 *   @error set
 *
 * Since: 1.0.1
 */
JsonNode *
yaml_node_to_json_node_full(
    YamlNode  *node,
    GError   **error
);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(YamlNode, yaml_node_unref)


/* ── Comments ─────────────────────────────────────────────────────────
 *
 * libyaml discards comments: they are not tokens and never reach the
 * document API, so a parse/emit round-trip through this library used to
 * silently delete every comment in the file.  That is fine for machine
 * data and unacceptable for a configuration file somebody hand-edits.
 *
 * Comments are recovered by the parser from the source text and anchored
 * by line number, which is an approximation with one visible consequence:
 * a comment is associated with whatever node begins on the next
 * non-blank line, so a comment written between two members attaches to the
 * later one.  That is what a reader means almost always, and it is stable
 * across round-trips.
 *
 * Capture is opt-in via yaml_parser_set_capture_comments(), and emission is
 * opt-in via yaml_generator_set_emit_comments(), so nothing changes for
 * existing callers.
 */

/**
 * yaml_node_get_leading_comments:
 * @node: a #YamlNode
 *
 * Gets the whole-line comments preceding @node, in source order, with
 * the leading '#' and one following space removed: every comment block
 * between @node and the content above it.  A bare '#' is an empty string;
 * a blank line between two comment blocks is a %NULL element, so blocks
 * separated by a blank line -- a commented-out option above the next key
 * -- survive a round-trip.
 *
 * Returns: (transfer none) (nullable) (element-type utf8): the comments, or
 *   %NULL if @node has none
 */
GPtrArray *
yaml_node_get_leading_comments(YamlNode *node);

/**
 * yaml_node_set_leading_comments:
 * @node: a #YamlNode
 * @comments: (nullable) (element-type utf8): comment lines without '#', or
 *   %NULL to clear
 *
 * Replaces the leading comments of @node.  The array is copied.  A %NULL
 * element is a blank line between two comment blocks, as
 * yaml_node_get_leading_comments() gives it.
 */
void
yaml_node_set_leading_comments(YamlNode  *node,
                               GPtrArray *comments);

/**
 * yaml_node_add_leading_comment:
 * @node: a #YamlNode
 * @comment: a comment line, without the leading '#'
 *
 * Appends one line to @node's leading comments.  Pass an empty string for a
 * blank separator line.
 */
void
yaml_node_add_leading_comment(YamlNode    *node,
                              const gchar *comment);

/**
 * yaml_node_get_trailing_comment:
 * @node: a #YamlNode
 *
 * Gets the comment that shared @node's own line, if any, with the leading
 * '#' and one following space removed.
 *
 * Returns: (transfer none) (nullable): the comment, or %NULL
 */
const gchar *
yaml_node_get_trailing_comment(YamlNode *node);

/**
 * yaml_node_set_trailing_comment:
 * @node: a #YamlNode
 * @comment: (nullable): a comment without the leading '#', or %NULL to clear
 *
 * Sets the comment emitted on the same line as @node.
 */
void
yaml_node_set_trailing_comment(YamlNode    *node,
                               const gchar *comment);

/**
 * yaml_node_get_blank_before:
 * @node: a #YamlNode
 *
 * Returns: %TRUE if a blank line separated @node (or its comment block)
 *   from whatever came before it
 */
gboolean
yaml_node_get_blank_before(YamlNode *node);

/**
 * yaml_node_set_blank_before:
 * @node: a #YamlNode
 * @blank_before: whether to emit a blank line above @node
 *
 * Controls whether a generator writing comments puts a blank line above
 * @node.  Set by the parser from the source so that the spacing an author
 * used between sections survives a write-back.
 */
void
yaml_node_set_blank_before(YamlNode *node,
                           gboolean  blank_before);

/**
 * yaml_node_get_foot_comments:
 * @node: a #YamlNode
 *
 * Gets the comments after a mapping's last member, indented as its
 * members -- a commented-out option at the end of a section -- in the
 * form yaml_node_get_leading_comments() uses: a bare '#' is an empty
 * string, a blank line between two blocks is %NULL.  Without them such a
 * block belonged to the next key, at the next key's indentation, and a
 * commented option moved out of its section on the first write.
 *
 * Returns: (transfer none) (nullable) (element-type utf8): the comments,
 *   or %NULL if @node has none
 */
GPtrArray *
yaml_node_get_foot_comments(YamlNode *node);

/**
 * yaml_node_set_foot_comments:
 * @node: a #YamlNode
 * @comments: (nullable) (element-type utf8): the comment lines, or %NULL
 *   to clear
 * @blank_before: whether a blank line separates them from the member
 *   above
 *
 * Replaces the foot comments of @node.  The array is copied.
 */
void
yaml_node_set_foot_comments(YamlNode  *node,
                            GPtrArray *comments,
                            gboolean   blank_before);

/**
 * yaml_node_get_foot_blank_before:
 * @node: a #YamlNode
 *
 * Returns: whether a blank line sits above @node's foot comments
 */
gboolean
yaml_node_get_foot_blank_before(YamlNode *node);

/**
 * yaml_node_clear_comments:
 * @node: a #YamlNode
 *
 * Removes every comment attached to @node.  Does not recurse.
 */
void
yaml_node_clear_comments(YamlNode *node);

/**
 * yaml_node_has_comments:
 * @node: a #YamlNode
 *
 * Returns: %TRUE if @node carries any leading or trailing comment
 */
gboolean
yaml_node_has_comments(YamlNode *node);

G_END_DECLS

#endif /* __YAML_NODE_H__ */
