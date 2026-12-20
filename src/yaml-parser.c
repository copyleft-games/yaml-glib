/* yaml-parser.c
 *
 * Copyright 2025 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * YamlParser implementation using libyaml.
 */

#include "yaml-parser.h"
#include "yaml-document.h"
#include "yaml-node.h"
#include "yaml-mapping.h"
#include "yaml-sequence.h"
#include "yaml-private.h"
#include "yaml-comments.h"
#include <yaml.h>
#include <string.h>

typedef struct
{
    GPtrArray   *documents;
    gboolean     immutable;
    gboolean     capture_comments;
    guint64      max_alias_expansion;
    guint        current_line;
    guint        current_column;
} YamlParserPrivate;

G_DEFINE_TYPE_WITH_PRIVATE(YamlParser, yaml_parser, G_TYPE_OBJECT)

enum {
    PROP_0,
    PROP_IMMUTABLE,
    PROP_MAX_ALIAS_EXPANSION,
    N_PROPS
};

static GParamSpec *properties[N_PROPS];

enum {
    SIGNAL_PARSE_START,
    SIGNAL_DOCUMENT_START,
    SIGNAL_DOCUMENT_END,
    SIGNAL_PARSE_END,
    SIGNAL_ERROR,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

static void
yaml_parser_finalize(GObject *object)
{
    YamlParser *self = YAML_PARSER(object);
    YamlParserPrivate *priv = yaml_parser_get_instance_private(self);

    g_ptr_array_free(priv->documents, TRUE);

    G_OBJECT_CLASS(yaml_parser_parent_class)->finalize(object);
}

static void
yaml_parser_get_property(
    GObject    *object,
    guint       prop_id,
    GValue     *value,
    GParamSpec *pspec
)
{
    YamlParser *self = YAML_PARSER(object);
    YamlParserPrivate *priv = yaml_parser_get_instance_private(self);

    switch (prop_id)
    {
        case PROP_IMMUTABLE:
            g_value_set_boolean(value, priv->immutable);
            break;

        case PROP_MAX_ALIAS_EXPANSION:
            g_value_set_uint64(value, priv->max_alias_expansion);
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
            break;
    }
}

static void
yaml_parser_set_property(
    GObject      *object,
    guint         prop_id,
    const GValue *value,
    GParamSpec   *pspec
)
{
    YamlParser *self = YAML_PARSER(object);
    YamlParserPrivate *priv = yaml_parser_get_instance_private(self);

    switch (prop_id)
    {
        case PROP_IMMUTABLE:
            priv->immutable = g_value_get_boolean(value);
            break;

        case PROP_MAX_ALIAS_EXPANSION:
            priv->max_alias_expansion = g_value_get_uint64(value);
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
            break;
    }
}

static void
yaml_parser_class_init(YamlParserClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = yaml_parser_finalize;
    object_class->get_property = yaml_parser_get_property;
    object_class->set_property = yaml_parser_set_property;

    /**
     * YamlParser:immutable:
     *
     * Whether parsed documents should be immutable.
     *
     * Since: 1.0
     */
    properties[PROP_IMMUTABLE] =
        g_param_spec_boolean("immutable",
                             "Immutable",
                             "Whether parsed documents are immutable",
                             FALSE,
                             G_PARAM_READWRITE |
                             G_PARAM_CONSTRUCT |
                             G_PARAM_STATIC_STRINGS);

    /**
     * YamlParser:max-alias-expansion:
     *
     * The most nodes a document's aliases may add when followed, over and
     * above the distinct nodes it holds; 0 means no limit.  A document
     * past it fails to load with %YAML_GLIB_PARSER_ERROR_ALIAS_EXPANSION.
     * Defaults to %YAML_NODE_MAX_ALIAS_EXPANSION.
     *
     * Since: 1.0.2
     */
    properties[PROP_MAX_ALIAS_EXPANSION] =
        g_param_spec_uint64("max-alias-expansion",
                            "Max alias expansion",
                            "Most nodes aliases may add; 0 for no limit",
                            0, G_MAXUINT64,
                            YAML_NODE_MAX_ALIAS_EXPANSION,
                            G_PARAM_READWRITE |
                            G_PARAM_CONSTRUCT |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, N_PROPS, properties);

    /**
     * YamlParser::parse-start:
     * @parser: the parser
     *
     * Emitted when parsing starts.
     *
     * Since: 1.0
     */
    signals[SIGNAL_PARSE_START] =
        g_signal_new("parse-start",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     G_STRUCT_OFFSET(YamlParserClass, parse_start),
                     NULL, NULL, NULL,
                     G_TYPE_NONE, 0);

    /**
     * YamlParser::document-start:
     * @parser: the parser
     *
     * Emitted when a document starts.
     *
     * Since: 1.0
     */
    signals[SIGNAL_DOCUMENT_START] =
        g_signal_new("document-start",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     G_STRUCT_OFFSET(YamlParserClass, document_start),
                     NULL, NULL, NULL,
                     G_TYPE_NONE, 0);

    /**
     * YamlParser::document-end:
     * @parser: the parser
     * @document: the completed document
     *
     * Emitted when a document ends.
     *
     * Since: 1.0
     */
    signals[SIGNAL_DOCUMENT_END] =
        g_signal_new("document-end",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     G_STRUCT_OFFSET(YamlParserClass, document_end),
                     NULL, NULL, NULL,
                     G_TYPE_NONE, 1, YAML_TYPE_DOCUMENT);

    /**
     * YamlParser::parse-end:
     * @parser: the parser
     *
     * Emitted when parsing ends.
     *
     * Since: 1.0
     */
    signals[SIGNAL_PARSE_END] =
        g_signal_new("parse-end",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     G_STRUCT_OFFSET(YamlParserClass, parse_end),
                     NULL, NULL, NULL,
                     G_TYPE_NONE, 0);

    /**
     * YamlParser::error:
     * @parser: the parser
     * @error: the error
     *
     * Emitted when a parse error occurs.
     *
     * Since: 1.0
     */
    signals[SIGNAL_ERROR] =
        g_signal_new("error",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     G_STRUCT_OFFSET(YamlParserClass, error),
                     NULL, NULL, NULL,
                     G_TYPE_NONE, 1, G_TYPE_ERROR);
}

static void
yaml_parser_init(YamlParser *self)
{
    YamlParserPrivate *priv = yaml_parser_get_instance_private(self);

    priv->documents = g_ptr_array_new_with_free_func(g_object_unref);
    priv->immutable = FALSE;
    priv->capture_comments = FALSE;
    priv->max_alias_expansion = YAML_NODE_MAX_ALIAS_EXPANSION;
    priv->current_line = 0;
    priv->current_column = 0;
}

YamlParser *
yaml_parser_new(void)
{
    return g_object_new(YAML_TYPE_PARSER, NULL);
}

YamlParser *
yaml_parser_new_immutable(void)
{
    return g_object_new(YAML_TYPE_PARSER,
                        "immutable", TRUE,
                        NULL);
}

gboolean
yaml_parser_get_immutable(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);

