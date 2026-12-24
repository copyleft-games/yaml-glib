/* yaml-comments.c
 *
 * Copyright 2026 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "yaml-comments.h"
#include "yaml-private.h"

#include <yaml.h>
#include <string.h>

typedef enum {
    LINE_CONTENT = 0,   /* has content, and possibly a trailing comment */
    LINE_COMMENT,       /* nothing but a comment */
    LINE_BLANK          /* nothing but whitespace */
} YamlLineKind;

typedef struct {
    YamlLineKind  kind;
    gchar        *comment;    /* owned; NULL when there is none */
    gint          last_token_end_col;  /* in characters, as libyaml counts;
                                        * -1 when no token ends on this line */
    gboolean      inside_token;        /* a multi-line token covers this line */
    gboolean      starts_inside;       /* a token from above ends on this line */
    gboolean      opens_flow_scalar;   /* a quoted or plain scalar starts here
                                        * and goes on below */
    guint         column;              /* where a whole-line comment's '#' is */
    guint         indent;              /* the line's leading whitespace */
} YamlLineInfo;

struct _YamlCommentIndex {
    GArray *lines;   /* YamlLineInfo, indexed by 0-based line number */

    /*
     * Lines already handed out as another node's leading comments.  Without
     * this, a comment block sitting above a nested mapping would be claimed
     * both by the mapping and by its first member, and be emitted twice on
     * the way back out.
     */
    GHashTable *consumed;

    /*
     * Where the content of a sequence entry starts, to the dash above it,
     * for an entry whose dash has a line of its own.  The document says
     * where the content is and nothing about the dash, whose line then
     * read as somebody else's content: a comment on it, or above it, was
     * nobody's and the next write dropped it.
     */
    GHashTable *dashes;   /* packed mark -> packed mark, both owned */
};

/* A line and column as one key. */
static gint64
pack_mark(guint line, guint column)
{
    return ((gint64)line << 32) | (gint64)column;
}

static void
line_info_clear(YamlLineInfo *info)
{
    g_clear_pointer(&info->comment, g_free);
}

/*
 * Strips the '#' and one following space, and trims trailing whitespace.
 * Keeping the text without its marker means the emitter owns how comments
 * are rendered, and re-emitting cannot accumulate '#' characters.
 */
static gchar *
extract_comment_text(const gchar *line, gsize hash_offset)
{
    const gchar *text = line + hash_offset + 1;
    gsize len;

    if (*text == ' ')
        text++;

    len = strlen(text);
    while (len > 0 && (text[len - 1] == '\r' ||
                       text[len - 1] == '\n' ||
                       text[len - 1] == '\t' ||
                       text[len - 1] == ' '))
    {
        len--;
    }

    return g_strndup(text, len);
}

/*
 * Runs libyaml's scanner over the source and records, per line, where the
 * last token ends and whether a multi-line token passes through.  This is
 * what makes the '#' search safe: a '#' at or after the last token's end
 * column on a content line is genuinely a comment, and a '#' on a line a
 * token passes through is genuinely not.
 */
