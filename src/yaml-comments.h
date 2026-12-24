/* yaml-comments.h
 *
 * Copyright 2026 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Private: recovery of comments from YAML source text.
 *
 * libyaml throws comments away.  They are not tokens, they never reach the
 * document API, and there is no option to keep them -- so a parse/emit
 * round-trip through this library silently deleted every comment in the
 * file.  Tolerable for machine data, not for a config file a person edits.
 *
 * This recovers them from the source text and indexes them by line, so the
 * parser can attach each one to whatever node begins on the next content
 * line.
 *
 * The one thing that makes this correct rather than a regex guess: a '#'
 * is only a comment when it is not inside a scalar.  `password: "a#b"` and
 * a block scalar containing a shell script both contain '#' characters
 * that are content.  So before looking at any text, we run libyaml's own
 * scanner over the source and record exactly which columns of which lines
 * are covered by tokens.  Anything a token covers is content, by
 * definition, and is never considered.
 */

#ifndef __YAML_COMMENTS_H__
#define __YAML_COMMENTS_H__

#include <glib.h>

G_BEGIN_DECLS

typedef struct _YamlCommentIndex YamlCommentIndex;

/*
 * Builds a line-indexed view of the comments in @data.
 *
 * Returns NULL when the source cannot be scanned (malformed YAML); the
 * caller carries on without comments rather than failing the parse, since
 * the real parser will report the syntax error with a better message.
 */
YamlCommentIndex *
yaml_comment_index_new(const gchar *data,
                       gsize        length);

void
yaml_comment_index_free(YamlCommentIndex *index);

/*
 * Collects the whole-line comments above @line (0-based), in source
 * order, with '#' and one following space removed: the comment blocks
 * that end at @line, including any separated from it, and from each
 * other, by blank lines -- up to content, a line already taken (the
 * file's header) or the top of the file.  A blank line between two
 * comment lines is a NULL element; a bare '#' is an empty string.
 * Blank lines above the topmost comment are not in the result: whether
 * there were any is @blank_above.
 *
 * Returns: (transfer full) (nullable): a GPtrArray of gchar*, or NULL when
 *   there is no comment above @line.
 */
GPtrArray *
yaml_comment_index_take_leading_full(YamlCommentIndex *index,
                                     guint             line,
                                     gboolean         *blank_above);

/*
 * yaml_comment_index_take_leading_full() for a sequence entry whose
 * content starts at @line and whose dash is on @dash_line, a line above
 * (yaml_comment_index_get_dash_line()), or -1.  The walk goes through the
 * dash's line and takes the comment beside it.
 *
 * Returns: (transfer full) (nullable): a GPtrArray of gchar*, or NULL
 */
GPtrArray *
yaml_comment_index_take_entry_leading(YamlCommentIndex *index,
                                      guint             line,
                                      gint              dash_line,
                                      gboolean         *blank_above);

/*
 * The line (0-based) of the dash of the block sequence entry whose
 * content starts at @line and @column, when the dash is on a line above
 * it; -1 when it is not, or when nothing of the kind starts there.
 */
gint
yaml_comment_index_get_dash_line(YamlCommentIndex *index,
                                 guint             line,
                                 guint             column);

/*
 * The comments at the end of a block mapping that ends at @end_line
 * (0-based, the line of whatever follows it): those indented at
 * @min_column or deeper -- the mapping's members' column -- above
 * @end_line and below its last member, with the blank lines between them
 * as NULL elements.  @blank_above says whether a blank line separates
 * them from the member above.  Taken, so the next key does not claim
 * them too.
 *
 * Returns: (transfer full) (nullable): a GPtrArray of gchar*, or NULL
 */
GPtrArray *
yaml_comment_index_take_foot(YamlCommentIndex *index,
                             guint             end_line,
                             guint             min_column,
                             gboolean         *blank_above);

/*
 * The comments indented beneath @key_line (0-based) whose value is empty
 * -- a section whose every option is commented out -- down to content or
 * a comment no deeper than the key, with blank lines between them as
 * NULL elements.  Taken.
 *
 * Returns: (transfer full) (nullable): a GPtrArray of gchar*, or NULL
 */
GPtrArray *
yaml_comment_index_take_below(YamlCommentIndex *index,
                              guint             key_line,
                              gboolean         *blank_above);

/* yaml_comment_index_take_leading_full() without @blank_above. */
GPtrArray *
yaml_comment_index_take_leading(YamlCommentIndex *index,
                                guint             line);

/*
 * Whether a blank line sits above @line, or above the comment run that
 * ends at @line - 1.  Used to keep the spacing between sections.
 */
gboolean
yaml_comment_index_has_blank_before(YamlCommentIndex *index,
                                    guint             line);

/*
 * Takes the comment block at the very top of the file -- the run of
 * comment lines from line 0 down to the first blank or content line.
 *
 * Separate from take_leading() because the root node's start mark is the
 * first key's line, so both have an equal claim to anything above it and
 * whichever ran first would win.  Taken downward from the top instead.
 *
 * Returns: (transfer full) (nullable): a GPtrArray of gchar*, or NULL
 */
GPtrArray *
yaml_comment_index_take_header(YamlCommentIndex *index);

/*
 * The comment sharing @line with content, if any and not yet claimed.
 * With @claim it is this caller's: nobody asking after it is given it.
 *
 * Returns: (transfer none) (nullable): the comment text, or NULL
 */
const gchar *
yaml_comment_index_get_trailing(YamlCommentIndex *index,
                                guint             line,
                                gboolean          claim);

G_END_DECLS

#endif /* __YAML_COMMENTS_H__ */