    priv = yaml_parser_get_instance_private(parser);

    return priv->immutable;
}

void
yaml_parser_set_immutable(
    YamlParser *parser,
    gboolean    immutable
)
{
    YamlParserPrivate *priv;

    g_return_if_fail(YAML_IS_PARSER(parser));

    priv = yaml_parser_get_instance_private(parser);
    priv->immutable = immutable;
}

/*
 * Internal: move the comments sitting around @line onto @node.
 *
 * Called with the line of the thing a reader would say the comment is
 * about -- a mapping key, or a sequence element -- rather than the line
 * libyaml happens to record for the value.
 */
static void
attach_comments(
    YamlNode         *node,
    YamlCommentIndex *comments,
    guint             line
)
{
    GPtrArray *leading;
    const gchar *trailing;
    gboolean blank_above = FALSE;

    leading = yaml_comment_index_take_leading_full(comments, line,
                                                   &blank_above);

    /*
     * With comments, the blank line that matters is the one above the
     * topmost of them; without, the one directly above the node.
     */
    yaml_node_set_blank_before(node,
                               leading != NULL
                               ? blank_above
                               : yaml_comment_index_has_blank_before(comments,
                                                                     line));

    if (leading != NULL)
    {
        yaml_node_set_leading_comments(node, leading);
        g_ptr_array_unref(leading);
    }

    trailing = yaml_comment_index_get_trailing(comments, line);
    if (trailing != NULL)
        yaml_node_set_trailing_comment(node, trailing);
}

/*
 * A node whose conversion has started and not finished.
 *
 * Distinct from "not seen" (absent) and from "converted" (the node), so
 * a reference reaching one of these is a cycle rather than a repeat.
 * Never dereferenced; it is only ever compared.
 */
