/*
 * ivec.h - Canon IVEC command blocks for the PIXMA G3910 / G3010 series
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The printer accepts a stream of plain XML "command" documents with raw
 * PWG Raster pages spliced in between.  There is no binary framing at all:
 * one document ends with "</cmd>" and the next starts with "<?xml".
 *
 *   StartJob -> SetJobConfiguration -> SetConfiguration
 *     (VendorCmd nextpage=ON|OFF -> SendData datasize=N -> N bytes PWG) * pages
 *   EndJob
 *
 * The element sets and their order follow Canon's cnijfilter2 (IJ Printer
 * Driver for Linux) for the G3010 series, whose PPD capability block lists
 * host_environment and datetime, and whose SetConfiguration carries
 * papersize, papertype, borderlessprint, printcolormode and duplexprint.
 */
#ifndef IVEC_H
#define IVEC_H

#include <stdio.h>
#include <stddef.h>

/* Canon's driver always uses this job id for IVEC printers (CN_START_JOBID2). */
#define IVEC_JOB_ID "00000002"

typedef struct {
    const char *papersize;     /* e.g. "iso_a4_210x297mm" */
    const char *papertype;     /* e.g. "stationery" */
    int         borderless;    /* 0/1 */
    int         monochrome;    /* 0 = color, 1 = monochrome */
    int         duplex;        /* the G3910 has no duplexer; always 0 */
} ivec_print_settings_t;

/* Print path */
int ivec_start_job(FILE *out, const char *service, const char *uuid,
                   int forcepmdetection);
int ivec_set_job_configuration_print(FILE *out);
int ivec_set_configuration(FILE *out, const ivec_print_settings_t *s);
int ivec_set_page_configuration(FILE *out, int more_pages);
int ivec_send_data_pwg(FILE *out, long size);
int ivec_end_job(FILE *out, const char *service);

/* Maintenance path */
int ivec_set_job_configuration_maintenance(FILE *out);
int ivec_cleaning(FILE *out, const char *type, const char *inkgroup);
int ivec_test_print(FILE *out, const char *type);

/* Helpers */
void ivec_datetime(char *buf, size_t len);
/* Extract the bare UUID from CUPS' job-uuid=urn:uuid:... option.  Returns
 * a pointer into a static buffer; never NULL (empty string if absent). */
const char *ivec_uuid_from_options(const char *options_string);

#endif /* IVEC_H */
