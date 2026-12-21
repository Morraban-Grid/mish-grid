/*
 * Unit tests for the lexer. Every check is tagged with the REQ-* ID it verifies.
 *
 * Expected-token notation used by expect_tokens():
 *   "W:text"  a TOK_WORD whose text is "text"
 *   "|" "<" ">" ">>" "&"   the operator tokens
 * A trailing TOK_EOF is implied and always verified.
 */
#include <stdio.h>
#include <string.h>

#include "lexer.h"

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

static const char *kind_name(TokenKind k)
{
    switch (k) {
    case TOK_WORD:         return "WORD";
    case TOK_PIPE:         return "|";
    case TOK_REDIR_IN:     return "<";
    case TOK_REDIR_OUT:    return ">";
    case TOK_REDIR_APPEND: return ">>";
    case TOK_BG:           return "&";
    case TOK_EOF:          return "EOF";
    }
    return "?";
}

static int token_matches(const Token *t, const char *exp)
{
    if (strncmp(exp, "W:", 2) == 0)
        return t->kind == TOK_WORD && t->text != NULL && strcmp(t->text, exp + 2) == 0;
    if (t->kind == TOK_WORD || t->text != NULL)
        return 0;
    return strcmp(kind_name(t->kind), exp) == 0;
}

static void expect_tokens(const char *req, const char *desc, const char *line,
                          const char *const *exp, size_t nexp)
{
    TokenList list = {0};
    char details[256] = "";
    int ok = 1;

    LexStatus st = lexer_run(line, &list);
    if (st != LEX_OK) {
        snprintf(details, sizeof details, "lexer_run failed: %s", lexer_strerror(st));
        ok = 0;
    } else if (list.count != nexp + 1) {
        snprintf(details, sizeof details, "expected %zu tokens (+EOF), got %zu", nexp, list.count);
        ok = 0;
    } else {
        for (size_t i = 0; i < nexp && ok; i++) {
            if (!token_matches(&list.items[i], exp[i])) {
                snprintf(details, sizeof details, "token %zu: expected [%s], got kind %s [%s]",
                         i, exp[i], kind_name(list.items[i].kind),
                         list.items[i].text != NULL ? list.items[i].text : "");
                ok = 0;
            }
        }
        if (ok && list.items[nexp].kind != TOK_EOF) {
            snprintf(details, sizeof details, "last token is not EOF");
            ok = 0;
        }
    }
    report(req, desc, ok, details);
    tokens_free(&list);
}

#define EXPECT_TOKENS(req, desc, line, ...)                                        \
    do {                                                                           \
        const char *const exp_[] = {__VA_ARGS__};                                  \
        expect_tokens(req, desc, line, exp_, sizeof exp_ / sizeof exp_[0]);        \
    } while (0)

#define EXPECT_NO_TOKENS(req, desc, line)                                          \
    expect_tokens(req, desc, line, NULL, 0)

static void expect_error(const char *req, const char *desc, const char *line, LexStatus want)
{
    TokenList list = {0};
    char details[128] = "";
    LexStatus st = lexer_run(line, &list);
    int ok = (st == want) && list.items == NULL && list.count == 0;

    if (!ok)
        snprintf(details, sizeof details, "status %d (want %d), items=%p count=%zu",
                 (int)st, (int)want, (void *)list.items, list.count);
    report(req, desc, ok, details);
    tokens_free(&list); /* must be safe even after a failure */
}