static gboolean
scan_token_extents(const gchar *data, gsize length, GArray *lines,
                   GHashTable *dashes)
{
    yaml_parser_t parser;
    gboolean ok = TRUE;
    gboolean after_dash = FALSE;
    yaml_mark_t dash;

    memset(&dash, 0, sizeof(dash));

    if (!yaml_parser_initialize(&parser))
        return FALSE;

    yaml_parser_set_input_string(&parser,
                                 (const unsigned char *)data,
                                 length);

    while (TRUE)
    {
        yaml_token_t token;
        guint line;

        if (!yaml_parser_scan(&parser, &token))
        {
            ok = FALSE;
            break;
        }

        if (token.type == YAML_STREAM_END_TOKEN)
        {
            yaml_token_delete(&token);
            break;
        }

        /*
         * What follows a dash is its entry's content, or, when the entry
         * is empty, whatever comes after it -- which nothing will look up,
         * because it is not where an entry's content starts.
         */
        if (after_dash && token.start_mark.line > dash.line)
        {
            gint64 *content = g_new(gint64, 1);
            gint64 *above = g_new(gint64, 1);

            *content = pack_mark((guint)token.start_mark.line,
                                 (guint)token.start_mark.column);
            *above = pack_mark((guint)dash.line, (guint)dash.column);
            g_hash_table_replace(dashes, content, above);
        }

        after_dash = (token.type == YAML_BLOCK_ENTRY_TOKEN);
        if (after_dash)
            dash = token.start_mark;

        /* Interior lines of a multi-line token are pure content. */
        for (line = (guint)token.start_mark.line + 1;
             line < (guint)token.end_mark.line && line < lines->len;
             line++)
        {
            g_array_index(lines, YamlLineInfo, line).inside_token = TRUE;
        }

        if (token.start_mark.line < token.end_mark.line)
        {
            /*
             * The rest of the line a quoted or plain scalar starts on is
             * its text.  A block scalar's is not: its header can carry a
             * comment.
             */
            line = (guint)token.start_mark.line;
            if (line < lines->len && token.type == YAML_SCALAR_TOKEN &&
                token.data.scalar.style != YAML_LITERAL_SCALAR_STYLE &&
                token.data.scalar.style != YAML_FOLDED_SCALAR_STYLE)
            {
                g_array_index(lines, YamlLineInfo, line).opens_flow_scalar = TRUE;
            }

            /*
             * It ends on its last line, unless that is column 0, which is
             * how a block scalar says it ended with the line before.
             */
            line = (guint)token.end_mark.line;
            if (line < lines->len && token.end_mark.column > 0)
                g_array_index(lines, YamlLineInfo, line).starts_inside = TRUE;
        }

        line = (guint)token.end_mark.line;
        if (line < lines->len)
        {
            YamlLineInfo *info = &g_array_index(lines, YamlLineInfo, line);
            gint end_col = (gint)token.end_mark.column;

            if (end_col > info->last_token_end_col)
                info->last_token_end_col = end_col;
        }

        yaml_token_delete(&token);
    }

    yaml_parser_delete(&parser);
    return ok;
}

/*
 * Splits @data into the lines libyaml counts.  It ends a line at CR, CRLF,
 * NEL, LS and PS as well as at LF; splitting at LF alone put every line
 * after a lone CR out of step with the marks the comments are placed by.
 */
static gchar **
split_lines(const gchar *data)
{
    GPtrArray *lines = g_ptr_array_new();
    const gchar *start = data;
    const gchar *p = data;

    while (*p != '\0')
    {
        gsize width = yaml_text_break_width(p);

        if (width == 0)
        {
            p++;
            continue;
        }

        g_ptr_array_add(lines, g_strndup(start, (gsize)(p - start)));
        p += width;
        start = p;
    }

    g_ptr_array_add(lines, g_strdup(start));
    g_ptr_array_add(lines, NULL);

    return (gchar **)g_ptr_array_free(lines, FALSE);
}

/* Where character @column of @line begins, or NULL when it has no such one. */
static const gchar *
line_at_column(const gchar *line, gint column)
{
    while (column > 0 && *line != '\0')
    {
        line = g_utf8_next_char(line);
        column--;
    }

    return column == 0 ? line : NULL;
}

YamlCommentIndex *
yaml_comment_index_new(const gchar *data, gsize length)
{
    YamlCommentIndex *index;
    g_auto(GStrv) split = NULL;
    g_autofree gchar *owned = NULL;
    guint line_index;
    guint n_lines;

    g_return_val_if_fail(data != NULL, NULL);

    /* A byte order mark is not in the first line's columns. */
    if (length >= 3 && memcmp(data, "\xef\xbb\xbf", 3) == 0)
    {
        data += 3;
        length -= 3;
    }

    /*
     * libyaml also reads UTF-16, whose bytes are not text to look for a
     * '#' in; such a source has no comments here.
     */
    if (!g_utf8_validate(data, (gssize)length, NULL))
        length = 0;

    owned = g_strndup(data, length);
    split = split_lines(owned);
    n_lines = g_strv_length(split);

    index = g_new0(YamlCommentIndex, 1);
    index->lines = g_array_sized_new(FALSE, TRUE, sizeof(YamlLineInfo), n_lines);
    g_array_set_clear_func(index->lines, (GDestroyNotify)line_info_clear);
    g_array_set_size(index->lines, n_lines);
    index->consumed = g_hash_table_new(g_direct_hash, g_direct_equal);
    index->dashes = g_hash_table_new_full(g_int64_hash, g_int64_equal,
                                          g_free, g_free);

    for (line_index = 0; line_index < n_lines; line_index++)
    {
        g_array_index(index->lines, YamlLineInfo, line_index).last_token_end_col = -1;
    }

    /*
     * A source we cannot scan gets an index with no comments rather than a
     * failure.  The document parse that follows will report the syntax
     * error, and it will do so with a line and column; a second, vaguer
     * complaint from here would only obscure it.
     */
    if (!scan_token_extents(owned, length, index->lines, index->dashes))
        return index;

    for (line_index = 0; line_index < n_lines; line_index++)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, line_index);
        const gchar *line = split[line_index];
        const gchar *p;

        if (info->inside_token)
        {
            info->kind = LINE_CONTENT;
            continue;
        }

        p = line;
        while (*p == ' ' || *p == '\t')
            p++;

        info->indent = (guint)(p - line);

        if (*p == '\0' && !info->starts_inside)
        {
            info->kind = LINE_BLANK;
            continue;
        }

        if (*p == '#' && !info->starts_inside)
        {
            info->kind = LINE_COMMENT;
            info->column = (guint)(p - line);
            info->comment = extract_comment_text(line, (gsize)(p - line));
            continue;
        }

        info->kind = LINE_CONTENT;

        /*
         * Look for a trailing comment, but only past where the last token
         * on this line ended.  Searching the whole line would find the '#'
         * in `password: "a#b"` and cheerfully truncate the value on the way
         * back out.
         */
        if (info->last_token_end_col < 0 || info->opens_flow_scalar)
            continue;

        p = line_at_column(line, info->last_token_end_col);

        for (; p != NULL && *p != '\0'; p++)
        {
            if (*p == '#')
            {
                info->comment = extract_comment_text(line, (gsize)(p - line));
                break;
            }
        }
    }

    return index;
}

