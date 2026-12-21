#ifndef MISH_PARSER_H
#define MISH_PARSER_H

#include <stdbool.h>
#include <stddef.h>

#include "lexer.h"

typedef enum { REDIR_IN, REDIR_OUT, REDIR_APPEND } RedirKind;

typedef struct {
    RedirKind kind;
    char *path; /* owned */
} Redir;

typedef struct {
    char **argv;    /* NULL-terminated for execvp; every string is owned */
    size_t argc;    /* number of words, not counting the terminating NULL */
    Redir *redirs;  /* in source order (applied left to right) */
    size_t nredirs;
} Command;

typedef struct {
    Command *cmds;
    size_t ncmds;
    bool background;
} Pipeline;

typedef enum {
    PARSE_OK = 0,
    PARSE_EMPTY,                    /* blank line: not an error, nothing to run */
    PARSE_ERR_MISSING_COMMAND,      /* "| ls", "ls |", "> f"          (REQ-PARSE-01/04) */
    PARSE_ERR_MISSING_REDIR_TARGET, /* "ls >", "ls > > f", "ls < | x" (REQ-PARSE-01)    */
    PARSE_ERR_BG_POSITION,          /* "& ls", "ls & ls"              (REQ-PARSE-02)    */
    PARSE_ERR_NOMEM
} ParseStatus;

/*
 * Build a Pipeline from the tokens produced by lexer_run().
 *
 * The Pipeline copies every string it needs, so it stays valid after the
 * TokenList is freed. On PARSE_OK it must be released with pipeline_free().
 * On PARSE_EMPTY and on every error `out` is left zeroed (ncmds == 0,
 * cmds == NULL); calling pipeline_free() on it is still safe.
 */
ParseStatus parser_run(const TokenList *tokens, Pipeline *out);

/* Release all memory owned by the pipeline and zero it. Safe on NULL and on a zeroed pipeline. */
void pipeline_free(Pipeline *pl);

/* Human-readable message for a ParseStatus (never NULL). */
const char *parser_strerror(ParseStatus status);

#endif /* MISH_PARSER_H */
