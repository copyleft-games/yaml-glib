/* yaml-parser.h
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * YamlParser - Parses YAML content into YamlDocument objects.
 */

#ifndef __YAML_PARSER_H__
#define __YAML_PARSER_H__

#include <glib.h>
#include <glib-object.h>
#include <gio/gio.h>
#include "yaml-types.h"
#include "yaml-document.h"
#include "yaml-node.h"

G_BEGIN_DECLS

#define YAML_TYPE_PARSER (yaml_parser_get_type())

G_DECLARE_DERIVABLE_TYPE(YamlParser, yaml_parser, YAML, PARSER, GObject)

/**
 * YamlParserClass:
 * @parent_class: the parent class
 * @parse_start: signal emitted when parsing starts
 * @document_start: signal emitted when a document starts
 * @document_end: signal emitted when a document ends
 * @parse_end: signal emitted when parsing ends
 * @error: signal emitted on parse error
 *
 * The class structure for #YamlParser.
 *
 * Since: 1.0
 */
struct _YamlParserClass
{
    GObjectClass parent_class;

    /* Signals */
    void (* parse_start)    (YamlParser   *parser);
    void (* document_start) (YamlParser   *parser);
    void (* document_end)   (YamlParser   *parser,
                             YamlDocument *document);
    void (* parse_end)      (YamlParser   *parser);
    void (* error)          (YamlParser   *parser,
                             const GError *error);

    /*< private >*/
    gpointer _reserved[8];
};

/**
 * yaml_parser_new:
 *
 * Creates a new #YamlParser.
 * Parsed documents will be mutable.
 *
 * Returns: (transfer full): a new #YamlParser
 *
 * Since: 1.0
 */
YamlParser *
yaml_parser_new(void);

/**
 * yaml_parser_new_immutable:
 *
 * Creates a new #YamlParser that produces immutable documents.
 * Immutable documents are sealed after parsing and cannot be modified.
 * This is useful for thread-safe sharing of parsed data.
 *
 * Returns: (transfer full): a new #YamlParser
 *
 * Since: 1.0
 */
YamlParser *
yaml_parser_new_immutable(void);

/**
 * yaml_parser_get_immutable:
 * @parser: a #YamlParser
 *
 * Checks whether @parser produces immutable documents.
 *
 * Returns: %TRUE if documents are immutable
 *
 * Since: 1.0
 */
gboolean
yaml_parser_get_immutable(YamlParser *parser);

/**
 * yaml_parser_set_immutable:
 * @parser: a #YamlParser
 * @immutable: whether to produce immutable documents
 *
 * Sets whether @parser should produce immutable documents.
 *
 * Since: 1.0
 */
void
yaml_parser_set_immutable(
    YamlParser *parser,
    gboolean    immutable
);

/* Synchronous loading */

/**
 * yaml_parser_load_from_file:
 * @parser: a #YamlParser
 * @filename: the path to the file to load
 * @error: (nullable): return location for a #GError
 *
 * Loads YAML content from a file.
 *
 * Returns: %TRUE on success
 *
 * Since: 1.0
 */
gboolean
yaml_parser_load_from_file(
    YamlParser   *parser,
    const gchar  *filename,
    GError      **error
);

/**
 * yaml_parser_load_from_gfile:
 * @parser: a #YamlParser
 * @file: a #GFile
 * @cancellable: (nullable): a #GCancellable
 * @error: (nullable): return location for a #GError
 *
 * Loads YAML content from a #GFile.
 *
 * Returns: %TRUE on success
 *
 * Since: 1.0
 */
gboolean
yaml_parser_load_from_gfile(
    YamlParser   *parser,
    GFile        *file,
    GCancellable *cancellable,
    GError      **error
);

/**
 * yaml_parser_load_from_data:
 * @parser: a #YamlParser
 * @data: (array length=length) (element-type guint8): the YAML data
 * @length: the length of @data, or -1 if null-terminated
 * @error: (nullable): return location for a #GError
 *
 * Loads YAML content from a string or byte array.
 *
 * Returns: %TRUE on success
 *
 * Since: 1.0
 */
gboolean
yaml_parser_load_from_data(
    YamlParser   *parser,
    const gchar  *data,
    gssize        length,
    GError      **error
);