void
yaml_comment_index_free(YamlCommentIndex *index)
{
    if (index == NULL)
        return;

    g_array_unref(index->lines);
    g_hash_table_destroy(index->consumed);
    g_hash_table_destroy(index->dashes);
    g_free(index);
}

gint
yaml_comment_index_get_dash_line(YamlCommentIndex *index, guint line,
                                 guint column)
{
    const gint64 *dash;
    gint64 content = pack_mark(line, column);

    g_return_val_if_fail(index != NULL, -1);

    dash = g_hash_table_lookup(index->dashes, &content);

    return dash != NULL ? (gint)(*dash >> 32) : -1;
}

GPtrArray *
yaml_comment_index_take_entry_leading(YamlCommentIndex *index, guint line,
                                      gint dash_line, gboolean *blank_above)
{
    GPtrArray *out;
    GPtrArray *reversed;
    gint cursor;
    guint i;
    gboolean saw_comment = FALSE;

    if (blank_above != NULL)
        *blank_above = FALSE;

    g_return_val_if_fail(index != NULL, NULL);

    if (line == 0 || line > index->lines->len)
        return NULL;

    reversed = g_ptr_array_new_with_free_func(g_free);

    /*
     * Walk upward over comments and the blank lines between them,
     * stopping at content, at a line already taken, or at the top.
     *
     * It used to stop at the first blank line.  That kept a file's header
     * off its first key -- but the header is taken first and marked
     * consumed, so it stops this walk anyway -- and it left every comment
     * block with a blank line under it belonging to nothing: the parse
     * kept it nowhere and the next write dropped it.  A generated config
     * that comments out every option it leaves at its default lost all of
     * them, with their explanations, on the first write (clawtilla
     * VENTURE #453).  A blank line between comment lines is kept as NULL,
     * so the blocks come back apart, as they were.
     */
    for (cursor = (gint)line - 1; cursor >= 0; cursor--)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, cursor);

        if (g_hash_table_contains(index->consumed, GINT_TO_POINTER(cursor)))
            break;

        if (info->kind == LINE_BLANK)
        {
            g_ptr_array_add(reversed, NULL);
            continue;
        }

        /*
         * The entry's own dash is part of the entry, not what ends it: the
         * comment beside it is one of the entry's, and so are those above.
         */
        if (cursor == dash_line)
        {
            if (info->comment != NULL)
            {
                g_ptr_array_add(reversed, g_strdup(info->comment));
                saw_comment = TRUE;
            }

            g_hash_table_add(index->consumed, GINT_TO_POINTER(cursor));
            continue;
        }

        if (info->kind != LINE_COMMENT)
            break;

        g_ptr_array_add(reversed, g_strdup(info->comment ? info->comment : ""));
        saw_comment = TRUE;

        g_hash_table_add(index->consumed, GINT_TO_POINTER(cursor));
    }

    /* Blank lines above the topmost comment are the node's blank_before. */
    while (reversed->len > 0 &&
           g_ptr_array_index(reversed, reversed->len - 1) == NULL)
    {
        g_ptr_array_remove_index(reversed, reversed->len - 1);

        if (blank_above != NULL && saw_comment)
            *blank_above = TRUE;
    }

    if (!saw_comment)
    {
        g_ptr_array_unref(reversed);
        return NULL;
    }

    out = g_ptr_array_new_with_free_func(g_free);
    for (i = reversed->len; i > 0; i--)
    {
        const gchar *comment = g_ptr_array_index(reversed, i - 1);

        g_ptr_array_add(out, comment != NULL ? g_strdup(comment) : NULL);
    }

    g_ptr_array_unref(reversed);

    return out;
}

