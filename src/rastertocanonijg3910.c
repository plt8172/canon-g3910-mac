/*
 * rastertocanonijg3910 - CUPS raster filter for the Canon PIXMA G3910 /
 *                        G3010 series (IVEC + PWG Raster), for macOS
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Canon publishes no macOS driver for this printer and it speaks no
 * driverless protocol (its IEEE 1284 device id is
 * "CMD:BJRaster3,NCCe,IVEC" - no PWG, no URF, so no AirPrint).  It does,
 * however, accept IVEC: XML command documents wrapping standard PWG Raster.
 * This filter produces exactly that stream, replacing the Linux-only
 * rastertocanonij | tocnpwg | tocanonij chain of Canon's cnijfilter2.
 *
 * Page geometry follows tocnpwg: each incoming page is fitted (aspect ratio
 * kept, centred, white fill) into the printable area Canon defines for the
 * chosen paper size, using the same nearest-neighbour stepping.  On macOS
 * cgpdftoraster already renders the PPD's imageable area, so for bordered
 * sizes this is normally an exact 1:1 copy; for borderless sizes it adds the
 * same small overscan Canon's driver does.  The resampling code is a port of
 * ComputeDestinationSize()/h_extend() from Canon's GPL tocnpwg.
 *
 * Usage (CUPS filter interface):
 *   rastertocanonijg3910 job user title copies options [file]
 */
#include "ivec.h"
#include "pwgwrite.h"
#include "g3910_tables.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <cups/cups.h>
#include <cups/ppd.h>
#include <cups/raster.h>

static volatile sig_atomic_t g_cancel = 0;

static void
on_sigterm(int sig)
{
    (void)sig;
    g_cancel = 1;
}

/* ---------------------------------------------------------------- options */

typedef struct {
    const g3910_size_t  *size;
    const g3910_media_t *media;
    int                  monochrome;
} job_settings_t;

static const char *
marked_choice(ppd_file_t *ppd, const char *keyword)
{
    ppd_choice_t *c;

    if (!ppd || !(c = ppdFindMarkedChoice(ppd, keyword)))
        return NULL;
    return c->choice;
}

static const g3910_size_t *
find_size(const char *name)
{
    int i;

    if (!name || !*name)
        return NULL;
    for (i = 0; G3910_SIZES[i].ppd; i ++)
        if (!strcmp(name, G3910_SIZES[i].ppd))
            return &G3910_SIZES[i];
    /* Canon compares case-insensitively except for size names such as 4x6. */
    for (i = 0; G3910_SIZES[i].ppd; i ++)
        if (!strcasecmp(name, G3910_SIZES[i].ppd))
            return &G3910_SIZES[i];
    return NULL;
}

static const g3910_size_t *
find_size_by_dimensions(const cups_page_header2_t *h, int borderless)
{
    int i;

    for (i = 0; G3910_SIZES[i].ppd; i ++) {
        int bl = strstr(G3910_SIZES[i].ppd, ".bl") != NULL;
        if (bl == borderless &&
            abs((int)h->PageSize[0] - (int)G3910_SIZES[i].pt_w) <= 2 &&
            abs((int)h->PageSize[1] - (int)G3910_SIZES[i].pt_h) <= 2)
            return &G3910_SIZES[i];
    }
    return NULL;
}

static const g3910_media_t *
find_media(const char *name)
{
    int i;

    if (!name || !*name)
        return NULL;
    for (i = 0; G3910_MEDIA[i].ppd; i ++)
        if (!strcasecmp(name, G3910_MEDIA[i].ppd))
            return &G3910_MEDIA[i];
    return NULL;
}

static int
is_true(const char *v)
{
    return v && (!strcasecmp(v, "true") || !strcasecmp(v, "on") ||
                 !strcasecmp(v, "yes"));
}

/* Resolves the job settings the way Canon's rastertocanonij does: the PPD
 * defaults, overridden by the job's options (ppdMarkDefaults +
 * cupsMarkOptions), with the first page header as a fallback when the
 * filter is run by hand without a PPD. */