/**
 * yaml_parser_load_from_stream:
 * @parser: a #YamlParser
 * @stream: a #GInputStream
 * @cancellable: (nullable): a #GCancellable
 * @error: (nullable): return location for a #GError
 *
 * Loads YAML content from an input stream.
 *
 * Returns: %TRUE on success
 *
 * Since: 1.0
 */
gboolean
yaml_parser_load_from_stream(
    YamlParser   *parser,
    GInputStream *stream,
    GCancellable *cancellable,
    GError      **error
);

/* Asynchronous loading */

/**
 * yaml_parser_load_from_stream_async:
 * @parser: a #YamlParser
 * @stream: a #GInputStream
 * @cancellable: (nullable): a #GCancellable
 * @callback: (scope async): callback to call when done
 * @user_data: user data for @callback
 *
 * Asynchronously loads YAML content from an input stream.
 *
 * Since: 1.0
 */
void
yaml_parser_load_from_stream_async(
    YamlParser          *parser,
    GInputStream        *stream,
    GCancellable        *cancellable,
    GAsyncReadyCallback  callback,
    gpointer             user_data
);

/**
 * yaml_parser_load_from_stream_finish:
 * @parser: a #YamlParser
 * @result: a #GAsyncResult
 * @error: (nullable): return location for a #GError
 *
 * Finishes an asynchronous load operation.
 *
 * Returns: %TRUE on success
 *
 * Since: 1.0
 */
gboolean
yaml_parser_load_from_stream_finish(
    YamlParser    *parser,
    GAsyncResult  *result,
    GError       **error
);

/**
 * yaml_parser_load_from_gfile_async:
 * @parser: a #YamlParser
 * @file: a #GFile
 * @cancellable: (nullable): a #GCancellable
 * @callback: (scope async): callback to call when done
 * @user_data: user data for @callback
 *
 * Asynchronously loads YAML content from a #GFile.
 *
 * Since: 1.0
 */
void
yaml_parser_load_from_gfile_async(
    YamlParser          *parser,
    GFile               *file,
    GCancellable        *cancellable,
    GAsyncReadyCallback  callback,
    gpointer             user_data
);

/**
 * yaml_parser_load_from_gfile_finish:
 * @parser: a #YamlParser
 * @result: a #GAsyncResult
 * @error: (nullable): return location for a #GError
 *
 * Finishes an asynchronous file load operation.
 *
 * Returns: %TRUE on success
 *
 * Since: 1.0
 */
gboolean
yaml_parser_load_from_gfile_finish(
    YamlParser    *parser,
    GAsyncResult  *result,
    GError       **error
);

/* Document access */

/**
 * yaml_parser_get_n_documents:
 * @parser: a #YamlParser
 *
 * Gets the number of documents parsed.
 *
 * Returns: the number of documents
 *
 * Since: 1.0
 */
guint
yaml_parser_get_n_documents(YamlParser *parser);

/**
 * yaml_parser_get_document:
 * @parser: a #YamlParser
 * @index: the document index
 *
 * Gets a document by index.
 *
 * Returns: (transfer none) (nullable): the document, or %NULL
 *
 * Since: 1.0
 */
YamlDocument *
yaml_parser_get_document(
    YamlParser *parser,
    guint       index
);

/**
 * yaml_parser_dup_document:
 * @parser: a #YamlParser
 * @index: the document index
 *
 * Gets a reference to a document by index.
 *
 * Returns: (transfer full) (nullable): the document, or %NULL
 *
 * Since: 1.0
 */
YamlDocument *
yaml_parser_dup_document(
    YamlParser *parser,
    guint       index
);

/**
 * yaml_parser_steal_document:
 * @parser: a #YamlParser
 * @index: the document index
 *
 * Steals a document from the parser.
 * The document is removed from the parser's list.
 *
 * Returns: (transfer full) (nullable): the document, or %NULL
 *
 * Since: 1.0
 */
YamlDocument *
yaml_parser_steal_document(
    YamlParser *parser,
    guint       index
);

/* Convenience for single-document YAML */

/**
 * yaml_parser_get_root:
 * @parser: a #YamlParser
 *
 * Gets the root node of the first document.
 * This is a convenience for single-document YAML files.
 *
 * Returns: (transfer none) (nullable): the root node, or %NULL
 *
 * Since: 1.0
 */