GPtrArray *
yaml_comment_index_take_leading_full(YamlCommentIndex *index, guint line,
                                     gboolean *blank_above)
{
    return yaml_comment_index_take_entry_leading(index, line, -1, blank_above);
}

GPtrArray *
yaml_comment_index_take_leading(YamlCommentIndex *index, guint line)
{
    return yaml_comment_index_take_leading_full(index, line, NULL);
}

GPtrArray *
yaml_comment_index_take_foot(YamlCommentIndex *index, guint end_line,
                             guint min_column, gboolean *blank_above)
{
    GPtrArray *reversed;
    GPtrArray *out;
    gint cursor;
    guint i;
    gboolean saw_comment = FALSE;

    if (blank_above != NULL)
        *blank_above = FALSE;

    g_return_val_if_fail(index != NULL, NULL);

    if (end_line == 0)
        return NULL;

    if (end_line > index->lines->len)
        end_line = index->lines->len;

    reversed = g_ptr_array_new_with_free_func(g_free);

    /*
     * Upward from where the mapping ends, over the comments indented as
     * its members (or deeper) and the blank lines between them, to its
     * last member's content.  A shallower comment belongs to whatever
     * comes next, and a line already taken -- an inner mapping's own foot
     * -- ends the walk as content would.
     */
    /*
     * libyaml ends a block mapping at the next shallower token, so the
     * walk can start below comments that belong to that token -- the next
     * key's own, at its column.  Those, and the blank lines among them,
     * are stepped over (and left for that key) until the first comment
     * indented as this mapping's members.
     */
    for (cursor = (gint)end_line - 1; cursor >= 0; cursor--)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, cursor);

        if (g_hash_table_contains(index->consumed, GINT_TO_POINTER(cursor)))
            break;

        if (info->kind == LINE_BLANK)
            continue;

        if (info->kind != LINE_COMMENT || info->column >= min_column)
            break;
    }

    for (; cursor >= 0; cursor--)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, cursor);

        if (g_hash_table_contains(index->consumed, GINT_TO_POINTER(cursor)))
            break;

        if (info->kind == LINE_BLANK)
        {
            g_ptr_array_add(reversed, NULL);
            continue;
        }

        if (info->kind != LINE_COMMENT || info->column < min_column)
            break;

        g_ptr_array_add(reversed, g_strdup(info->comment ? info->comment : ""));
        saw_comment = TRUE;
        g_hash_table_add(index->consumed, GINT_TO_POINTER(cursor));
    }

    /* Blank lines below the block are the next key's, not the foot's. */
    while (reversed->len > 0 && g_ptr_array_index(reversed, 0) == NULL)
        g_ptr_array_remove_index(reversed, 0);

    /* Blank lines above it say a blank line separates it from the member. */
    while (reversed->len > 0 &&
           g_ptr_array_index(reversed, reversed->len - 1) == NULL)
    {
        g_ptr_array_remove_index(reversed, reversed->len - 1);

        if (blank_above != NULL)
            *blank_above = TRUE;
    }

    if (!saw_comment || reversed->len == 0)
    {
        g_ptr_array_unref(reversed);
        if (blank_above != NULL)
            *blank_above = FALSE;
        return NULL;
    }

    out = g_ptr_array_new_with_free_func(g_free);
    for (i = reversed->len; i > 0; i--)
    {
        const gchar *comment = g_ptr_array_index(reversed, i - 1);

        g_ptr_array_add(out, comment != NULL ? g_strdup(comment) : NULL);
    }

    g_ptr_array_unref(reversed);
    return out;
}

