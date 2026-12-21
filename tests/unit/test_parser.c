/*
 * Unit tests for the parser. Every check is tagged with the REQ-* ID it verifies.
 *
 * Pipelines are compared through a canonical string:
 *   words as [word], redirections as <{path} >{path} >>{path},
 *   commands joined by " | ", a trailing " &" for background.
 *   e.g. "cat < in | grep x > out &"  ->  "[cat] <{in} | [grep][x] >{out} &"
 */
#include <stdio.h>
#include <string.h>

#include "parser.h"

static int passes;
static int failures;

static void report(const char *req, const char *desc, int ok, const char *details)
{
    if (ok) {
        passes++;
        printf("PASS  %-12s %s\n", req, desc);
    } else {
        failures++;
        printf("FAIL  %-12s %s\n", req, desc);
        if (details != NULL && details[0] != '\0')
            printf("        %s\n", details);
    }
}

static void append(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(dst);
    snprintf(dst + n, cap - n, "%s", src);
}

static void describe(const Pipeline *pl, char *buf, size_t cap)
{
    buf[0] = '\0';
    for (size_t i = 0; i < pl->ncmds; i++) {
        const Command *c = &pl->cmds[i];
        if (i > 0)
            append(buf, cap, " | ");
        for (size_t a = 0; a < c->argc; a++) {
            append(buf, cap, "[");
            append(buf, cap, c->argv[a]);
            append(buf, cap, "]");
        }
        for (size_t r = 0; r < c->nredirs; r++) {
            const char *op = c->redirs[r].kind == REDIR_IN    ? "<"
                             : c->redirs[r].kind == REDIR_OUT ? ">"
                                                              : ">>";
            append(buf, cap, c->argc > 0 || r > 0 ? " " : "");
            append(buf, cap, op);
            append(buf, cap, "{");
            append(buf, cap, c->redirs[r].path);
            append(buf, cap, "}");
        }
    }
    if (pl->background)
        append(buf, cap, " &");
}

/* Lex + parse `line`; the token list is freed before the pipeline is used (ownership check). */
static ParseStatus parse_line(const char *line, Pipeline *pl)
{
    TokenList toks = {0};
    memset(pl, 0, sizeof *pl);
    if (lexer_run(line, &toks) != LEX_OK)
        return PARSE_ERR_NOMEM; /* the tests below only feed lexable lines */
    ParseStatus st = parser_run(&toks, pl);
    tokens_free(&toks);
    return st;
}

static void expect_pipeline(const char *req, const char *desc, const char *line,
                            const char *want, size_t want_ncmds, bool want_bg)
{
    Pipeline pl;
    char got[512];
    char details[700] = "";
    ParseStatus st = parse_line(line, &pl);
    int ok = 1;

    got[0] = '\0';
    if (st != PARSE_OK) {
        snprintf(details, sizeof details, "parser_run failed: %s", parser_strerror(st));
        ok = 0;
    } else {
        describe(&pl, got, sizeof got);
        if (strcmp(got, want) != 0 || pl.ncmds != want_ncmds || pl.background != want_bg) {
            snprintf(details, sizeof details, "want [%s] ncmds=%zu bg=%d, got [%s] ncmds=%zu bg=%d",
                     want, want_ncmds, want_bg, got, pl.ncmds, pl.background);
            ok = 0;
        }
        /* argv must be NULL-terminated and consistent with argc. */
        for (size_t i = 0; ok && i < pl.ncmds; i++) {
            if (pl.cmds[i].argv == NULL || pl.cmds[i].argv[pl.cmds[i].argc] != NULL) {
                snprintf(details, sizeof details, "command %zu: argv is not NULL-terminated", i);
                ok = 0;
            }
        }
    }
    report(req, desc, ok, details);
    pipeline_free(&pl);
}

static void expect_status(const char *req, const char *desc, const char *line, ParseStatus want)
{
    Pipeline pl;
    char details[128] = "";
    ParseStatus st = parse_line(line, &pl);
    int ok = st == want && pl.cmds == NULL && pl.ncmds == 0 && !pl.background;

    if (!ok)
        snprintf(details, sizeof details, "status %d (want %d), cmds=%p ncmds=%zu",
                 (int)st, (int)want, (void *)pl.cmds, pl.ncmds);
    report(req, desc, ok, details);
    pipeline_free(&pl); /* must be safe after any failure */
}

