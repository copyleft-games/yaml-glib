/* yaml-writer.c
 *
 * Copyright 2026 Zach Podbielniak
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "yaml-writer.h"
#include "yaml-private.h"
#include "yaml-mapping.h"
#include "yaml-sequence.h"

#include <string.h>

static void render_node(GString  *out,
                        YamlNode *node,
                        guint     depth,
                        guint     indent_spaces);

/*
 * libyaml only looks this far, in characters, for the ':' that makes a
 * scalar a key.  A longer one has to be announced with '?'.
 */
#define MAX_SIMPLE_KEY_LENGTH (1000)

gsize
yaml_text_break_width(const gchar *text)
{
    const guchar *p = (const guchar *)text;

    if (p[0] == '\r')
        return p[1] == '\n' ? 2 : 1;
    if (p[0] == '\n')
        return 1;
    if (p[0] == 0xc2 && p[1] == 0x85)
        return 2;
    if (p[0] == 0xe2 && p[1] == 0x80 && (p[2] == 0xa8 || p[2] == 0xa9))
        return 3;

    return 0;
}

/*
 * Whether @c may stand in a document as itself, anywhere on a line: what
 * libyaml's reader accepts, less the characters its scanner ends a line
 * at and the byte order mark it may skip.
 */
static gboolean
char_is_printable(gunichar c)
{
    if (c == '\t' || (c >= 0x20 && c <= 0x7e))
        return TRUE;

    return (c >= 0xa0 && c <= 0xd7ff && c != 0x2028 && c != 0x2029) ||
           (c >= 0xe000 && c <= 0xfffd && c != 0xfeff) ||
           (c >= 0x10000 && c <= 0x10ffff);
}

/*
 * Whether some character of @value, newlines aside, can only be written as
 * an escape.  Raw, a control character makes the document unreadable, and
 * a line break other than '\n' ends a line that is still being written:
 * what follows it would be read as structure.
 *
 * Bytes that are not UTF-8 are passed over; yaml_writer_render() refuses
 * the document that holds them.
 */
static gboolean
text_needs_escapes(const gchar *value)
{
    const gchar *p = value;

    while (*p != '\0')
    {
        gunichar c;

        if ((guchar)*p < 0x80)
        {
            if (*p != '\n' && !char_is_printable((guchar)*p))
                return TRUE;
            p++;
            continue;
        }

        c = g_utf8_get_char_validated(p, -1);
        if (c == (gunichar)-1 || c == (gunichar)-2)
        {
            p++;
            continue;
        }

        if (!char_is_printable(c))
            return TRUE;
        p = g_utf8_next_char(p);
    }

    return FALSE;
}

static void
append_indent(GString *out, guint depth, guint indent_spaces)
{
    guint i;
    guint width = depth * indent_spaces;

    for (i = 0; i < width; i++)
        g_string_append_c(out, ' ');
}

/*
 * A plain (unquoted) scalar is only safe when nothing about it could make a
 * reader -- or a parser -- take it for something else.  When in doubt this
 * says no and the value gets quoted, which is always correct and merely
 * less pretty.
 */
static gboolean
plain_scalar_is_safe(const gchar *value)
{
    static const gchar *const reserved[] = {
        "true", "false", "yes", "no", "on", "off",
        "null", "~", "y", "n", NULL
    };
    const gchar *p;
    gsize len;
    gsize i;

    if (value == NULL || *value == '\0')
        return FALSE;

    len = strlen(value);

    /* Leading or trailing space would be silently eaten on the way back in. */
    if (g_ascii_isspace(value[0]) || g_ascii_isspace(value[len - 1]))
        return FALSE;

    /*
     * An indicator in first position changes what the line means: '-' starts
     * a sequence entry, '#' a comment, '?' and ':' mapping structure, and
     * so on.
     */
    if (strchr("-?:,[]{}#&*!|>'\"%@`", value[0]) != NULL)
        return FALSE;

    /* At the start of a line this ends the document. */
    if (g_str_has_prefix(value, "..."))
        return FALSE;

    /* These would come back as booleans or null rather than as strings. */
    for (i = 0; reserved[i] != NULL; i++)
    {
        if (g_ascii_strcasecmp(value, reserved[i]) == 0)
            return FALSE;
    }

    /*
     * Anything that parses as a number would come back as one, whether
     * YAML spells it that way (0o17, .inf) or only strtod() does.
     */
    if (yaml_scalar_text_is_typed(value))
        return FALSE;
    {
        gchar *end = NULL;

        g_ascii_strtod(value, &end);
        if (end != NULL && *end == '\0')
            return FALSE;
    }

    /* DEL, C1 and the wider line breaks; the loop below has the rest. */
    if (text_needs_escapes(value))
        return FALSE;

    for (p = value; *p != '\0'; p++)
    {
        /* Control characters and newlines need a quoted or block form. */
        if ((guchar)*p < 0x20)
            return FALSE;

        /* ": " ends a key; " #" starts a comment.  Either splits the value. */
        if (p[0] == ':' && (p[1] == ' ' || p[1] == '\0'))
            return FALSE;
        if (p[0] == ' ' && p[1] == '#')
            return FALSE;
    }

    return TRUE;
}

