#ifndef MISH_LEXER_H
#define MISH_LEXER_H

#include <stddef.h>

typedef enum {
    TOK_WORD,
    TOK_PIPE,
    TOK_REDIR_IN,
    TOK_REDIR_OUT,
    TOK_REDIR_APPEND,
    TOK_BG,
    TOK_EOF
} TokenKind;

typedef struct {
    TokenKind kind;
    char *text; /* heap-allocated, TOK_WORD only; NULL for every other kind */
} Token;

/* A token list always ends with exactly one TOK_EOF token on success. */
typedef struct {
    Token *items;
    size_t count;
} TokenList;

typedef enum {
    LEX_OK = 0,
    LEX_ERR_UNCLOSED_QUOTE,    /* REQ-LEX-02 */
    LEX_ERR_TRAILING_ESCAPE,   /* REQ-LEX-07 */
    LEX_ERR_NOMEM
} LexStatus;

/*
 * Split `line` into tokens.
 *
 * On LEX_OK, `out` owns its memory and must be released with tokens_free().
 * On any error, `out` is left empty (items == NULL, count == 0) and nothing
 * needs to be freed; calling tokens_free() on it is still safe.
 */
LexStatus lexer_run(const char *line, TokenList *out);

/* Release every token and reset the list. Safe on an empty/zeroed list. */
void tokens_free(TokenList *list);

/* Human-readable message for a LexStatus (never NULL). */
const char *lexer_strerror(LexStatus status);

#endif /* MISH_LEXER_H */
