#include "lexer.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* ---- growable word buffer ------------------------------------------------ */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} WordBuf;

static int wordbuf_push(WordBuf *b, char c)
{
    if (b->len + 1 >= b->cap) { /* keep room for the terminating NUL */
        size_t ncap = b->cap ? b->cap * 2 : 16;
        char *p = realloc(b->data, ncap);
        if (p == NULL)
            return -1;
        b->data = p;
        b->cap = ncap;
    }
    b->data[b->len++] = c;
    return 0;
}

/* Hand the buffer's memory to the caller as a NUL-terminated string. */
static char *wordbuf_take(WordBuf *b)
{
    if (wordbuf_push(b, '\0') != 0) /* also allocates for an empty word */
        return NULL;
    char *s = b->data;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return s;
}

/* ---- growable token list ------------------------------------------------- */

/* Appends a token. On success the list owns `text`; on failure the caller does. */
static int list_push(TokenList *list, size_t *cap, TokenKind kind, char *text)
{
    if (list->count == *cap) {
        size_t ncap = *cap ? *cap * 2 : 8;
        Token *p = realloc(list->items, ncap * sizeof *p);
        if (p == NULL)
            return -1;
        list->items = p;
        *cap = ncap;
    }
    list->items[list->count].kind = kind;
    list->items[list->count].text = text;
    list->count++;
    return 0;
}

/* ---- lexer --------------------------------------------------------------- */

static bool is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n';
}

static bool is_operator(char c)
{
    return c == '|' || c == '<' || c == '>' || c == '&';
}

/* A backslash with nothing after it, or only the newline getline() leaves. */
static bool is_trailing_escape(const char *p)
{
    return p[1] == '\0' || (p[1] == '\n' && p[2] == '\0');
}

LexStatus lexer_run(const char *line, TokenList *out)
{
    TokenList list = {0};
    size_t cap = 0;
    WordBuf word = {0};
    bool in_word = false; /* true once a word started, even if still empty ("") */
    LexStatus status = LEX_OK;

    if (line == NULL)
        line = "";

/* Emit the pending word, if any. Uses `status` + `goto fail` on allocation errors. */
#define FLUSH_WORD()                                                         \
    do {                                                                     \
        if (in_word) {                                                       \
            char *s_ = wordbuf_take(&word);                                  \
            if (s_ == NULL)                                                  \
                goto nomem;                                                  \
            if (list_push(&list, &cap, TOK_WORD, s_) != 0) {                 \
                free(s_);                                                    \
                goto nomem;                                                  \
            }                                                                \
            in_word = false;                                                 \
        }                                                                    \
    } while (0)

#define PUSH_CHAR(ch)                                                        \
    do {                                                                     \
        if (wordbuf_push(&word, (ch)) != 0)                                  \
            goto nomem;                                                      \
        in_word = true;                                                      \
    } while (0)

    for (const char *p = line; *p != '\0';) {
        char c = *p;

        if (is_blank(c)) {
            FLUSH_WORD();
            p++;
        } else if (is_operator(c)) {
            TokenKind kind;

            FLUSH_WORD();
            p++;
            if (c == '|') {
                kind = TOK_PIPE;
            } else if (c == '<') {
                kind = TOK_REDIR_IN;
            } else if (c == '&') {
                kind = TOK_BG;
            } else if (*p == '>') {
                kind = TOK_REDIR_APPEND;
                p++;
            } else {
                kind = TOK_REDIR_OUT;
            }
            if (list_push(&list, &cap, kind, NULL) != 0)
                goto nomem;
        } else if (c == '\'') {
            in_word = true; /* '' is an empty word */
            p++;
            while (*p != '\0' && *p != '\'') {
                PUSH_CHAR(*p);
                p++;
            }
            if (*p == '\0') {
                status = LEX_ERR_UNCLOSED_QUOTE;
                goto fail;
            }
            p++; /* closing quote */
        } else if (c == '"') {
            in_word = true;
            p++;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && (p[1] == '"' || p[1] == '\\')) {
                    p++; /* drop the backslash, keep the escaped character */
                }
                PUSH_CHAR(*p);
                p++;
            }
            if (*p == '\0') {
                status = LEX_ERR_UNCLOSED_QUOTE;
                goto fail;
            }
            p++; /* closing quote */
        } else if (c == '\\') {
            if (is_trailing_escape(p)) {
                status = LEX_ERR_TRAILING_ESCAPE;
                goto fail;
            }
            PUSH_CHAR(p[1]);
            p += 2;
        } else {
            PUSH_CHAR(c);
            p++;
        }
    }

    FLUSH_WORD();
    if (list_push(&list, &cap, TOK_EOF, NULL) != 0)
        goto nomem;

#undef FLUSH_WORD
#undef PUSH_CHAR

    *out = list;
    return LEX_OK;

nomem:
    status = LEX_ERR_NOMEM;
fail:
    free(word.data);
    tokens_free(&list);
    out->items = NULL;
    out->count = 0;
    return status;
}

void tokens_free(TokenList *list)
{
    if (list == NULL)
        return;
    for (size_t i = 0; i < list->count; i++)
        free(list->items[i].text);
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

const char *lexer_strerror(LexStatus status)
{
    switch (status) {
    case LEX_OK:                  return "no error";
    case LEX_ERR_UNCLOSED_QUOTE:  return "syntax error: unclosed quote";
    case LEX_ERR_TRAILING_ESCAPE: return "syntax error: trailing backslash";
    case LEX_ERR_NOMEM:           return "out of memory";
    }
    return "unknown lexer error";
}