/*
 * True for the values plain_scalar_is_safe() rejects purely because they
 * would come back as a bool, a number or null -- which is exactly right
 * when we do not know the author's intent, and exactly wrong when we do.
 * A scalar the source wrote plain meant that type.
 */
static gboolean
scalar_was_plain_typed(const gchar *value)
{
    static const gchar *const typed[] = {
        "true", "false", "yes", "no", "on", "off",
        "null", "~", NULL
    };
    gchar *end = NULL;
    gsize i;

    /* strtod() skips a leading blank, and so would the reader. */
    if (value == NULL || *value == '\0' || g_ascii_isspace(value[0]))
        return FALSE;

    if (yaml_scalar_text_is_typed(value))
        return TRUE;

    for (i = 0; typed[i] != NULL; i++)
    {
        if (g_ascii_strcasecmp(value, typed[i]) == 0)
            return TRUE;
    }

    g_ascii_strtod(value, &end);
    return (end != NULL && *end == '\0');
}

/*
 * Single-quoted style is the one that needs no escaping beyond doubling the
 * quote itself: backslashes stay literal, which is what a Windows path or a
 * regex in a config file wants.
 */
static void
append_single_quoted(GString *out, const gchar *value)
{
    const gchar *p;

    g_string_append_c(out, '\'');
    for (p = value; *p != '\0'; p++)
    {
        if (*p == '\'')
            g_string_append(out, "''");
        else
            g_string_append_c(out, *p);
    }
    g_string_append_c(out, '\'');
}

/*
 * Double-quoted style can say any string at all, on one line.  It is what
 * is left when a value holds something no other style can carry.
 */
static void
append_double_quoted(GString *out, const gchar *value)
{
    const gchar *p = value;

    g_string_append_c(out, '"');
    while (*p != '\0')
    {
        gunichar c = g_utf8_get_char_validated(p, -1);

        /* Not UTF-8: copied as it is, for yaml_writer_render() to refuse. */
        if (c == (gunichar)-1 || c == (gunichar)-2)
        {
            g_string_append_c(out, *p);
            p++;
            continue;
        }

        if (c == '"' || c == '\\')
        {
            g_string_append_c(out, '\\');
            g_string_append_c(out, (gchar)c);
        }
        else if (c == '\n')
            g_string_append(out, "\\n");
        else if (c == '\r')
            g_string_append(out, "\\r");
        else if (c == '\t')
            g_string_append(out, "\\t");
        else if (char_is_printable(c))
            g_string_append_unichar(out, c);
        else if (c <= 0xff)
            g_string_append_printf(out, "\\x%02X", c);
        else if (c <= 0xffff)
            g_string_append_printf(out, "\\u%04X", c);
        else
            g_string_append_printf(out, "\\U%08X", c);

        p = g_utf8_next_char(p);
    }
    g_string_append_c(out, '"');
}

/* Any string, on the line it is on. */
static void
append_quoted(GString *out, const gchar *value)
{
    if (strchr(value, '\n') != NULL || text_needs_escapes(value))
        append_double_quoted(out, value);
    else
        append_single_quoted(out, value);
}

static void
append_trailing_comment(GString *out, YamlNode *node);

/*
 * Whether a string with newlines in it can be a literal block.  Not when
 * a character needs escaping, and not when there is nothing but blank
 * space in it: a block finds its indentation from its text.
 */
static gboolean
literal_block_is_possible(const gchar *value)
{
    return value[strspn(value, " \t\n")] != '\0' &&
           !text_needs_escapes(value);
}