static int
resolve_settings(int num_options, cups_option_t *options,
                 const cups_page_header2_t *first, job_settings_t *js)
{
    ppd_file_t *ppd = NULL;
    const char *ppdname = getenv("PPD");
    const char *v;

    memset(js, 0, sizeof(*js));

    if (ppdname && (ppd = ppdOpenFile(ppdname)) != NULL) {
        ppdMarkDefaults(ppd);
        cupsMarkOptions(ppd, num_options, options);
    }

    /* Paper size */
    if (!(v = marked_choice(ppd, "PageSize")))
        v = cupsGetOption("PageSize", num_options, options);
    js->size = find_size(v);
    if (!js->size)
        js->size = find_size(first->cupsPageSizeName);
    if (!js->size) {
        int bl = strstr(first->cupsPageSizeName, ".bl") != NULL;
        js->size = find_size_by_dimensions(first, bl);
    }

    /* Media type */
    if (!(v = marked_choice(ppd, "MediaType")))
        v = cupsGetOption("MediaType", num_options, options);
    js->media = find_media(v);
    if (!js->media)
        js->media = find_media(first->MediaType);
    if (!js->media)
        js->media = &G3910_MEDIA[0];               /* plain */

    /* Colour mode: ColorModel=Gray (what macOS' "Black & White" maps to),
     * Canon's CNGrayscale=True, or IPP print-color-mode=monochrome. */
    v = marked_choice(ppd, "ColorModel");
    if (!v)
        v = cupsGetOption("ColorModel", num_options, options);
    if (v && (!strcasecmp(v, "Gray") || !strcasecmp(v, "Grayscale")))
        js->monochrome = 1;
    if (is_true(marked_choice(ppd, "CNGrayscale")) ||
        is_true(cupsGetOption("CNGrayscale", num_options, options)))
        js->monochrome = 1;
    if ((v = cupsGetOption("print-color-mode", num_options, options)) &&
        !strcasecmp(v, "monochrome"))
        js->monochrome = 1;

    if (ppd)
        ppdClose(ppd);

    if (!js->size) {
        fprintf(stderr, "ERROR: Unsupported paper size \"%s\" (%ux%u pt)\n",
                first->cupsPageSizeName, first->PageSize[0], first->PageSize[1]);
        return -1;
    }

    /* The printer refuses borderless on plain paper, envelopes and high
     * resolution paper (capability: borderlessprint OFF only).  Rather than
     * send a job it will reject, print with borders on the same sheet. */
    if (strstr(js->size->ppd, ".bl") && !js->media->borderless) {
        char base[32];
        const g3910_size_t *b;

        snprintf(base, sizeof(base), "%s", js->size->ppd);
        *strstr(base, ".bl") = '\0';
        if ((b = find_size(base)) != NULL) {
            fprintf(stderr, "WARNING: Borderless printing is not available on "
                    "media \"%s\"; printing with margins instead.\n",
                    js->media->ppd);
            js->size = b;
        }
    }
    return 0;
}

/* ------------------------------------------------- geometry (from tocnpwg) */

static void
compute_destination(long in_w, long in_h, long out_w, long out_h,
                    long *dst_w, long *dst_h, long *ofs_w, long *ofs_h)
{
    double coef_w = (double)out_w / (double)in_w;
    double coef_h = (double)out_h / (double)in_h;

    if (coef_w < coef_h) {
        *dst_w = out_w;
        *dst_h = (long)((double)in_h * coef_w + 0.5);
        *ofs_w = 0;
        *ofs_h = (out_h - *dst_h) / 2;
    } else {
        *dst_w = (long)((double)in_w * coef_h + 0.5);
        *dst_h = out_h;
        *ofs_w = (out_w - *dst_w) / 2;
        *ofs_h = 0;
    }
    if (*dst_w < 1) *dst_w = 1;
    if (*dst_h < 1) *dst_h = 1;
}

/* Nearest-neighbour horizontal resample of 3-byte pixels, identical stepping
 * to Canon's h_extend(). */
static void
h_extend(const unsigned char *in, unsigned char *out, long src_w, long dst_w)
{
    long quotient, rest, total_rest = 0, curr = 0, x;

    if (dst_w <= 0)
        return;
    if (dst_w == 1 || src_w == 1) {
        for (x = 0; x < dst_w; x ++)
            memcpy(out + 3 * x, in, 3);
        return;
    }

    quotient = (src_w - 1) / (dst_w - 1);
    rest     = (src_w - 1) % (dst_w - 1);

    for (x = 0; x < dst_w; x ++) {
        if (total_rest * 2 >= dst_w - 1) {
            total_rest -= dst_w - 1;
            curr ++;
        }
        memcpy(out + 3 * x, in + 3 * curr, 3);
        total_rest += rest;
        curr += quotient;
    }
}

