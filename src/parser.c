#include "parser.h"

#include <stdlib.h>
#include <string.h>

/* ---- helpers --------------------------------------------------------------- */

static char *dup_string(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p != NULL)
        memcpy(p, s, n);
    return p;
}

static void command_free(Command *c)
{
    for (size_t i = 0; i < c->argc; i++)
        free(c->argv[i]);
    free(c->argv);
    for (size_t i = 0; i < c->nredirs; i++)
        free(c->redirs[i].path);
    free(c->redirs);
    memset(c, 0, sizeof *c);
}

/* Builder state for the command currently being parsed. */
typedef struct {
    Command cmd;
    size_t argv_cap;  /* slots allocated in cmd.argv (always >= argc + 1) */
    size_t redir_cap;
} CmdBuilder;

static int builder_add_word(CmdBuilder *b, const char *word)
{
    Command *c = &b->cmd;

    if (c->argc + 2 > b->argv_cap) { /* room for the new word and the NULL */
        size_t ncap = b->argv_cap ? b->argv_cap * 2 : 4;
        char **p = realloc(c->argv, ncap * sizeof *p);
        if (p == NULL)
            return -1;
        c->argv = p;
        b->argv_cap = ncap;
    }
    char *copy = dup_string(word);
    if (copy == NULL)
        return -1;
    c->argv[c->argc++] = copy;
    c->argv[c->argc] = NULL;
    return 0;
}

static int builder_add_redir(CmdBuilder *b, RedirKind kind, const char *path)
{
    Command *c = &b->cmd;

    if (c->nredirs == b->redir_cap) {
        size_t ncap = b->redir_cap ? b->redir_cap * 2 : 2;
        Redir *p = realloc(c->redirs, ncap * sizeof *p);
        if (p == NULL)
            return -1;
        c->redirs = p;
        b->redir_cap = ncap;
    }
    char *copy = dup_string(path);
    if (copy == NULL)
        return -1;
    c->redirs[c->nredirs].kind = kind;
    c->redirs[c->nredirs].path = copy;
    c->nredirs++;
    return 0;
}

/* Move the finished command into the pipeline. On failure the builder keeps it. */
static int pipeline_push(Pipeline *pl, size_t *cap, CmdBuilder *b)
{
    if (pl->ncmds == *cap) {
        size_t ncap = *cap ? *cap * 2 : 4;
        Command *p = realloc(pl->cmds, ncap * sizeof *p);
        if (p == NULL)
            return -1;
        pl->cmds = p;
        *cap = ncap;
    }
    pl->cmds[pl->ncmds++] = b->cmd;
    memset(b, 0, sizeof *b);
    return 0;
}

/* Token kind at index i; anything past the end reads as EOF. */
static TokenKind kind_at(const TokenList *t, size_t i)
{
    return (t != NULL && t->items != NULL && i < t->count) ? t->items[i].kind : TOK_EOF;
}

static bool redir_kind_of(TokenKind k, RedirKind *out)
{
    switch (k) {
    case TOK_REDIR_IN:     *out = REDIR_IN;     return true;
    case TOK_REDIR_OUT:    *out = REDIR_OUT;    return true;
    case TOK_REDIR_APPEND: *out = REDIR_APPEND; return true;
    default:               return false;
    }
}

/* ---- parser ---------------------------------------------------------------- */

ParseStatus parser_run(const TokenList *tokens, Pipeline *out)
{
    Pipeline pl = {0};
    size_t pl_cap = 0;
    CmdBuilder cur = {0};
    ParseStatus status = PARSE_OK;

    for (size_t i = 0;; i++) {
        TokenKind kind = kind_at(tokens, i);
        RedirKind rk;

        if (kind == TOK_WORD) {
            if (builder_add_word(&cur, tokens->items[i].text) != 0)
                goto nomem;
        } else if (redir_kind_of(kind, &rk)) {
            if (kind_at(tokens, i + 1) != TOK_WORD) {
                status = PARSE_ERR_MISSING_REDIR_TARGET;
                goto fail;
            }
            i++;
            if (builder_add_redir(&cur, rk, tokens->items[i].text) != 0)
                goto nomem;
        } else if (kind == TOK_PIPE) {
            if (cur.cmd.argc == 0) {
                status = PARSE_ERR_MISSING_COMMAND;
                goto fail;
            }
            if (pipeline_push(&pl, &pl_cap, &cur) != 0)
                goto nomem;
        } else if (kind == TOK_BG) {
            if (kind_at(tokens, i + 1) != TOK_EOF) {
                status = PARSE_ERR_BG_POSITION;
                goto fail;
            }
            if (cur.cmd.argc == 0) {
                status = PARSE_ERR_MISSING_COMMAND;
                goto fail;
            }
            pl.background = true;
        } else { /* TOK_EOF */
            if (cur.cmd.argc == 0) {
                if (pl.ncmds == 0 && cur.cmd.nredirs == 0) {
                    status = PARSE_EMPTY; /* blank line */
                } else {
                    status = PARSE_ERR_MISSING_COMMAND;
                }
                goto fail;
            }
            if (pipeline_push(&pl, &pl_cap, &cur) != 0)
                goto nomem;
            break;
        }
    }

    *out = pl;
    return PARSE_OK;

nomem:
    status = PARSE_ERR_NOMEM;
fail:
    command_free(&cur.cmd);
    pipeline_free(&pl);
    memset(out, 0, sizeof *out);
    return status;
}

void pipeline_free(Pipeline *pl)
{
    if (pl == NULL)
        return;
    for (size_t i = 0; i < pl->ncmds; i++)
        command_free(&pl->cmds[i]);
    free(pl->cmds);
    memset(pl, 0, sizeof *pl);
}

const char *parser_strerror(ParseStatus status)
{
    switch (status) {
    case PARSE_OK:                       return "no error";
    case PARSE_EMPTY:                    return "empty command line";
    case PARSE_ERR_MISSING_COMMAND:      return "syntax error: missing command";
    case PARSE_ERR_MISSING_REDIR_TARGET: return "syntax error: missing redirection target";
    case PARSE_ERR_BG_POSITION:          return "syntax error: '&' must be at the end of the line";
    case PARSE_ERR_NOMEM:                return "out of memory";
    }
    return "unknown parser error";
}