/*
 * A multi-line string goes out as a literal block scalar.  Double-quoting
 * it with \n escapes would round-trip correctly and be unreadable, and
 * these are configuration files people read.
 *
 * The header says what the text alone does not:
 *
 *  - the indentation, when the first line that is not empty starts with a
 *    blank.  A reader takes the block's indentation from that line, so
 *    without it the text loses its own, and the next line that is
 *    indented less ends the block and is read as structure;
 *  - the chomping.  Without '-' on a value that does not end in a newline
 *    the parser adds one, and the value grows by a newline every time the
 *    file is written back; without '+' on one that ends in several, it
 *    keeps one of them.
 *
 * A trailing comment goes on the header too.  Below the text it would be
 * a line of it.
 */
static void
append_literal_block(GString     *out,
                     YamlNode    *node,
                     const gchar *value,
                     guint        depth,
                     guint        indent_spaces)
{
    g_auto(GStrv) lines = NULL;
    const gchar *first;
    gsize length = strlen(value);
    gboolean trailing_newline;
    gboolean keep;
    guint i;
    guint n;

    trailing_newline = (length > 0 && value[length - 1] == '\n');
    keep = (length > 1 && trailing_newline && value[length - 2] == '\n');

    g_string_append_c(out, '|');

    first = value + strspn(value, "\n");
    if (*first == ' ' || *first == '\t')
        g_string_append_printf(out, "%u", indent_spaces);

    if (keep)
        g_string_append_c(out, '+');
    else if (!trailing_newline)
        g_string_append_c(out, '-');

    append_trailing_comment(out, node);
    g_string_append_c(out, '\n');

    lines = g_strsplit(value, "\n", -1);
    n = g_strv_length(lines);

    /* g_strsplit leaves an empty final element for a trailing newline. */
    if (trailing_newline && n > 0)
        n--;

    for (i = 0; i < n; i++)
    {
        /*
         * The newlines that end a kept block are the value's own: they
         * stay empty lines, so nothing after them can be taken for text.
         */
        if (*lines[i] != '\0' || !keep)
            append_indent(out, depth + 1, indent_spaces);
        g_string_append(out, lines[i]);
        g_string_append_c(out, '\n');
    }

    /* A blank line below sets the block apart; a kept one would own it. */
    if (!keep)
        g_string_append_c(out, '\n');
}

static void
append_scalar(GString  *out,
              YamlNode *node)
{
    const gchar *value;

    if (yaml_node_get_node_type(node) == YAML_NODE_NULL)
    {
        g_string_append(out, "null");
        return;
    }

    value = yaml_node_get_string(node);
    if (value == NULL)
    {
        g_string_append(out, "null");
        return;
    }

    /* However it was written, only one style can carry these. */
    if (strchr(value, '\n') != NULL || text_needs_escapes(value))
    {
        append_double_quoted(out, value);
        return;
    }

    /*
     * How it was written in the source wins over what we would pick.
     *
     * yaml-glib models every scalar as a string, so by the time it reaches
     * here `true` and `'true'` look identical -- and the safe guess quotes
     * both, which silently turns a boolean into a string on a round-trip.
     * The parser records the original style precisely so that does not
     * happen.  A node built programmatically has no style, and only then
     * does the heuristic decide.
     */
    switch (yaml_node_get_scalar_style(node))
    {
        case YAML_SCALAR_STYLE_PLAIN:
            /*
             * It came in plain, so it can go out plain -- unless it has
             * since been changed to something that would no longer parse
             * that way.
             */
            if (plain_scalar_is_safe(value) || scalar_was_plain_typed(value))
            {
                g_string_append(out, value);
                return;
            }
            break;

        case YAML_SCALAR_STYLE_SINGLE_QUOTED:
        case YAML_SCALAR_STYLE_DOUBLE_QUOTED:
            append_single_quoted(out, value);
            return;

        case YAML_SCALAR_STYLE_LITERAL:
        case YAML_SCALAR_STYLE_FOLDED:
        case YAML_SCALAR_STYLE_ANY:
        default:
            break;
    }

    if (plain_scalar_is_safe(value))
        g_string_append(out, value);
    else
        append_single_quoted(out, value);
}