/* ---------------------------------------------------------- pixel input */

/* One channel sample as 8 bits.  libcups hands 16-bit samples over in host
 * byte order, so read them as a native uint16_t. */
static unsigned char
sample8(const unsigned char *p, unsigned step)
{
    unsigned short v;

    if (step == 1)
        return p[0];
    memcpy(&v, p, sizeof(v));
    return (unsigned char)(v >> 8);
}

/* Converts one input line to 8-bit RGB.  Returns -1 for unsupported data. */
static int
to_rgb8(const cups_page_header2_t *h, const unsigned char *in,
        unsigned char *rgb)
{
    unsigned x, w = h->cupsWidth;
    unsigned bpc = h->cupsBitsPerColor;
    unsigned nc  = h->cupsBitsPerPixel / bpc;     /* channels per pixel */
    unsigned step = bpc / 8;                      /* bytes per channel */
    int      invert;

    switch (h->cupsColorSpace) {
    case CUPS_CSPACE_RGB:
    case CUPS_CSPACE_SRGB:
    case CUPS_CSPACE_ADOBERGB:
        if (nc != 3) return -1;
        for (x = 0; x < w; x ++) {
            const unsigned char *p = in + (size_t)x * 3 * step;
            rgb[3 * x]     = sample8(p, step);
            rgb[3 * x + 1] = sample8(p + step, step);
            rgb[3 * x + 2] = sample8(p + 2 * step, step);
        }
        return 0;
    case CUPS_CSPACE_W:
    case CUPS_CSPACE_SW:
    case CUPS_CSPACE_K:
        if (nc != 1) return -1;
        invert = h->cupsColorSpace == CUPS_CSPACE_K;
        for (x = 0; x < w; x ++) {
            unsigned char v = sample8(in + (size_t)x * step, step);
            if (invert) v = (unsigned char)(255 - v);
            rgb[3 * x] = rgb[3 * x + 1] = rgb[3 * x + 2] = v;
        }
        return 0;
    default:
        return -1;
    }
}

/* ------------------------------------------------------------- spooling */

typedef struct {
    FILE *fp;
    long  size;
} spooled_page_t;

static FILE *
open_spool(void)
{
    const char *tmpdir = getenv("TMPDIR");
    char        path[1024];
    int         fd;
    FILE       *fp;

    snprintf(path, sizeof(path), "%s/g3910pwg.XXXXXX",
             (tmpdir && *tmpdir) ? tmpdir : "/tmp");
    if ((fd = mkstemp(path)) < 0)
        return NULL;
    unlink(path);
    if (!(fp = fdopen(fd, "w+b"))) {
        close(fd);
        return NULL;
    }
    return fp;
}

