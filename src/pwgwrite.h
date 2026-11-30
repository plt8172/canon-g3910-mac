/*
 * pwgwrite.h - minimal PWG Raster (PWG 5102.4) writer
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * libcups can write PWG Raster too, but it fills a few header fields
 * differently from Canon's own tocnpwg.  This writer reproduces the header
 * Canon sends to G3010-series printers, field for field, and uses the
 * standard PWG run-length encoding for the pixel data.
 */
#ifndef PWGWRITE_H
#define PWGWRITE_H

#include <stdio.h>
#include <cups/raster.h>

typedef struct {
    FILE          *fp;
    unsigned       width;          /* pixels per line */
    unsigned       height;         /* lines */
    unsigned       bpp;            /* bytes per pixel (3 for sRGB 8) */
    unsigned       bytes_per_line;
    unsigned       lines_written;
    unsigned char *prev;           /* previous line, for line repeats */
    unsigned       repeat;         /* extra copies of prev pending */
    int            have_prev;
    unsigned char *enc;            /* scratch buffer for one encoded line */
} pwg_writer_t;

/* Writes the "RaS2" sync word and the 1796-byte page header.  The caller's
 * header supplies the descriptive fields; geometry comes from width/height.
 * Output is always 8-bit chunked sRGB (cupsColorSpace 19, 3 colours). */
int  pwg_begin_page(pwg_writer_t *w, FILE *fp, const cups_page_header2_t *src,
                    unsigned width, unsigned height);
int  pwg_write_line(pwg_writer_t *w, const unsigned char *line);
int  pwg_end_page(pwg_writer_t *w);

#endif /* PWGWRITE_H */