#define YAML_NODE_IN_PROGRESS ((YamlNode *)(gpointer)1)

static void
anchors_value_free(gpointer value)
{
    if (value != NULL && value != YAML_NODE_IN_PROGRESS)
        yaml_node_unref(value);
}

/*
 * Internal: Convert a libyaml node to a YamlNode.
 * Recursively processes all children.
 */
static YamlNode *
convert_yaml_node(
    yaml_document_t  *doc,
    yaml_node_t      *ynode,
    GHashTable       *anchors,
    YamlCommentIndex *comments,
    gint              anchor_line
)
{
    YamlNode *node;

    if (ynode == NULL)
        return NULL;

    /*
     * An alias and its anchor are the *same* yaml_node_t, so a document
     * that references one twice used to be converted twice, and one that
     * references itself was converted for ever.
     *
     * libyaml registers an anchor before it loads the anchored node's
     * children, so `a: &x { self: *x }` is a genuinely cyclic
     * yaml_document_t -- twenty-seven bytes, and this function recursed
     * into it until the stack ran out.  Anything that reads a YAML file
     * somebody else can write inherited that.
     *
     * @anchors was created for exactly this, threaded through every
     * recursive call and destroyed at the end, and never once inserted
     * into or looked up: the guard was written and never wired up.  It
     * is wired up here, keyed on the libyaml node rather than on the
     * anchor name -- an alias is resolved by libyaml before we see it,
     * so the name is not what identifies a repeat.
     *
     * A node still being built is a cycle rather than a repeat.  It is
     * refused instead of shared: sharing it would make the tree
     * unfreeable and send every recursive consumer -- the generator
     * among them -- round the loop this function just stopped going
     * round.
     */
    if (anchors != NULL)
    {
        YamlNode *seen = g_hash_table_lookup(anchors, ynode);

        if (seen == YAML_NODE_IN_PROGRESS)
            return NULL;

        if (seen != NULL)
            return yaml_node_ref(seen);

        g_hash_table_insert(anchors, ynode, YAML_NODE_IN_PROGRESS);
    }

    node = yaml_node_alloc();

    /*
     * Claim comments before descending, not after.
     *
     * Conversion is depth-first, so attaching on the way back up lets the
     * innermost node reach a comment first.  For
     *
     *     # the first agent
     *     - id: chief
     *
     * the scalar `chief` and the sequence entry are both anchored to the
     * same line; done bottom-up, `chief` wins and the comment ends up
     * buried on a value nobody was commenting about.  Outermost-first
     * gives it to the entry, which is what was meant.
     */
    if (comments != NULL && anchor_line >= 0)
        attach_comments(node, comments, (guint)anchor_line);

    /* Handle tag */
    if (ynode->tag != NULL)
    {
        const gchar *tag = (const gchar *)ynode->tag;
        /* Skip default tags */
        if (!g_str_has_prefix(tag, "tag:yaml.org,2002:"))
        {
            yaml_node_set_tag(node, tag);
        }
    }

    switch (ynode->type)
    {
        case YAML_SCALAR_NODE:
        {
            const gchar *scalar_value = (const gchar *)ynode->data.scalar.value;

            /*
             * Check for null values.  Only a plain scalar can be null
             * (YAML 1.2 core schema: "", ~, null): a quoted "null", "~"
             * or "" is the string it spells.
             */
            if (scalar_value == NULL ||
                (ynode->data.scalar.style == YAML_PLAIN_SCALAR_STYLE &&
                 yaml_scalar_text_reads_as_null(scalar_value)))
            {
                yaml_node_init_null(node);

                /*
                 * A key with nothing after it and its options commented out
                 * beneath: those comments are its own, at their depth, or
                 * they would become the next key's and move to its column.
                 */
                if (comments != NULL && anchor_line >= 0 &&
                    (scalar_value == NULL || scalar_value[0] == '\0'))
                {
                    gboolean below_blank = FALSE;
                    GPtrArray *below = yaml_comment_index_take_below(
                        comments, (guint)anchor_line, &below_blank);

                    if (below != NULL)
                    {
                        yaml_node_set_foot_comments(node, below, below_blank);
                        g_ptr_array_unref(below);
                    }
                }
            }
            else
            {
                yaml_node_init_string(node, scalar_value);

                /*
                 * Only a plain scalar is resolved, as only a plain one can
                 * be null: a quoted or block scalar is the string it
                 * spells.  Resolving 'yes' and '0x10' made a string the
                 * generator had quoted on purpose come back from
                 * yaml_node_to_json_node() as true and 16 (VENTURE #905).
                 * The typed getters still read the text, so a quoted
                 * "42" is 42 to yaml_node_get_int().
                 */
                if (ynode->data.scalar.style != YAML_PLAIN_SCALAR_STYLE)
                    yaml_node_mark_string_internal(node);
            }

            /*
             * Remember how it was written.  Without this every scalar comes
             * back styleless, and a writer that has to guess will quote
             * anything that could be mistaken for another type -- turning a
             * plain `enabled: true` into `enabled: 'true'` and changing a
             * boolean into a string on the way through.
             */
            switch (ynode->data.scalar.style)
            {
                case YAML_PLAIN_SCALAR_STYLE:
                    yaml_node_set_scalar_style(node, YAML_SCALAR_STYLE_PLAIN);
                    break;
                case YAML_SINGLE_QUOTED_SCALAR_STYLE:
                    yaml_node_set_scalar_style(node, YAML_SCALAR_STYLE_SINGLE_QUOTED);
                    break;
                case YAML_DOUBLE_QUOTED_SCALAR_STYLE:
                    yaml_node_set_scalar_style(node, YAML_SCALAR_STYLE_DOUBLE_QUOTED);
                    break;
                case YAML_LITERAL_SCALAR_STYLE:
                    yaml_node_set_scalar_style(node, YAML_SCALAR_STYLE_LITERAL);
                    break;
                case YAML_FOLDED_SCALAR_STYLE:
                    yaml_node_set_scalar_style(node, YAML_SCALAR_STYLE_FOLDED);
                    break;
                case YAML_ANY_SCALAR_STYLE:
                default:
                    break;
            }
            break;
        }

        case YAML_SEQUENCE_NODE:
        {
            yaml_node_item_t *item;

            yaml_node_init(node, YAML_NODE_SEQUENCE);

            for (item = ynode->data.sequence.items.start;
                 item < ynode->data.sequence.items.top;
                 item++)
            {
                yaml_node_t *child_ynode = yaml_document_get_node(doc, *item);
                YamlNode *child = convert_yaml_node(
                    doc, child_ynode, anchors, comments,
                    child_ynode != NULL ? (gint)child_ynode->start_mark.line : -1);

                if (child != NULL)
                {
                    yaml_sequence_add_element(
                        yaml_node_get_sequence(node),
                        child
                    );
                    yaml_node_unref(child);
                }
            }
            break;
        }

        case YAML_MAPPING_NODE:
        {
            yaml_node_pair_t *pair;

            yaml_node_init(node, YAML_NODE_MAPPING);

            for (pair = ynode->data.mapping.pairs.start;
                 pair < ynode->data.mapping.pairs.top;
                 pair++)
            {
                yaml_node_t *key_ynode = yaml_document_get_node(doc, pair->key);
                yaml_node_t *value_ynode = yaml_document_get_node(doc, pair->value);
                const gchar *key = NULL;

                if (key_ynode != NULL && key_ynode->type == YAML_SCALAR_NODE)
                {
                    key = (const gchar *)key_ynode->data.scalar.value;
                }

                if (key != NULL)
                {
                    YamlNode *value = convert_yaml_node(
                        doc, value_ynode, anchors, comments,
                        key_ynode != NULL ? (gint)key_ynode->start_mark.line : -1);

                    if (value != NULL)
                    {
                        yaml_mapping_set_member(
                            yaml_node_get_mapping(node),
                            key,
                            value
                        );
                        yaml_node_unref(value);
                    }
                }
            }

            /*
             * Its own closing comments, after its members have taken
             * theirs and before the key that follows does: a
             * commented-out option at the end of a section stays in the
             * section.  Block mappings only -- a flow mapping is one line.
             */
            if (comments != NULL &&
                ynode->data.mapping.style != YAML_FLOW_MAPPING_STYLE)
            {
                gboolean foot_blank = FALSE;
                GPtrArray *foot = yaml_comment_index_take_foot(
                    comments, (guint)ynode->end_mark.line,
                    (guint)ynode->start_mark.column, &foot_blank);

                if (foot != NULL)
                {
                    yaml_node_set_foot_comments(node, foot, foot_blank);
                    g_ptr_array_unref(foot);
                }
            }
            break;
        }

        default:
            yaml_node_init_null(node);
            break;
    }

    /*
     * Built: replace the in-progress marker with the node itself, so a
     * later alias to the same anchor shares it rather than converting
     * the whole subtree again.  Without this an anchor referenced nine
     * deep by nine aliases was 9^9 conversions -- a 478-byte file that
     * exhausted four gigabytes in six seconds.
     */
    if (anchors != NULL)
        g_hash_table_insert(anchors, ynode, yaml_node_ref(node));

    return node;
}