/* Renders one page from the input raster into a PWG stream in sp->fp. */
static int
render_page(cups_raster_t *ras, const cups_page_header2_t *h,
            const job_settings_t *js, spooled_page_t *sp, int page)
{
    long in_w = h->cupsWidth, in_h = h->cupsHeight;
    long out_w = js->size->width, out_h = js->size->height;
    long dst_w, dst_h, ofs_w, ofs_h;
    long quotient, rest, total_rest = 0, curr = 0, prev = -1, y, lines_read = 0;
    unsigned char *in = NULL, *rgb = NULL, *out = NULL;
    pwg_writer_t   pw;
    int            rc = -1;

    if (h->cupsColorOrder != CUPS_ORDER_CHUNKED ||
        (h->cupsBitsPerColor != 8 && h->cupsBitsPerColor != 16) ||
        in_w <= 0 || in_h <= 0) {
        fprintf(stderr, "ERROR: Unsupported raster on page %d (order %u, "
                "%u bits per colour, colour space %u)\n", page,
                h->cupsColorOrder, h->cupsBitsPerColor, h->cupsColorSpace);
        return -1;
    }

    compute_destination(in_w, in_h, out_w, out_h, &dst_w, &dst_h, &ofs_w, &ofs_h);
    fprintf(stderr, "DEBUG: page %d: input %ldx%ld -> printable %ldx%ld "
            "(image %ldx%ld at +%ld+%ld)\n", page, in_w, in_h, out_w, out_h,
            dst_w, dst_h, ofs_w, ofs_h);

    if (!(sp->fp = open_spool())) {
        fprintf(stderr, "ERROR: Unable to create spool file: %s\n", strerror(errno));
        return -1;
    }

    in  = malloc(h->cupsBytesPerLine);
    rgb = malloc((size_t)in_w * 3);
    out = malloc((size_t)out_w * 3);
    if (!in || !rgb || !out) {
        fputs("ERROR: Out of memory\n", stderr);
        goto done;
    }
    memset(rgb, 255, (size_t)in_w * 3);

    if (pwg_begin_page(&pw, sp->fp, h, (unsigned)out_w, (unsigned)out_h) < 0)
        goto io_error;

    memset(out, 255, (size_t)out_w * 3);
    for (y = 0; y < ofs_h; y ++)                         /* top margin */
        if (pwg_write_line(&pw, out) < 0) goto io_error;

    quotient = dst_h > 1 ? (in_h - 1) / (dst_h - 1) : 0;
    rest     = dst_h > 1 ? (in_h - 1) % (dst_h - 1) : 0;

    for (y = 0; y < dst_h; y ++) {
        if (dst_h > 1 && total_rest * 2 >= dst_h - 1) {
            total_rest -= dst_h - 1;
            curr ++;
        }
        while (prev < curr && lines_read < in_h) {     /* advance input */
            if (cupsRasterReadPixels(ras, in, h->cupsBytesPerLine) <
                    h->cupsBytesPerLine) {
                fprintf(stderr, "ERROR: Input raster ended early on page %d\n", page);
                goto done;
            }
            lines_read ++;
            prev ++;
            if (prev == curr && to_rgb8(h, in, rgb) < 0) {
                fprintf(stderr, "ERROR: Unsupported colour space %u on page %d\n",
                        h->cupsColorSpace, page);
                goto done;
            }
        }

        memset(out, 255, (size_t)out_w * 3);
        h_extend(rgb, out + 3 * ofs_w, in_w, dst_w);
        if (pwg_write_line(&pw, out) < 0)
            goto io_error;

        total_rest += rest;
        curr += quotient;
        if (curr >= in_h) curr = in_h - 1;
    }

    memset(out, 255, (size_t)out_w * 3);
    for (y = ofs_h + dst_h; y < out_h; y ++)             /* bottom margin */
        if (pwg_write_line(&pw, out) < 0) goto io_error;

    if (pwg_end_page(&pw) < 0)
        goto io_error;

    /* Skip whatever the stepping did not consume, so the next header is
     * read from the right place. */
    while (lines_read < in_h) {
        if (cupsRasterReadPixels(ras, in, h->cupsBytesPerLine) <
                h->cupsBytesPerLine)
            break;
        lines_read ++;
    }

    if ((sp->size = ftell(sp->fp)) <= 0)
        goto io_error;
    rc = 0;
    goto done;

io_error:
    fprintf(stderr, "ERROR: Unable to write spool file: %s\n", strerror(errno));
done:
    free(in);
    free(rgb);
    free(out);
    if (rc < 0 && sp->fp) {
        fclose(sp->fp);
        sp->fp = NULL;
    }
    return rc;
}

/* Sends VendorCmd + SendData + the page bytes, then discards the spool. */
static int
send_page(FILE *out, spooled_page_t *sp, int more_pages)
{
    char   buf[65536];
    long   left = sp->size;
    int    rc   = 0;

    if (ivec_set_page_configuration(out, more_pages) < 0 ||
        ivec_send_data_pwg(out, sp->size) < 0)
        rc = -1;

    rewind(sp->fp);
    while (left > 0) {
        size_t want = left < (long)sizeof(buf) ? (size_t)left : sizeof(buf);
        size_t got  = fread(buf, 1, want, sp->fp);

        if (got == 0) {
            /* SendData promised the printer `size` bytes; pad rather than
             * leave it waiting forever.  Should never happen. */
            memset(buf, 0, want);
            got = want;
            rc = -1;
        }
        if (fwrite(buf, 1, got, out) != got) {
            rc = -1;
            break;
        }
        left -= (long)got;
    }
    fclose(sp->fp);
    sp->fp = NULL;
    return rc;
}