int main(void)
{
    /* REQ-LEX-01: operators are split even without surrounding spaces. */
    EXPECT_TOKENS("REQ-LEX-01", "glued pipe and redirect",
                  "ls|grep foo>out.txt",
                  "W:ls", "|", "W:grep", "W:foo", ">", "W:out.txt");
    EXPECT_TOKENS("REQ-LEX-01", "all operators glued",
                  "cat<in>>out&",
                  "W:cat", "<", "W:in", ">>", "W:out", "&");
    EXPECT_TOKENS("REQ-LEX-01", "spaced operators give the same tokens",
                  "a | b < c > d >> e &",
                  "W:a", "|", "W:b", "<", "W:c", ">", "W:d", ">>", "W:e", "&");
    EXPECT_TOKENS("REQ-LEX-01", ">>> lexes as >> then >",
                  "a>>>b",
                  "W:a", ">>", ">", "W:b");
    EXPECT_TOKENS("REQ-LEX-01", "tabs and newline are whitespace",
                  "echo\thi\n",
                  "W:echo", "W:hi");

    /* REQ-LEX-02: unclosed quote is an error and yields no tokens. */
    expect_error("REQ-LEX-02", "unclosed double quote", "echo \"abc", LEX_ERR_UNCLOSED_QUOTE);
    expect_error("REQ-LEX-02", "unclosed single quote", "echo 'abc", LEX_ERR_UNCLOSED_QUOTE);
    expect_error("REQ-LEX-02", "quote opened after a valid prefix", "ls | grep \"x", LEX_ERR_UNCLOSED_QUOTE);
    expect_error("REQ-LEX-02", "escaped closing quote leaves the quote open", "echo \"a\\\"", LEX_ERR_UNCLOSED_QUOTE);
    report("REQ-LEX-02", "error messages are never empty",
           lexer_strerror(LEX_ERR_UNCLOSED_QUOTE)[0] != '\0'
               && lexer_strerror(LEX_ERR_TRAILING_ESCAPE)[0] != '\0'
               && lexer_strerror(LEX_ERR_NOMEM)[0] != '\0',
           "");

    /* REQ-LEX-03: single quotes are fully literal. */
    EXPECT_TOKENS("REQ-LEX-03", "operators, spaces, double quotes and backslash stay literal",
                  "echo 'a  | > \"b\" \\n'",
                  "W:echo", "W:a  | > \"b\" \\n");

    /* REQ-LEX-04: double quotes keep spaces/operators; \" and \\ are escapes. */
    EXPECT_TOKENS("REQ-LEX-04", "spaces and operators preserved",
                  "echo \"a  b | c > d\"",
                  "W:echo", "W:a  b | c > d");
    EXPECT_TOKENS("REQ-LEX-04", "escaped quote and backslash",
                  "echo \"say \\\"hi\\\" \\\\ x\"",
                  "W:echo", "W:say \"hi\" \\ x");
    EXPECT_TOKENS("REQ-LEX-04", "other backslashes are kept literally",
                  "echo \"a\\nb\"",
                  "W:echo", "W:a\\nb");

    /* REQ-LEX-05: backslash outside quotes escapes the next character. */
    EXPECT_TOKENS("REQ-LEX-05", "escaped space joins words",
                  "echo a\\ b",
                  "W:echo", "W:a b");
    EXPECT_TOKENS("REQ-LEX-05", "escaped operators become words",
                  "echo \\| \\> \\& \\<",
                  "W:echo", "W:|", "W:>", "W:&", "W:<");
    EXPECT_TOKENS("REQ-LEX-05", "escaped quotes and backslash",
                  "echo \\' \\\" \\\\",
                  "W:echo", "W:'", "W:\"", "W:\\");

    /* REQ-LEX-06: empty / whitespace-only lines produce only EOF. */
    EXPECT_NO_TOKENS("REQ-LEX-06", "empty line", "");
    EXPECT_NO_TOKENS("REQ-LEX-06", "spaces only", "     ");
    EXPECT_NO_TOKENS("REQ-LEX-06", "tabs and newline only", "\t \n");

    /* REQ-LEX-07: trailing backslash is a syntax error. */
    expect_error("REQ-LEX-07", "line ends with a backslash", "echo \\", LEX_ERR_TRAILING_ESCAPE);
    expect_error("REQ-LEX-07", "lone backslash", "\\", LEX_ERR_TRAILING_ESCAPE);
    expect_error("REQ-LEX-07", "backslash before the newline left by getline", "echo \\\n", LEX_ERR_TRAILING_ESCAPE);
    EXPECT_TOKENS("REQ-LEX-07", "escaped backslash at the end is fine",
                  "echo \\\\",
                  "W:echo", "W:\\");

    /* REQ-LEX-08: adjacent segments concatenate; "" is an empty word. */
    EXPECT_TOKENS("REQ-LEX-08", "unquoted + quoted + unquoted",
                  "a\"b c\"d",
                  "W:ab cd");
    EXPECT_TOKENS("REQ-LEX-08", "single then double then bare",
                  "'a'\"b\"c",
                  "W:abc");
    EXPECT_TOKENS("REQ-LEX-08", "empty double quotes yield an empty word",
                  "echo \"\"",
                  "W:echo", "W:");
    EXPECT_TOKENS("REQ-LEX-08", "empty single quotes yield an empty word",
                  "echo ''",
                  "W:echo", "W:");
    EXPECT_TOKENS("REQ-LEX-08", "quoted operator is a word and splits nothing",
                  "echo \"|\"x",
                  "W:echo", "W:|x");

    printf("\nlexer: %d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