/*
 * Internal: Parse YAML from data buffer.
 */
static gboolean
yaml_parser_parse_internal(
    YamlParser   *self,
    const gchar  *data,
    gsize         length,
    GError      **error
)
{
    YamlParserPrivate *priv = yaml_parser_get_instance_private(self);
    yaml_parser_t parser;
    yaml_document_t doc;
    gboolean success = TRUE;
    GHashTable *anchors;
    YamlCommentIndex *comments = NULL;

    /*
     * Built once for the whole source, before the document parse.  It needs
     * its own scanner pass, so it is only paid for when the caller asked
     * for comments.
     */
    if (priv->capture_comments)
        comments = yaml_comment_index_new(data, length);

    if (!yaml_parser_initialize(&parser))
    {
        g_set_error(error,
                    YAML_GLIB_PARSER_ERROR,
                    YAML_GLIB_PARSER_ERROR_UNKNOWN,
                    "Failed to initialize YAML parser");
        return FALSE;
    }

    yaml_parser_set_input_string(&parser,
                                  (const unsigned char *)data,
                                  length);

    g_signal_emit(self, signals[SIGNAL_PARSE_START], 0);

    /*
     * Keyed on the libyaml node, not on the anchor name: libyaml resolves
     * an alias to the very node it aliases before this code runs, so the
     * pointer is what identifies a repeat.  The marker value is not a
     * node and must not be unref'd, which anchors_value_free handles.
     */
    anchors = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                    NULL, anchors_value_free);

    while (TRUE)
    {
        YamlDocument *yaml_doc;
        yaml_node_t *root;
        YamlNode *root_node;
        GPtrArray *header;

        if (!yaml_parser_load(&parser, &doc))
        {
            if (parser.error != YAML_NO_ERROR)
            {
                priv->current_line = parser.problem_mark.line + 1;
                priv->current_column = parser.problem_mark.column + 1;

                GError *parse_error;

                /*
                 * Built locally and propagated afterwards: @error may be
                 * NULL, and ::error is emitted either way, so the signal
                 * must not be handed *error.  Doing so dereferenced the
                 * caller's NULL on every malformed input.
                 */
                parse_error = g_error_new(YAML_GLIB_PARSER_ERROR,
                                          YAML_GLIB_PARSER_ERROR_PARSE,
                                          "Parse error at line %u, column %u: %s",
                                          priv->current_line,
                                          priv->current_column,
                                          parser.problem ? parser.problem
                                                         : "unknown error");

                g_signal_emit(self, signals[SIGNAL_ERROR], 0, parse_error);
                g_propagate_error(error, parse_error);
                success = FALSE;
            }
            break;
        }

        root = yaml_document_get_root_node(&doc);
        if (root == NULL)
        {
            yaml_document_delete(&doc);
            break;
        }

        g_signal_emit(self, signals[SIGNAL_DOCUMENT_START], 0);

        /*
         * The file's header block is claimed first and separately.  It has
         * to be: the root's start mark is the first key's line, so the two
         * have an equal claim to anything above it, and the header would
         * otherwise reappear indented under whichever key won.
         */
        header = (comments != NULL)
                 ? yaml_comment_index_take_header(comments)
                 : NULL;

        /*
         * Emptied per document, not per parse.
         *
         * An anchor's scope is one document -- and more to the point the
         * memo is keyed on the libyaml node, and libyaml hands the next
         * document's nodes the very addresses the last one's occupied
         * once yaml_document_delete() has run.  Carried across, document
         * two's root was answered with document one's tree.
         */
        g_hash_table_remove_all(anchors);

        root_node = convert_yaml_node(&doc, root, anchors, comments, -1);

        /*
         * Converting kept every alias as a shared node, so this document
         * is small in memory however far it expands -- but anything that
         * walks it afterwards, in this library or in the caller's code,
         * follows each reference.  Nine levels of nine aliases is 306
         * bytes and 9^9 nodes, so refuse it here, where the caller is
         * already expecting an error (VENTURE #835).  Linear in the
         * distinct nodes; a document without aliases adds nothing.
         */
        if (root_node != NULL && priv->max_alias_expansion > 0)
        {
            guint64 expanded;
            guint64 distinct;

            /* a parsed tree has no cycles: the conversion refuses them */
            yaml_node_count_expansion(root_node, &expanded, &distinct);
            if (expanded - distinct > priv->max_alias_expansion)
            {
                GError *expansion_error;

                expansion_error = g_error_new(
                    YAML_GLIB_PARSER_ERROR,
                    YAML_GLIB_PARSER_ERROR_ALIAS_EXPANSION,
                    "Aliases expand %" G_GUINT64_FORMAT " distinct nodes "
                    "into %s%" G_GUINT64_FORMAT "; at most %"
                    G_GUINT64_FORMAT " repeats are allowed",
                    distinct,
                    expanded == G_MAXUINT64 ? "over " : "",
                    expanded,
                    priv->max_alias_expansion);

                g_signal_emit(self, signals[SIGNAL_ERROR], 0,
                              expansion_error);
                g_propagate_error(error, expansion_error);
                success = FALSE;

                g_clear_pointer(&header, g_ptr_array_unref);
                yaml_node_unref(root_node);
                yaml_document_delete(&doc);
                break;
            }
        }

        if (header != NULL)
        {
            if (root_node != NULL)
                yaml_node_set_leading_comments(root_node, header);
            g_ptr_array_unref(header);
        }

        yaml_doc = yaml_document_new();
        yaml_document_set_root(yaml_doc, root_node);
        yaml_node_unref(root_node);

        if (priv->immutable)
            yaml_document_seal(yaml_doc);

        g_ptr_array_add(priv->documents, yaml_doc);

        g_signal_emit(self, signals[SIGNAL_DOCUMENT_END], 0, yaml_doc);

        yaml_document_delete(&doc);
    }

    g_hash_table_destroy(anchors);
    g_clear_pointer(&comments, yaml_comment_index_free);
    yaml_parser_delete(&parser);

    g_signal_emit(self, signals[SIGNAL_PARSE_END], 0);

    return success;
}