/*
 * Writes a value that starts on the same line as its key or dash, its
 * trailing comment, and the end of the line.  An empty mapping or
 * sequence goes out in flow style: "{}" and "[]" are the only way to say
 * "present but empty" in block style, and losing that distinction turns an
 * explicitly empty agents list into a null one.
 */
static void
append_inline_value(GString  *out,
                    YamlNode *node,
                    guint     depth,
                    guint     indent_spaces)
{
    const gchar *value;

    switch (yaml_node_get_node_type(node))
    {
        case YAML_NODE_MAPPING:
            g_string_append(out, "{}");
            break;

        case YAML_NODE_SEQUENCE:
            g_string_append(out, "[]");
            break;

        case YAML_NODE_SCALAR:
        case YAML_NODE_NULL:
        default:
            value = yaml_node_get_scalar(node);
            if (value != NULL && strchr(value, '\n') != NULL &&
                literal_block_is_possible(value))
            {
                append_literal_block(out, node, value, depth, indent_spaces);
                return;
            }

            append_scalar(out, node);
            break;
    }

    append_trailing_comment(out, node);
    g_string_append_c(out, '\n');
}

/*
 * A blank line, unless there is one already.  A literal block that keeps
 * its closing newlines ends in one, and another would become part of it.
 */
static void
append_blank_line(GString *out)
{
    if (out->len > 1 && out->str[out->len - 1] == '\n' &&
        out->str[out->len - 2] == '\n')
        return;

    g_string_append_c(out, '\n');
}

static void
append_comment_lines(GString   *out,
                     GPtrArray *comments,
                     guint      depth,
                     guint      indent_spaces);

static void
append_leading_comments(GString  *out,
                        YamlNode *node,
                        guint     depth,
                        guint     indent_spaces)
{
    /*
     * The separator goes above the comment block, not between the block and
     * the key: the comment belongs to what follows it.
     *
     * Never at the very start of the output, or the file would grow a
     * leading blank line every time it is written.
     */
    if (yaml_node_get_blank_before(node) && out->len > 0)
        append_blank_line(out);

    append_comment_lines(out, yaml_node_get_leading_comments(node), depth,
                         indent_spaces);
}

/* A mapping's closing comments, after its last member, at its members' depth. */
static void
append_foot_comments(GString  *out,
                     YamlNode *node,
                     guint     depth,
                     guint     indent_spaces)
{
    GPtrArray *comments = yaml_node_get_foot_comments(node);

    if (comments == NULL)
        return;

    if (yaml_node_get_foot_blank_before(node) && out->len > 0)
        append_blank_line(out);

    append_comment_lines(out, comments, depth, indent_spaces);
}

/*
 * The next line of a comment's text, up to @end, with what no document may
 * hold replaced.  A comment has no escapes, so a character that cannot be
 * read back is lost whatever is done; a line break in one is worse, since
 * what follows it would be read as a key.
 */
static void
append_comment_text(GString *out, const gchar *text, const gchar *end)
{
    const gchar *p;

    for (p = text; p < end; p = g_utf8_next_char(p))
    {
        gunichar c = g_utf8_get_char(p);

        g_string_append_unichar(out, char_is_printable(c) ? c : 0xfffd);
    }
}

static void
append_comment_lines(GString   *out,
                     GPtrArray *comments,
                     guint      depth,
                     guint      indent_spaces)
{
    guint i;

    if (comments == NULL)
        return;

    for (i = 0; i < comments->len; i++)
    {
        const gchar *comment = g_ptr_array_index(comments, i);
        g_autofree gchar *valid = NULL;
        const gchar *line;

        /* A blank line between two comment blocks, kept as one. */
        if (comment == NULL)
        {
            if (i == 0)
                append_blank_line(out);
            else
                g_string_append_c(out, '\n');
            continue;
        }

        valid = g_utf8_make_valid(comment, -1);
        line = valid;

        /* A comment with line breaks in it is that many comment lines. */
        while (TRUE)
        {
            const gchar *end = line;

            while (*end != '\0' && yaml_text_break_width(end) == 0)
                end++;

            append_indent(out, depth, indent_spaces);

            /* An empty comment line is a bare '#', as it was written. */
            g_string_append(out, end == line ? "#" : "# ");
            append_comment_text(out, line, end);
            g_string_append_c(out, '\n');

            if (*end == '\0')
                break;

            line = end + yaml_text_break_width(end);
        }
    }
}

