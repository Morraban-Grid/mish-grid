#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "exec.h"
#include "lexer.h"
#include "parser.h"
#include "shell.h"

#define PROMPT "mish> "

static void usage(void)
{
    fprintf(stderr, "usage: mish [-c command]\n");
}

/*
 * One REPL iteration: lex, parse, execute. Everything allocated here is
 * released before returning, on every path (NFR-MEM-02).
 */
static void run_line(Shell *sh, const char *line)
{
    TokenList tokens = {0};
    Pipeline pl = {0};

    LexStatus ls = lexer_run(line, &tokens);
    if (ls != LEX_OK) {
        fprintf(stderr, "mish: %s\n", lexer_strerror(ls));
        sh->last_status = ls == LEX_ERR_NOMEM ? 1 : 2;
        return;
    }

    ParseStatus ps = parser_run(&tokens, &pl);
    tokens_free(&tokens); /* the pipeline owns copies of everything it needs */
    if (ps == PARSE_EMPTY)
        return; /* blank line: $? is left untouched */
    if (ps != PARSE_OK) {
        fprintf(stderr, "mish: %s\n", parser_strerror(ps));
        sh->last_status = ps == PARSE_ERR_NOMEM ? 1 : 2;
        return;
    }

    exec_pipeline(sh, &pl);
    pipeline_free(&pl);
}

/* Read-eval loop over stdin: interactive (REQ-MODE-01) or script (REQ-MODE-02). */
static void repl(Shell *sh)
{
    bool interactive = isatty(STDIN_FILENO);
    char *line = NULL;
    size_t cap = 0;

    while (!sh->exiting) {
        if (interactive) {
            fputs(PROMPT, stderr); /* stderr, so stdout redirections never capture it */
            fflush(stderr);
        }
        if (getline(&line, &cap, stdin) < 0) {
            if (interactive)
                fputc('\n', stderr); /* leave the cursor on a fresh line after Ctrl+D */
            break;                   /* EOF (REQ-MODE-04) */
        }
        run_line(sh, line);
    }
    free(line);
}

int main(int argc, char **argv)
{
    Shell sh = {0};

    if (argc == 3 && strcmp(argv[1], "-c") == 0) {
        run_line(&sh, argv[2]); /* REQ-MODE-03 */
    } else if (argc == 1) {
        repl(&sh);
    } else {
        usage();
        return 2;
    }
    fflush(stdout);
    return sh.last_status;
}
