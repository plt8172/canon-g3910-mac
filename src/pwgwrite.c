/*
 * pwgwrite.c - minimal PWG Raster (PWG 5102.4) writer
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "pwgwrite.h"

#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>

_Static_assert(sizeof(cups_page_header2_t) == 1796,
               "unexpected cups_page_header2_t layout");

static void
copy_str(char *dst, const char *src, size_t len)
{
    /* strncpy semantics on purpose: fixed-width, NUL padded field. */
    strncpy(dst, src, len);
    dst[len - 1] = '\0';
}

int
pwg_begin_page(pwg_writer_t *w, FILE *fp, const cups_page_header2_t *h,
               unsigned width, unsigned height)
{
    cups_page_header2_t fh;
    static const char   sync[4] = { 'R', 'a', 'S', '2' };

    memset(w, 0, sizeof(*w));
    w->fp             = fp;
    w->width          = width;
    w->height         = height;
    w->bpp            = 3;
    w->bytes_per_line = width * 3;

    if (!(w->prev = malloc(w->bytes_per_line)) ||
        /* worst case: 1 count byte per pixel plus the pixel itself */
        !(w->enc = malloc((size_t)w->bytes_per_line + width + 16)))
        return -1;

    /* Field selection mirrors Canon tocnpwg's pwgRasterWriteHeaderByColorMode
     * for a colour (3-channel) page: everything else stays zero. */
    memset(&fh, 0, sizeof(fh));
    copy_str(fh.MediaClass, "PwgRaster", sizeof(fh.MediaClass));
    copy_str(fh.MediaColor, h->MediaColor, sizeof(fh.MediaColor));
    copy_str(fh.MediaType, h->MediaType, sizeof(fh.MediaType));
    copy_str(fh.OutputType, h->OutputType, sizeof(fh.OutputType));
    copy_str(fh.cupsRenderingIntent, h->cupsRenderingIntent,
             sizeof(fh.cupsRenderingIntent));
    copy_str(fh.cupsPageSizeName, h->cupsPageSizeName,
             sizeof(fh.cupsPageSizeName));

    fh.CutMedia              = htonl(h->CutMedia);
    fh.Duplex                = htonl(h->Duplex);
    fh.HWResolution[0]       = htonl(h->HWResolution[0]);
    fh.HWResolution[1]       = htonl(h->HWResolution[1]);
    fh.ImagingBoundingBox[0] = htonl(h->ImagingBoundingBox[0]);
    fh.ImagingBoundingBox[1] = htonl(h->ImagingBoundingBox[1]);
    fh.ImagingBoundingBox[2] = htonl(h->ImagingBoundingBox[2]);
    fh.ImagingBoundingBox[3] = htonl(h->ImagingBoundingBox[3]);
    fh.InsertSheet           = htonl(h->InsertSheet);
    fh.Jog                   = htonl(h->Jog);
    fh.LeadingEdge           = htonl(h->LeadingEdge);
    fh.ManualFeed            = htonl(h->ManualFeed);
    fh.MediaPosition         = htonl(h->MediaPosition);
    fh.MediaWeight           = htonl(h->MediaWeight);
    fh.NumCopies             = htonl(h->NumCopies);
    fh.Orientation           = htonl(h->Orientation);
    fh.PageSize[0]           = htonl(h->PageSize[0]);
    fh.PageSize[1]           = htonl(h->PageSize[1]);
    fh.Tumble                = htonl(h->Tumble);
    fh.cupsWidth             = htonl(width);
    fh.cupsHeight            = htonl(height);
    fh.cupsBitsPerColor      = htonl(8);
    fh.cupsBitsPerPixel      = htonl(24);
    fh.cupsBytesPerLine      = htonl(w->bytes_per_line);
    fh.cupsColorOrder        = htonl(CUPS_ORDER_CHUNKED);
    fh.cupsColorSpace        = htonl(CUPS_CSPACE_SRGB);   /* 19 */
    fh.cupsNumColors         = htonl(3);
    fh.cupsInteger[0]        = htonl(1);                  /* TotalPageCount */
    fh.cupsInteger[1]        = htonl(h->cupsInteger[1]);  /* CrossFeedTransform */
    fh.cupsInteger[2]        = htonl(h->cupsInteger[2]);  /* FeedTransform */
    /* ImageBox: Canon multiplies the imaging bbox (points) by the resolution
     * without dividing by 72.  The printer evidently ignores these fields;
     * they are reproduced so the header matches what the firmware already
     * accepts from Canon's driver. */
    fh.cupsInteger[3] = htonl((unsigned)(h->cupsImagingBBox[0] * h->HWResolution[0]));
    fh.cupsInteger[4] = htonl((unsigned)(h->cupsImagingBBox[1] * h->HWResolution[1]));
    fh.cupsInteger[5] = htonl((unsigned)(h->cupsImagingBBox[2] * h->HWResolution[0]));
    fh.cupsInteger[6] = htonl((unsigned)(h->cupsImagingBBox[3] * h->HWResolution[1]));
    fh.cupsInteger[7] = htonl(0xffffff);                  /* AlternatePrimary */

    if (fwrite(sync, 1, 4, fp) != 4 || fwrite(&fh, 1, sizeof(fh), fp) != sizeof(fh))
        return -1;
    return 0;
}