static void
append_trailing_comment(GString *out, YamlNode *node)
{
    const gchar *comment = yaml_node_get_trailing_comment(node);
    g_autofree gchar *valid = NULL;
    const gchar *p;

    if (comment == NULL || *comment == '\0')
        return;

    valid = g_utf8_make_valid(comment, -1);

    g_string_append(out, "  # ");
    p = valid;
    while (*p != '\0')
    {
        gsize width = yaml_text_break_width(p);

        /* It has one line to be on. */
        if (width > 0)
        {
            g_string_append_c(out, ' ');
            p += width;
            continue;
        }

        append_comment_text(out, p, g_utf8_next_char(p));
        p = g_utf8_next_char(p);
    }
}

/* A key and its ':', on the line already indented for it. */
static void
append_key(GString     *out,
           const gchar *key,
           guint        depth,
           guint        indent_spaces)
{
    g_autoptr(GString) text = g_string_new(NULL);

    if (plain_scalar_is_safe(key))
        g_string_append(text, key);
    else
        append_quoted(text, key);

    if (text->len > MAX_SIMPLE_KEY_LENGTH)
    {
        g_string_append(out, "? ");
        g_string_append_len(out, text->str, (gssize)text->len);
        g_string_append_c(out, '\n');
        append_indent(out, depth, indent_spaces);
    }
    else
    {
        g_string_append_len(out, text->str, (gssize)text->len);
    }

    g_string_append_c(out, ':');
}

/*
 * True when the node needs its own indented block beneath the key, rather
 * than sitting on the same line after "key: ".
 */
static gboolean
node_is_block(YamlNode *node)
{
    YamlNodeType type = yaml_node_get_node_type(node);

    if (type == YAML_NODE_MAPPING)
        return yaml_mapping_get_size(yaml_node_get_mapping(node)) > 0;

    if (type == YAML_NODE_SEQUENCE)
        return yaml_sequence_get_length(yaml_node_get_sequence(node)) > 0;

    return FALSE;
}

static void
render_mapping(GString  *out,
               YamlNode *node,
               guint     depth,
               guint     indent_spaces)
{
    YamlMapping *mapping = yaml_node_get_mapping(node);
    GList *keys;
    GList *l;

    keys = yaml_mapping_get_members(mapping);

    for (l = keys; l != NULL; l = l->next)
    {
        const gchar *key = l->data;
        YamlNode *value = yaml_mapping_get_member(mapping, key);

        if (value == NULL)
            continue;

        append_leading_comments(out, value, depth, indent_spaces);
        append_indent(out, depth, indent_spaces);

        append_key(out, key, depth, indent_spaces);

        if (node_is_block(value))
        {
            append_trailing_comment(out, value);
            g_string_append_c(out, '\n');
            render_node(out, value, depth + 1, indent_spaces);
        }
        else if (yaml_node_get_node_type(value) == YAML_NODE_NULL &&
                 yaml_node_get_foot_comments(value) != NULL)
        {
            /*
             * An empty section with its options commented out beneath it:
             * written as it was, `key:` and the comments a level in.
             */
            append_trailing_comment(out, value);
            g_string_append_c(out, '\n');
            append_foot_comments(out, value, depth + 1, indent_spaces);
        }
        else
        {
            g_string_append_c(out, ' ');
            append_inline_value(out, value, depth, indent_spaces);
        }
    }

    g_list_free(keys);

    append_foot_comments(out, node, depth, indent_spaces);
}

/*
 * Writes the comment and blank lines rendered text opens with at @depth.
 *
 * Returns: where the rest of @text, its first line of content, begins
 */
static const gchar *
append_opening_comments(GString     *out,
                        const gchar *text,
                        guint        depth,
                        guint        indent_spaces)
{
    while (TRUE)
    {
        const gchar *start = text + strspn(text, " ");
        const gchar *end = strchr(start, '\n');

        if (end == NULL || (*start != '#' && *start != '\n'))
            return text;

        if (start == end)
        {
            append_blank_line(out);
        }
        else
        {
            append_indent(out, depth, indent_spaces);
            g_string_append_len(out, start, (gssize)(end - start) + 1);
        }

        text = end + 1;
    }
}

