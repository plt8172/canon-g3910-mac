/*
 * cmdtocanonijg3910 - CUPS command filter (printer maintenance) for the
 *                     Canon PIXMA G3910 / G3010 series
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * CUPS runs this for application/vnd.cups-command jobs - e.g. "Clean Print
 * Heads" and "Print Test Page" under System Settings > Printers > Options &
 * Supplies > Utility, or `lp -o raw` of a #CUPS-COMMAND file.  Each command
 * becomes one IVEC maintenance job:
 *
 *   StartJob / SetJobConfiguration / Cleaning | TestPrint / EndJob
 *
 * Supported operations are those the G3010 maintenance capability lists:
 * Cleaning type regular|deep with inkgroup all|group1|group2, and
 * TestPrint type nozzle_check.
 */
#include "ivec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *name;
    int         cleaning;   /* 1 = Cleaning, 0 = TestPrint */
    const char *type;
    const char *inkgroup;
    const char *label;
} command_t;

static const command_t COMMANDS[] = {
    /* standard CUPS spellings, used by the macOS printer utility */
    { "Clean",                   1, "regular",      "all",    "Cleaning (all colours)" },
    { "Clean all",               1, "regular",      "all",    "Cleaning (all colours)" },
    { "PrintSelfTestPage",       0, "nozzle_check", NULL,     "Nozzle check pattern" },
    /* Canon-specific extras */
    { "com.canon.clean-black",   1, "regular",      "group1", "Cleaning (black)" },
    { "com.canon.clean-color",   1, "regular",      "group2", "Cleaning (colour)" },
    { "com.canon.deepclean",     1, "deep",         "all",    "Deep cleaning (all colours)" },
    { "com.canon.deepclean-black", 1, "deep",       "group1", "Deep cleaning (black)" },
    { NULL, 0, NULL, NULL, NULL }
};

static const command_t *
resolve(const char *cmd)
{
    int i;

    for (i = 0; COMMANDS[i].name; i ++)
        if (!strcasecmp(cmd, COMMANDS[i].name))
            return &COMMANDS[i];
    return NULL;
}

static int
send_one(FILE *out, const command_t *c, const char *uuid)
{
    if (ivec_start_job(out, "maintenance", uuid, 0) < 0 ||
        ivec_set_job_configuration_maintenance(out) < 0)
        return -1;
    if (c->cleaning ? ivec_cleaning(out, c->type, c->inkgroup) < 0
                    : ivec_test_print(out, c->type) < 0)
        return -1;
    if (ivec_end_job(out, "maintenance") < 0 || fflush(out))
        return -1;
    return 0;
}

int
main(int argc, char *argv[])
{
    FILE            *in = stdin;
    char             line[1024];
    const command_t *todo[16];
    int              n = 0, bad = 0, i;
    const char      *uuid;

    if (argc < 6 || argc > 7) {
        fprintf(stderr, "Usage: %s job-id user title copies options [file]\n",
                argv[0]);
        return 1;
    }
    uuid = ivec_uuid_from_options(argv[5]);

    if (argc == 7 && !(in = fopen(argv[6], "r"))) {
        fprintf(stderr, "ERROR: Unable to open %s: %s\n", argv[6], strerror(errno));
        return 1;
    }

    /* Resolve the whole file first: cleaning uses ink and cannot be undone,
     * so a typo on line 2 must not leave line 1 half-executed. */
    while (fgets(line, sizeof(line), in)) {
        char *p = line, *e;

        while (*p == ' ' || *p == '\t') p ++;
        e = p + strlen(p);
        while (e > p && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' ||
                         e[-1] == '\t'))
            *--e = '\0';
        if (!*p || *p == '#')
            continue;
        if (n >= (int)(sizeof(todo) / sizeof(todo[0]))) {
            fputs("ERROR: Too many commands in one job\n", stderr);
            bad ++;
            break;
        }
        if (!(todo[n] = resolve(p))) {
            fprintf(stderr, "ERROR: Unsupported command \"%s\"\n", p);
            bad ++;
            continue;
        }
        n ++;
    }
    if (in != stdin)
        fclose(in);

    if (bad)
        return 1;
    if (!n) {
        fputs("ERROR: No commands in job\n", stderr);
        return 1;
    }

    for (i = 0; i < n; i ++) {
        fprintf(stderr, "INFO: %s\n", todo[i]->label);
        if (send_one(stdout, todo[i], uuid) < 0) {
            fprintf(stderr, "ERROR: Unable to send command: %s\n", strerror(errno));
            return 1;
        }
    }
    return 0;
}