gboolean
yaml_parser_load_from_file(
    YamlParser   *parser,
    const gchar  *filename,
    GError      **error
)
{
    g_autofree gchar *contents = NULL;
    gsize length;

    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);
    g_return_val_if_fail(filename != NULL, FALSE);

    if (!g_file_get_contents(filename, &contents, &length, error))
        return FALSE;

    return yaml_parser_parse_internal(parser, contents, length, error);
}

gboolean
yaml_parser_load_from_gfile(
    YamlParser   *parser,
    GFile        *file,
    GCancellable *cancellable,
    GError      **error
)
{
    g_autofree gchar *contents = NULL;
    gsize length;

    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);
    g_return_val_if_fail(G_IS_FILE(file), FALSE);

    if (!g_file_load_contents(file, cancellable, &contents, &length, NULL, error))
        return FALSE;

    return yaml_parser_parse_internal(parser, contents, length, error);
}

gboolean
yaml_parser_load_from_data(
    YamlParser   *parser,
    const gchar  *data,
    gssize        length,
    GError      **error
)
{
    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);
    g_return_val_if_fail(data != NULL, FALSE);

    if (length < 0)
        length = strlen(data);

    return yaml_parser_parse_internal(parser, data, length, error);
}

gboolean
yaml_parser_load_from_stream(
    YamlParser   *parser,
    GInputStream *stream,
    GCancellable *cancellable,
    GError      **error
)
{
    g_autoptr(GByteArray) data = NULL;
    guchar buffer[4096];
    gssize bytes_read;

    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);
    g_return_val_if_fail(G_IS_INPUT_STREAM(stream), FALSE);

    data = g_byte_array_new();

    while ((bytes_read = g_input_stream_read(stream, buffer, sizeof(buffer),
                                              cancellable, error)) > 0)
    {
        g_byte_array_append(data, buffer, bytes_read);
    }

    if (bytes_read < 0)
        return FALSE;

    return yaml_parser_parse_internal(parser,
                                       (const gchar *)data->data,
                                       data->len,
                                       error);
}