int main(void)
{
    /* REQ-PARSE-03: Pipeline / Command / Redir structure. */
    expect_pipeline("REQ-PARSE-03", "single word", "ls", "[ls]", 1, false);
    expect_pipeline("REQ-PARSE-03", "words become argv", "ls -l /tmp", "[ls][-l][/tmp]", 1, false);
    expect_pipeline("REQ-PARSE-03", "three-stage pipeline", "a | b | c", "[a] | [b] | [c]", 3, false);
    expect_pipeline("REQ-PARSE-03", "input and output redirections",
                    "cat < in > out", "[cat] <{in} >{out}", 1, false);
    expect_pipeline("REQ-PARSE-03", "append redirection", "cat >> log", "[cat] >>{log}", 1, false);
    expect_pipeline("REQ-PARSE-03", "redirections keep source order",
                    "cmd > a > b", "[cmd] >{a} >{b}", 1, false);
    expect_pipeline("REQ-PARSE-03", "redirection before the words",
                    "> out echo hi", "[echo][hi] >{out}", 1, false);
    expect_pipeline("REQ-PARSE-03", "redirection between words",
                    "echo > f hi", "[echo][hi] >{f}", 1, false);
    expect_pipeline("REQ-PARSE-03", "redirections attach to their own command",
                    "cat < in | grep x > out", "[cat] <{in} | [grep][x] >{out}", 2, false);
    expect_pipeline("REQ-PARSE-03", "background flag on the whole pipeline",
                    "ls | wc &", "[ls] | [wc] &", 2, true);
    expect_pipeline("REQ-PARSE-03", "background single command", "sleep 1 &", "[sleep][1] &", 1, true);
    expect_pipeline("REQ-PARSE-03", "quoted operator is an ordinary word",
                    "echo \"|\" '>'", "[echo][|][>]", 1, false);
    expect_pipeline("REQ-PARSE-03", "empty string argument is kept",
                    "echo \"\" x", "[echo][][x]", 1, false);
    expect_pipeline("REQ-PARSE-03", "16-stage pipeline",
                    "a|b|c|d|e|f|g|h|i|j|k|l|m|n|o|p",
                    "[a] | [b] | [c] | [d] | [e] | [f] | [g] | [h] | [i] | [j] | [k] | [l] | [m] | [n] | [o] | [p]",
                    16, false);

    /* REQ-PARSE-04: a blank line is not an error. */
    expect_status("REQ-PARSE-04", "empty line parses to an empty pipeline", "", PARSE_EMPTY);
    expect_status("REQ-PARSE-04", "whitespace-only line", "  \t ", PARSE_EMPTY);

    /* REQ-PARSE-01: syntax errors, each with a specific status and nothing left to free. */
    expect_status("REQ-PARSE-01", "leading pipe", "| ls", PARSE_ERR_MISSING_COMMAND);
    expect_status("REQ-PARSE-01", "trailing pipe", "ls |", PARSE_ERR_MISSING_COMMAND);
    expect_status("REQ-PARSE-01", "empty stage between pipes", "ls | | wc", PARSE_ERR_MISSING_COMMAND);
    expect_status("REQ-PARSE-01", "trailing pipe after a redirection", "ls > f |", PARSE_ERR_MISSING_COMMAND);
    expect_status("REQ-PARSE-01", "redirection without a target", "ls >", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "input redirection without a target", "cat <", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "append without a target", "ls >>", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "redirection followed by redirection", "ls > > f", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "redirection followed by pipe", "ls < | x", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "redirection followed by background", "cat < &", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "error in a later stage frees earlier ones", "a | b | c >", PARSE_ERR_MISSING_REDIR_TARGET);
    expect_status("REQ-PARSE-01", "leading ampersand", "& ls", PARSE_ERR_BG_POSITION);

    /* REQ-PARSE-02: '&' only at the very end. */
    expect_status("REQ-PARSE-02", "ampersand in the middle", "ls & ls", PARSE_ERR_BG_POSITION);
    expect_status("REQ-PARSE-02", "double ampersand", "ls &&", PARSE_ERR_BG_POSITION);
    expect_status("REQ-PARSE-02", "ampersand before a pipe", "ls & | wc", PARSE_ERR_BG_POSITION);
    expect_status("REQ-PARSE-02", "lone ampersand", "&", PARSE_ERR_MISSING_COMMAND);
    expect_status("REQ-PARSE-02", "pipe then ampersand", "ls | &", PARSE_ERR_MISSING_COMMAND);

    /* REQ-PARSE-04: every command needs a word. */
    expect_status("REQ-PARSE-04", "redirection-only command", "> f", PARSE_ERR_MISSING_COMMAND);
    expect_status("REQ-PARSE-04", "redirection-only stage in a pipeline", "ls | > f", PARSE_ERR_MISSING_COMMAND);

    /* NFR-MEM-02: pipeline_free is safe in every state. */
    {
        Pipeline pl;
        memset(&pl, 0, sizeof pl);
        pipeline_free(&pl);
        pipeline_free(NULL);
        report("NFR-MEM-02", "pipeline_free on a zeroed pipeline and on NULL", 1, "");

        parse_line("a | b > f &", &pl);
        pipeline_free(&pl);
        pipeline_free(&pl); /* second free must be a no-op */
        report("NFR-MEM-02", "double pipeline_free is a no-op",
               pl.cmds == NULL && pl.ncmds == 0 && !pl.background, "");
    }
    {
        int ok = 1;
        for (ParseStatus s = PARSE_OK; s <= PARSE_ERR_NOMEM; s++)
            ok = ok && parser_strerror(s)[0] != '\0';
        report("REQ-PARSE-01", "every status has a non-empty message", ok, "");
    }

    printf("\nparser: %d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