YamlNode *
yaml_parser_get_root(YamlParser *parser);

/**
 * yaml_parser_dup_root:
 * @parser: a #YamlParser
 *
 * Gets a reference to the root node of the first document.
 *
 * Returns: (transfer full) (nullable): the root node, or %NULL
 *
 * Since: 1.0
 */
YamlNode *
yaml_parser_dup_root(YamlParser *parser);

/**
 * yaml_parser_steal_root:
 * @parser: a #YamlParser
 *
 * Steals the root node from the first document.
 *
 * Returns: (transfer full) (nullable): the root node, or %NULL
 *
 * Since: 1.0
 */
YamlNode *
yaml_parser_steal_root(YamlParser *parser);

/* Position information */

/**
 * yaml_parser_get_current_line:
 * @parser: a #YamlParser
 *
 * Gets the current line number during or after parsing.
 *
 * Returns: the line number (1-based)
 *
 * Since: 1.0
 */
guint
yaml_parser_get_current_line(YamlParser *parser);

/**
 * yaml_parser_get_current_column:
 * @parser: a #YamlParser
 *
 * Gets the current column number during or after parsing.
 *
 * Returns: the column number (1-based)
 *
 * Since: 1.0
 */
guint
yaml_parser_get_current_column(YamlParser *parser);

/**
 * yaml_parser_reset:
 * @parser: a #YamlParser
 *
 * Resets the parser, clearing all parsed documents.
 *
 * Since: 1.0
 */
void
yaml_parser_reset(YamlParser *parser);


/**
 * yaml_parser_set_capture_comments:
 * @parser: a #YamlParser
 * @capture: whether to recover comments from the source
 *
 * Controls whether parsed nodes carry the comments that surrounded them in
 * the source text.
 *
 * libyaml discards comments -- they are not tokens and never reach the
 * document API -- so by default a parse/emit round-trip through this
 * library deletes every comment in the file.  That is fine for machine
 * data and wrong for a configuration file somebody hand-edits.
 *
 * With capture on, the parser recovers comments from the source and
 * attaches each one to the node that begins on the next content line, where
 * they can be read back with yaml_node_get_leading_comments() and written
 * out again by a generator with yaml_generator_set_emit_comments().
 *
 * This costs one extra scanner pass over the source, so it is off by
 * default rather than free.
 *
 * Since: 0.4.0
 */
void
yaml_parser_set_capture_comments(YamlParser *parser,
                                 gboolean    capture);

/**
 * yaml_parser_get_capture_comments:
 * @parser: a #YamlParser
 *
 * Returns: %TRUE if comment capture is enabled
 *
 * Since: 0.4.0
 */
gboolean
yaml_parser_get_capture_comments(YamlParser *parser);

/**
 * yaml_parser_set_max_alias_expansion:
 * @parser: a #YamlParser
 * @max_nodes: the most nodes aliases may add, or 0 for no limit
 *
 * Sets how far a document's aliases may expand before loading it fails.
 *
 * An alias is kept as a second reference to the node its anchor names,
 * so a document stays small in memory however much it repeats -- but
 * anything that walks it follows every reference, and nine levels of
 * nine aliases is about three hundred bytes that walk as 9^9 nodes.  The
 * parser counts, per document, how many nodes following every alias
 * would add over the distinct nodes it holds, and refuses the document
 * past @max_nodes with %YAML_GLIB_PARSER_ERROR_ALIAS_EXPANSION.  The
 * count is one pass over the distinct nodes; a document without aliases
 * adds nothing.
 *
 * On by default, at %YAML_NODE_MAX_ALIAS_EXPANSION.
 *
 * Since: 1.0.2
 */
void
yaml_parser_set_max_alias_expansion(
    YamlParser *parser,
    guint64     max_nodes
);

/**
 * yaml_parser_get_max_alias_expansion:
 * @parser: a #YamlParser
 *
 * Returns: the most nodes aliases may add, or 0 for no limit
 *
 * Since: 1.0.2
 */
guint64
yaml_parser_get_max_alias_expansion(YamlParser *parser);

G_END_DECLS

#endif /* __YAML_PARSER_H__ */