/* Async loading */

typedef struct
{
    YamlParser   *parser;
    GInputStream *stream;
    GByteArray   *data;
    guchar        buffer[4096];
} AsyncLoadData;

static void
async_load_data_free(AsyncLoadData *data)
{
    g_clear_object(&data->parser);
    g_clear_object(&data->stream);
    if (data->data != NULL)
        g_byte_array_free(data->data, TRUE);
    g_slice_free(AsyncLoadData, data);
}

static void
async_read_cb(GObject      *source,
              GAsyncResult *result,
              gpointer      user_data)
{
    GTask *task = G_TASK(user_data);
    AsyncLoadData *load_data = g_task_get_task_data(task);
    GError *error = NULL;
    gssize bytes_read;

    bytes_read = g_input_stream_read_finish(G_INPUT_STREAM(source),
                                            result, &error);

    if (bytes_read < 0)
    {
        g_task_return_error(task, error);
        g_object_unref(task);
        return;
    }

    if (bytes_read > 0)
    {
        g_byte_array_append(load_data->data, load_data->buffer, bytes_read);

        /* Continue reading into the heap-allocated buffer */
        g_input_stream_read_async(load_data->stream,
                                   load_data->buffer,
                                   sizeof(load_data->buffer),
                                   g_task_get_priority(task),
                                   g_task_get_cancellable(task),
                                   async_read_cb,
                                   task);
        return;
    }

    /* Done reading, parse the data */
    if (!yaml_parser_parse_internal(load_data->parser,
                                    (const gchar *)load_data->data->data,
                                    load_data->data->len,
                                    &error))
    {
        g_task_return_error(task, error);
    }
    else
    {
        g_task_return_boolean(task, TRUE);
    }

    g_object_unref(task);
}

