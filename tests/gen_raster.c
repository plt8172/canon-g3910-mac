/*
 * gen_raster - writes a synthetic CUPS raster job for testing
 *
 *   gen_raster OUT W H PAGES COLORSPACE PAGESIZENAME PT_W PT_H [MEDIATYPE]
 *
 * COLORSPACE: srgb | rgb | w.  The pattern mixes smooth gradients, noise and
 * flat areas so the PWG encoder exercises runs, literals and line repeats.
 * Pixel values depend on (x, y, page) only, so a checker can regenerate them.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <cups/raster.h>

static unsigned char
pat(unsigned x, unsigned y, unsigned page, unsigned c)
{
    unsigned band = (y / 97) % 4;
    if (band == 0) return 255;                                   /* white */
    if (band == 1) return (unsigned char)((x + 31 * c + 17 * page) & 0xff);
    if (band == 2) {                                             /* noise */
        unsigned v = x * 2654435761u ^ y * 40503u ^ (c + 3 * page) * 977u;
        v ^= v >> 13; v *= 0x5bd1e995u; v ^= v >> 15;
        return (unsigned char)v;
    }
    return (unsigned char)(c == page % 3 ? 0 : 200);             /* flat */
}

int
main(int argc, char **argv)
{
    cups_raster_t      *r;
    cups_page_header2_t h;
    unsigned            w, hgt, pages, p, y, x, nc;
    unsigned char      *line;
    int                 fd;

    if (argc < 9) {
        fputs("usage: gen_raster OUT W H PAGES srgb|rgb|w NAME PT_W PT_H [MEDIA]\n", stderr);
        return 1;
    }
    w = atoi(argv[2]); hgt = atoi(argv[3]); pages = atoi(argv[4]);
    fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    r  = cupsRasterOpen(fd, CUPS_RASTER_WRITE);

    memset(&h, 0, sizeof(h));
    if (!strcmp(argv[5], "w")) {
        h.cupsColorSpace = CUPS_CSPACE_W; nc = 1;
    } else {
        h.cupsColorSpace = !strcmp(argv[5], "rgb") ? CUPS_CSPACE_RGB : CUPS_CSPACE_SRGB;
        nc = 3;
    }
    h.cupsWidth = w; h.cupsHeight = hgt;
    h.cupsBitsPerColor = 8; h.cupsBitsPerPixel = 8 * nc;
    h.cupsBytesPerLine = w * nc; h.cupsNumColors = nc;
    h.cupsColorOrder = CUPS_ORDER_CHUNKED;
    h.HWResolution[0] = h.HWResolution[1] = 600;
    h.PageSize[0] = atoi(argv[7]); h.PageSize[1] = atoi(argv[8]);
    h.NumCopies = 1;
    h.cupsImagingBBox[2] = (float)atoi(argv[7]);
    h.cupsImagingBBox[3] = (float)atoi(argv[8]);
    strncpy(h.cupsPageSizeName, argv[6], sizeof(h.cupsPageSizeName) - 1);
    if (argc > 9) strncpy(h.MediaType, argv[9], sizeof(h.MediaType) - 1);

    line = malloc(h.cupsBytesPerLine);
    for (p = 0; p < pages; p ++) {
        cupsRasterWriteHeader2(r, &h);
        for (y = 0; y < hgt; y ++) {
            for (x = 0; x < w; x ++) {
                if (nc == 1) line[x] = pat(x, y, p, 1);
                else { line[3*x] = pat(x, y, p, 0); line[3*x+1] = pat(x, y, p, 1); line[3*x+2] = pat(x, y, p, 2); }
            }
            cupsRasterWritePixels(r, line, h.cupsBytesPerLine);
        }
    }
    cupsRasterClose(r);
    close(fd);
    free(line);
    return 0;
}