GPtrArray *
yaml_comment_index_take_header(YamlCommentIndex *index)
{
    GPtrArray *out;
    guint cursor;
    guint i;

    g_return_val_if_fail(index != NULL, NULL);

    /*
     * The header runs from the top of the file down to the first line that
     * is not a comment.  Taken downward rather than upward because the root
     * node's start mark is the first key's line, which the first key has an
     * equal claim to -- anchoring the header there would make whichever of
     * the two ran first win.
     *
     * It is only a header if a blank line follows it.  A comment block sitting
     * directly on top of the first key is about that key:
     *
     *     # what this file is        # how chatty the log is
     *                                log_level: info
     *     log_level: info
     *      ^ header                   ^ not a header
     *
     * Same separator rule as everywhere else, so there is one thing to
     * learn rather than two.
     */
    for (cursor = 0; cursor < index->lines->len; cursor++)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, cursor);

        if (info->kind != LINE_COMMENT)
            break;

        if (g_hash_table_contains(index->consumed, GINT_TO_POINTER((gint)cursor)))
            return NULL;
    }

    if (cursor == 0)
        return NULL;

    if (cursor >= index->lines->len)
        return NULL;

    if (g_array_index(index->lines, YamlLineInfo, cursor).kind != LINE_BLANK)
        return NULL;

    out = g_ptr_array_new_with_free_func(g_free);

    for (i = 0; i < cursor; i++)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, i);

        g_ptr_array_add(out, g_strdup(info->comment ? info->comment : ""));
        g_hash_table_add(index->consumed, GINT_TO_POINTER((gint)i));
    }

    if (out->len == 0)
    {
        g_ptr_array_unref(out);
        return NULL;
    }

    return out;
}

gboolean
yaml_comment_index_has_blank_before(YamlCommentIndex *index, guint line)
{
    gint cursor;

    g_return_val_if_fail(index != NULL, FALSE);

    if (line == 0 || line > index->lines->len)
        return FALSE;

    /* Step over the comment run, then look at what is above it. */
    for (cursor = (gint)line - 1; cursor >= 0; cursor--)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, cursor);

        if (info->kind == LINE_COMMENT)
            continue;

        return (info->kind == LINE_BLANK);
    }

    /*
     * Reaching the top of the file is not a blank line: a leading newline
     * would be added to the output on every write.
     */
    return FALSE;
}

const gchar *
yaml_comment_index_get_trailing(YamlCommentIndex *index, guint line,
                                gboolean claim)
{
    YamlLineInfo *info;

    g_return_val_if_fail(index != NULL, NULL);

    if (line >= index->lines->len)
        return NULL;

    info = &g_array_index(index->lines, YamlLineInfo, line);

    if (info->kind != LINE_CONTENT)
        return NULL;

    if (g_hash_table_contains(index->consumed, GINT_TO_POINTER((gint)line)))
        return NULL;

    /* A content line ends the walks above whether it is taken or not. */
    if (claim && info->comment != NULL)
        g_hash_table_add(index->consumed, GINT_TO_POINTER((gint)line));

    return info->comment;
}

GPtrArray *
yaml_comment_index_take_below(YamlCommentIndex *index, guint key_line,
                              gboolean *blank_above)
{
    GPtrArray *out;
    guint min_column;
    guint cursor;
    gboolean saw_comment = FALSE;

    if (blank_above != NULL)
        *blank_above = FALSE;

    g_return_val_if_fail(index != NULL, NULL);

    if (key_line >= index->lines->len)
        return NULL;

    /* Deeper than the key: a member it would have, had it any. */
    min_column = g_array_index(index->lines, YamlLineInfo, key_line).indent + 1;
    out = g_ptr_array_new_with_free_func(g_free);

    for (cursor = key_line + 1; cursor < index->lines->len; cursor++)
    {
        YamlLineInfo *info = &g_array_index(index->lines, YamlLineInfo, cursor);

        if (g_hash_table_contains(index->consumed, GINT_TO_POINTER((gint)cursor)))
            break;

        if (info->kind == LINE_BLANK)
        {
            if (!saw_comment)
            {
                if (blank_above != NULL)
                    *blank_above = TRUE;
                continue;
            }

            g_ptr_array_add(out, NULL);
            continue;
        }

        if (info->kind != LINE_COMMENT || info->column < min_column)
            break;

        g_ptr_array_add(out, g_strdup(info->comment ? info->comment : ""));
        saw_comment = TRUE;
        g_hash_table_add(index->consumed, GINT_TO_POINTER((gint)cursor));
    }

    /* Blank lines below the block are the next key's. */
    while (out->len > 0 && g_ptr_array_index(out, out->len - 1) == NULL)
        g_ptr_array_remove_index(out, out->len - 1);

    if (!saw_comment)
    {
        g_ptr_array_unref(out);
        if (blank_above != NULL)
            *blank_above = FALSE;
        return NULL;
    }

    return out;
}