void
yaml_parser_load_from_stream_async(
    YamlParser          *parser,
    GInputStream        *stream,
    GCancellable        *cancellable,
    GAsyncReadyCallback  callback,
    gpointer             user_data
)
{
    GTask *task;
    AsyncLoadData *load_data;

    g_return_if_fail(YAML_IS_PARSER(parser));
    g_return_if_fail(G_IS_INPUT_STREAM(stream));

    task = g_task_new(parser, cancellable, callback, user_data);
    g_task_set_source_tag(task, yaml_parser_load_from_stream_async);

    load_data = g_slice_new0(AsyncLoadData);
    load_data->parser = g_object_ref(parser);
    load_data->stream = g_object_ref(stream);
    load_data->data = g_byte_array_new();

    g_task_set_task_data(task, load_data, (GDestroyNotify)async_load_data_free);

    /* Read into the heap-allocated buffer in load_data to avoid
     * use-after-return: stack buffers would be gone by the time
     * the async callback fires. */
    g_input_stream_read_async(stream,
                               load_data->buffer,
                               sizeof(load_data->buffer),
                               G_PRIORITY_DEFAULT,
                               cancellable,
                               async_read_cb,
                               task);
}

gboolean
yaml_parser_load_from_stream_finish(
    YamlParser    *parser,
    GAsyncResult  *result,
    GError       **error
)
{
    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);
    g_return_val_if_fail(g_task_is_valid(result, parser), FALSE);

    return g_task_propagate_boolean(G_TASK(result), error);
}

static void
async_file_read_cb(GObject      *source,
                   GAsyncResult *result,
                   gpointer      user_data)
{
    GTask *task = G_TASK(user_data);
    YamlParser *parser = g_task_get_source_object(task);
    GError *error = NULL;
    g_autofree gchar *contents = NULL;
    gsize length;

    if (!g_file_load_contents_finish(G_FILE(source), result,
                                      &contents, &length, NULL, &error))
    {
        g_task_return_error(task, error);
        g_object_unref(task);
        return;
    }

    if (!yaml_parser_parse_internal(parser, contents, length, &error))
    {
        g_task_return_error(task, error);
    }
    else
    {
        g_task_return_boolean(task, TRUE);
    }

    g_object_unref(task);
}

void
yaml_parser_load_from_gfile_async(
    YamlParser          *parser,
    GFile               *file,
    GCancellable        *cancellable,
    GAsyncReadyCallback  callback,
    gpointer             user_data
)
{
    GTask *task;

    g_return_if_fail(YAML_IS_PARSER(parser));
    g_return_if_fail(G_IS_FILE(file));

    task = g_task_new(parser, cancellable, callback, user_data);
    g_task_set_source_tag(task, yaml_parser_load_from_gfile_async);

    g_file_load_contents_async(file, cancellable,
                                async_file_read_cb, task);
}