/* Encodes one line (without the line-repeat byte) into w->enc. */
static size_t
encode_line(pwg_writer_t *w, const unsigned char *line)
{
    const unsigned       bpp  = w->bpp;
    const unsigned char *p    = line;
    const unsigned char *end  = line + w->bytes_per_line;
    const unsigned char *last = end - bpp;      /* start of the final pixel */
    unsigned char       *o    = w->enc;

    while (p < end) {
        if (p == last) {
            /* single trailing pixel: a run of one */
            *o ++ = 0;
            memcpy(o, p, bpp); o += bpp;
            p += bpp;
        } else if (!memcmp(p, p + bpp, bpp)) {
            /* run of identical pixels, 2..128 */
            unsigned count = 2;
            const unsigned char *q = p + bpp;

            while (q < last && count < 128 && !memcmp(q, q + bpp, bpp)) {
                q += bpp;
                count ++;
            }
            *o ++ = (unsigned char)(count - 1);
            memcpy(o, p, bpp); o += bpp;
            p += (size_t)count * bpp;
        } else {
            /* literal pixels, 1..128, stopping before the next run */
            unsigned count = 1;
            const unsigned char *q = p + bpp;

            while (count < 128 && q < end &&
                   (q == last || memcmp(q, q + bpp, bpp))) {
                q += bpp;
                count ++;
            }
            if (count == 1) {
                *o ++ = 0;                            /* run of one */
            } else {
                *o ++ = (unsigned char)(257 - count); /* 129..255 */
            }
            memcpy(o, p, (size_t)count * bpp);
            o += (size_t)count * bpp;
            p += (size_t)count * bpp;
        }
    }
    return (size_t)(o - w->enc);
}

static int
flush_prev(pwg_writer_t *w)
{
    size_t        n;
    unsigned char rep;

    if (!w->have_prev)
        return 0;

    rep = (unsigned char)w->repeat;               /* extra copies, 0..255 */
    n   = encode_line(w, w->prev);
    if (fwrite(&rep, 1, 1, w->fp) != 1 || fwrite(w->enc, 1, n, w->fp) != n)
        return -1;
    w->have_prev = 0;
    w->repeat    = 0;
    return 0;
}

int
pwg_write_line(pwg_writer_t *w, const unsigned char *line)
{
    if (w->lines_written >= w->height)
        return -1;

    if (w->have_prev && w->repeat < 255 &&
        !memcmp(w->prev, line, w->bytes_per_line)) {
        w->repeat ++;
    } else {
        if (flush_prev(w) < 0)
            return -1;
        memcpy(w->prev, line, w->bytes_per_line);
        w->have_prev = 1;
    }
    w->lines_written ++;
    return 0;
}

int
pwg_end_page(pwg_writer_t *w)
{
    int rc = 0;

    if (w->lines_written != w->height)
        rc = -1;
    else if (flush_prev(w) < 0 || fflush(w->fp))
        rc = -1;

    free(w->prev);
    free(w->enc);
    w->prev = w->enc = NULL;
    return rc;
}
