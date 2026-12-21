/*
 * Unit tests for the environment builtins (export, unset). Tagged with the REQ-* IDs they verify.
 * Variable names are prefixed MISH_UT_ so they cannot collide with the real environment.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "builtins.h"

static int passes;
static int failures;

static void report(const char *req, const char *desc, int ok)
{
    if (ok) {
        passes++;
        printf("PASS  %-12s %s\n", req, desc);
    } else {
        failures++;
        printf("FAIL  %-12s %s\n", req, desc);
    }
}

/* Run a builtin with the given words; suppress its stderr noise. */
static int run(Shell *sh, size_t argc, char **argv)
{
    Command cmd = {0};

    cmd.argv = argv;
    cmd.argc = argc;
    return builtin_run(sh, &cmd);
}
#define RUN(sh, ...) run(sh, sizeof((char *[]){__VA_ARGS__, NULL}) / sizeof(char *) - 1, (char *[]){__VA_ARGS__, NULL})

static int is_set(const char *name, const char *want)
{
    const char *v = getenv(name);

    return v != NULL && strcmp(v, want) == 0;
}

int main(void)
{
    Shell sh = {0};

    report("REQ-BI-06", "export and unset are builtins", builtin_is("export") && builtin_is("unset"));

    /* export NAME=value */
    report("REQ-BI-06", "export sets a variable", RUN(&sh, "export", "MISH_UT_A=1") == 0 && is_set("MISH_UT_A", "1"));
    report("REQ-BI-06", "export overwrites", RUN(&sh, "export", "MISH_UT_A=2") == 0 && is_set("MISH_UT_A", "2"));
    report("REQ-BI-06", "export takes several arguments",
           RUN(&sh, "export", "MISH_UT_B=x", "MISH_UT_C=y") == 0 && is_set("MISH_UT_B", "x") && is_set("MISH_UT_C", "y"));
    report("REQ-BI-06", "export keeps spaces", RUN(&sh, "export", "MISH_UT_D=hello world") == 0 && is_set("MISH_UT_D", "hello world"));
    report("REQ-BI-06", "export accepts an empty value", RUN(&sh, "export", "MISH_UT_E=") == 0 && is_set("MISH_UT_E", ""));
    report("REQ-BI-06", "only the first = splits name and value",
           RUN(&sh, "export", "MISH_UT_F=a=b") == 0 && is_set("MISH_UT_F", "a=b"));
    report("REQ-BI-06", "underscore-led names are valid", RUN(&sh, "export", "_MISH_UT_G=1") == 0 && is_set("_MISH_UT_G", "1"));

    /* export NAME without a value */
    report("REQ-BI-06", "export NAME keeps an existing value", RUN(&sh, "export", "MISH_UT_A") == 0 && is_set("MISH_UT_A", "2"));
    report("REQ-BI-06", "export NAME does not create a variable",
           RUN(&sh, "export", "MISH_UT_NEVER") == 0 && getenv("MISH_UT_NEVER") == NULL);

    /* invalid identifiers: error, but the other arguments are still processed */
    report("REQ-BI-06", "a digit-led name is rejected", RUN(&sh, "export", "1X=a") == 1 && getenv("1X") == NULL);
    report("REQ-BI-06", "a name with a dash is rejected", RUN(&sh, "export", "A-B=1") == 1 && getenv("A-B") == NULL);
    report("REQ-BI-06", "an empty name is rejected", RUN(&sh, "export", "=value") == 1);
    report("REQ-BI-06", "the valid arguments around an invalid one are applied",
           RUN(&sh, "export", "MISH_UT_H=1", "9bad=2", "MISH_UT_I=3") == 1 && is_set("MISH_UT_H", "1") && is_set("MISH_UT_I", "3"));

    /* unset */
    report("REQ-BI-06", "unset removes a variable", RUN(&sh, "unset", "MISH_UT_A") == 0 && getenv("MISH_UT_A") == NULL);
    report("REQ-BI-06", "unset takes several names",
           RUN(&sh, "unset", "MISH_UT_B", "MISH_UT_C") == 0 && getenv("MISH_UT_B") == NULL && getenv("MISH_UT_C") == NULL);
    report("REQ-BI-06", "unset of an unknown name is not an error", RUN(&sh, "unset", "MISH_UT_NOPE") == 0);
    report("REQ-BI-06", "unset without arguments is not an error", RUN(&sh, "unset") == 0);
    report("REQ-BI-06", "unset rejects NAME=value", RUN(&sh, "unset", "MISH_UT_D=x") == 1 && is_set("MISH_UT_D", "hello world"));
    report("REQ-BI-06", "unset rejects an invalid name but still handles the rest",
           RUN(&sh, "unset", "1x", "MISH_UT_D") == 1 && getenv("MISH_UT_D") == NULL);

    report("REQ-BI-06", "neither builtin ends the shell", !sh.exiting);

    printf("\nbuiltins: %d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