gboolean
yaml_parser_load_from_gfile_finish(
    YamlParser    *parser,
    GAsyncResult  *result,
    GError       **error
)
{
    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);
    g_return_val_if_fail(g_task_is_valid(result, parser), FALSE);

    return g_task_propagate_boolean(G_TASK(result), error);
}

/* Document access */

guint
yaml_parser_get_n_documents(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), 0);

    priv = yaml_parser_get_instance_private(parser);

    return priv->documents->len;
}

YamlDocument *
yaml_parser_get_document(
    YamlParser *parser,
    guint       index
)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), NULL);

    priv = yaml_parser_get_instance_private(parser);

    if (index >= priv->documents->len)
        return NULL;

    return g_ptr_array_index(priv->documents, index);
}

YamlDocument *
yaml_parser_dup_document(
    YamlParser *parser,
    guint       index
)
{
    YamlDocument *doc;

    doc = yaml_parser_get_document(parser, index);
    if (doc != NULL)
        return g_object_ref(doc);

    return NULL;
}

YamlDocument *
yaml_parser_steal_document(
    YamlParser *parser,
    guint       index
)
{
    YamlParserPrivate *priv;
    YamlDocument *doc;

    g_return_val_if_fail(YAML_IS_PARSER(parser), NULL);

    priv = yaml_parser_get_instance_private(parser);

    if (index >= priv->documents->len)
        return NULL;

    doc = g_ptr_array_index(priv->documents, index);
    g_ptr_array_remove_index(priv->documents, index);

    return doc;
}

YamlNode *
yaml_parser_get_root(YamlParser *parser)
{
    YamlDocument *doc;

    doc = yaml_parser_get_document(parser, 0);
    if (doc == NULL)
        return NULL;

    return yaml_document_get_root(doc);
}

YamlNode *
yaml_parser_dup_root(YamlParser *parser)
{
    YamlDocument *doc;

    doc = yaml_parser_get_document(parser, 0);
    if (doc == NULL)
        return NULL;

    return yaml_document_dup_root(doc);
}

YamlNode *
yaml_parser_steal_root(YamlParser *parser)
{
    YamlDocument *doc;

    doc = yaml_parser_get_document(parser, 0);
    if (doc == NULL)
        return NULL;

    return yaml_document_steal_root(doc);
}

guint
yaml_parser_get_current_line(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), 0);

    priv = yaml_parser_get_instance_private(parser);

    return priv->current_line;
}

guint
yaml_parser_get_current_column(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), 0);

    priv = yaml_parser_get_instance_private(parser);

    return priv->current_column;
}

void
yaml_parser_reset(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_if_fail(YAML_IS_PARSER(parser));

    priv = yaml_parser_get_instance_private(parser);

    g_ptr_array_set_size(priv->documents, 0);
    priv->current_line = 0;
    priv->current_column = 0;
}

void
yaml_parser_set_capture_comments(YamlParser *parser, gboolean capture)
{
    YamlParserPrivate *priv;

    g_return_if_fail(YAML_IS_PARSER(parser));

    priv = yaml_parser_get_instance_private(parser);
    priv->capture_comments = capture;
}

void
yaml_parser_set_max_alias_expansion(
    YamlParser *parser,
    guint64     max_nodes
)
{
    YamlParserPrivate *priv;

    g_return_if_fail(YAML_IS_PARSER(parser));

    priv = yaml_parser_get_instance_private(parser);
    if (priv->max_alias_expansion == max_nodes)
        return;

    priv->max_alias_expansion = max_nodes;
    g_object_notify_by_pspec(G_OBJECT(parser),
                             properties[PROP_MAX_ALIAS_EXPANSION]);
}

guint64
yaml_parser_get_max_alias_expansion(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), 0);

    priv = yaml_parser_get_instance_private(parser);
    return priv->max_alias_expansion;
}

gboolean
yaml_parser_get_capture_comments(YamlParser *parser)
{
    YamlParserPrivate *priv;

    g_return_val_if_fail(YAML_IS_PARSER(parser), FALSE);

    priv = yaml_parser_get_instance_private(parser);
    return priv->capture_comments;
}