static void
render_sequence(GString  *out,
                YamlNode *node,
                guint     depth,
                guint     indent_spaces)
{
    YamlSequence *sequence = yaml_node_get_sequence(node);
    guint size = yaml_sequence_get_length(sequence);
    guint i;

    for (i = 0; i < size; i++)
    {
        YamlNode *element = yaml_sequence_get_element(sequence, i);

        if (element == NULL)
            continue;

        append_leading_comments(out, element, depth, indent_spaces);

        if (node_is_block(element))
        {
            /*
             * A block element starts on the dash's own line, so its first
             * child is written here at the current column and the rest
             * follow one level deeper.  Rendering into a scratch buffer and
             * splicing keeps that logic in one place instead of threading a
             * "first line already indented" flag through every level.
             */
            g_autoptr(GString) nested = g_string_new(NULL);
            const gchar *text;
            guint skip;

            render_node(nested, element, depth + 1, indent_spaces);

            /*
             * The first child's own comments go above the dash: beside it
             * they would be read back as the entry's, and move out one
             * level more on every write.
             */
            text = append_opening_comments(out, nested->str, depth,
                                           indent_spaces);

            append_indent(out, depth, indent_spaces);
            g_string_append(out, "- ");

            /*
             * This line's indentation and the "- " are already out.  What
             * the first line has beyond them stays, or with an indent wider
             * than two the first member would sit left of the others and
             * the block not parse.
             */
            for (skip = depth * indent_spaces + 2; skip > 0 && *text == ' ';
                 skip--)
                text++;

            g_string_append(out, text);
            continue;
        }

        append_indent(out, depth, indent_spaces);
        g_string_append(out, "- ");

        if (yaml_node_get_node_type(element) == YAML_NODE_NULL &&
            yaml_node_get_foot_comments(element) != NULL)
        {
            /* An entry with everything in it commented out, as for a key. */
            g_string_truncate(out, out->len - 1);
            append_trailing_comment(out, element);
            g_string_append_c(out, '\n');
            append_foot_comments(out, element, depth + 1, indent_spaces);
        }
        else
        {
            append_inline_value(out, element, depth, indent_spaces);
        }
    }
}

static void
render_node(GString  *out,
            YamlNode *node,
            guint     depth,
            guint     indent_spaces)
{
    switch (yaml_node_get_node_type(node))
    {
        case YAML_NODE_MAPPING:
            render_mapping(out, node, depth, indent_spaces);
            break;

        case YAML_NODE_SEQUENCE:
            render_sequence(out, node, depth, indent_spaces);
            break;

        case YAML_NODE_SCALAR:
        case YAML_NODE_NULL:
        default:
            append_indent(out, depth, indent_spaces);
            append_inline_value(out, node, depth, indent_spaces);
            break;
    }
}

gchar *
yaml_writer_render(YamlNode  *root,
                   guint      indent_spaces,
                   GError   **error)
{
    GString *out;

    g_return_val_if_fail(root != NULL, NULL);

    /* libyaml's own range; "- " needs two, a block header has one digit. */
    if (indent_spaces < 2 || indent_spaces > 9)
        indent_spaces = 2;

    out = g_string_new(NULL);

    /* The root's own comments are the file header. */
    append_leading_comments(out, root, 0, indent_spaces);

    switch (yaml_node_get_node_type(root))
    {
        case YAML_NODE_MAPPING:
            if (yaml_mapping_get_size(yaml_node_get_mapping(root)) == 0)
                g_string_append(out, "{}\n");
            else
                render_mapping(out, root, 0, indent_spaces);
            break;

        case YAML_NODE_SEQUENCE:
            if (yaml_sequence_get_length(yaml_node_get_sequence(root)) == 0)
                g_string_append(out, "[]\n");
            else
                render_sequence(out, root, 0, indent_spaces);
            break;

        default:
            append_inline_value(out, root, 0, indent_spaces);
            break;
    }

    /*
     * YAML has no way to say bytes that are not text, not even an escape.
     * Everything this writer adds is ASCII, so the document is UTF-8
     * exactly when every key and value in it is.
     */
    if (!g_utf8_validate(out->str, (gssize)out->len, NULL))
    {
        g_set_error(error,
                    YAML_GENERATOR_ERROR,
                    YAML_GENERATOR_ERROR_EMIT,
                    "Failed to emit scalar: a key or a value is not UTF-8");
        g_string_free(out, TRUE);
        return NULL;
    }

    return g_string_free(out, FALSE);
}