/* ----------------------------------------------------------------- main */

int
main(int argc, char *argv[])
{
    int                 fd = 0, num_options, page = 0, job_open = 0, rc = 1;
    cups_option_t      *options = NULL;
    cups_raster_t      *ras;
    cups_page_header2_t header;
    job_settings_t      js;
    spooled_page_t      pending = { NULL, 0 };
    const char         *uuid;
    static char         obuf[1 << 20];
    struct sigaction    sa;

    if (argc < 6 || argc > 7) {
        fprintf(stderr, "Usage: %s job-id user title copies options [file]\n",
                argv[0]);
        return 1;
    }

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigterm;
    sigaction(SIGTERM, &sa, NULL);

    setvbuf(stdout, obuf, _IOFBF, sizeof(obuf));

    num_options = cupsParseOptions(argv[5], 0, &options);
    uuid        = ivec_uuid_from_options(argv[5]);

    if (argc == 7 && (fd = open(argv[6], O_RDONLY)) < 0) {
        fprintf(stderr, "ERROR: Unable to open %s: %s\n", argv[6], strerror(errno));
        goto out;
    }
    if (!(ras = cupsRasterOpen(fd, CUPS_RASTER_READ))) {
        fputs("ERROR: Unable to read raster data\n", stderr);
        goto out;
    }

    while (!g_cancel && cupsRasterReadHeader2(ras, &header)) {
        spooled_page_t cur = { NULL, 0 };

        page ++;
        if (page == 1) {
            if (resolve_settings(num_options, options, &header, &js) < 0)
                goto close_ras;
            fprintf(stderr, "DEBUG: papersize=%s papertype=%s borderless=%s "
                    "colormode=%s printable=%ldx%ld\n", js.size->ivec,
                    js.media->ivec, strstr(js.size->ppd, ".bl") ? "ON" : "OFF",
                    js.monochrome ? "monochrome" : "color",
                    js.size->width, js.size->height);
        }

        fprintf(stderr, "INFO: Rendering page %d\n", page);
        if (render_page(ras, &header, &js, &cur, page) < 0)
            goto close_ras;

        if (!job_open) {
            ivec_print_settings_t s;

            s.papersize  = js.size->ivec;
            s.papertype  = js.media->ivec;
            s.borderless = strstr(js.size->ppd, ".bl") != NULL;
            s.monochrome = js.monochrome;
            s.duplex     = 0;
            if (ivec_start_job(stdout, "print", uuid, 1) < 0 ||
                ivec_set_job_configuration_print(stdout) < 0 ||
                ivec_set_configuration(stdout, &s) < 0)
                goto write_error;
            job_open = 1;
        }

        /* A page goes out only once we know whether another follows it,
         * because its VendorCmd must say nextpage=ON or OFF. */
        if (pending.fp && send_page(stdout, &pending, 1) < 0)
            goto write_error;
        pending = cur;
        fprintf(stderr, "PAGE: %d 1\n", page);
    }

    if (pending.fp && send_page(stdout, &pending, 0) < 0)
        goto write_error;

    if (job_open) {
        if (ivec_end_job(stdout, "print") < 0 || fflush(stdout))
            goto write_error;
        job_open = 0;
    }

    if (page == 0)
        fputs("ERROR: No pages found in the raster data\n", stderr);
    else
        rc = g_cancel ? 1 : 0;
    goto close_ras;

write_error:
    fprintf(stderr, "ERROR: Unable to send data to the printer: %s\n",
            strerror(errno));
close_ras:
    if (pending.fp) {
        /* Never leave the printer mid-job: close what was opened. */
        if (job_open)
            send_page(stdout, &pending, 0);
        else
            fclose(pending.fp);
    }
    if (job_open) {
        ivec_end_job(stdout, "print");
        fflush(stdout);
    }
    cupsRasterClose(ras);
out:
    if (fd > 0)
        close(fd);
    cupsFreeOptions(num_options, options);
    return rc;
}
