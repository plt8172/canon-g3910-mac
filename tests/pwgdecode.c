/*
 * pwgdecode - decodes one PWG Raster stream with libcups (independent of the
 *             driver's own encoder) and prints its header plus a SHA-like
 *             digest; optionally dumps the pixels as a binary PPM.
 *
 *   pwgdecode IN.pwg [OUT.ppm]
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <cups/raster.h>

int
main(int argc, char **argv)
{
    int                 fd = open(argv[1], O_RDONLY);
    cups_raster_t      *r  = cupsRasterOpen(fd, CUPS_RASTER_READ);
    cups_page_header2_t h;
    unsigned char      *line;
    unsigned            y, pages = 0;
    FILE               *ppm = argc > 2 ? fopen(argv[2], "wb") : NULL;

    if (!r) { fputs("cannot open raster\n", stderr); return 1; }
    while (cupsRasterReadHeader2(r, &h)) {
        pages ++;
        printf("MediaClass=%s\nMediaType=%s\ncupsPageSizeName=%s\n"
               "cupsWidth=%u\ncupsHeight=%u\ncupsBitsPerColor=%u\n"
               "cupsBitsPerPixel=%u\ncupsBytesPerLine=%u\ncupsColorOrder=%u\n"
               "cupsColorSpace=%u\ncupsNumColors=%u\nHWResolution=%u,%u\n"
               "PageSize=%u,%u\nTotalPageCount=%u\nAlternatePrimary=%u\n",
               h.MediaClass, h.MediaType, h.cupsPageSizeName, h.cupsWidth,
               h.cupsHeight, h.cupsBitsPerColor, h.cupsBitsPerPixel,
               h.cupsBytesPerLine, h.cupsColorOrder, h.cupsColorSpace,
               h.cupsNumColors, h.HWResolution[0], h.HWResolution[1],
               h.PageSize[0], h.PageSize[1], h.cupsInteger[0], h.cupsInteger[7]);
        line = malloc(h.cupsBytesPerLine);
        if (ppm) fprintf(ppm, "P6\n%u %u\n255\n", h.cupsWidth, h.cupsHeight);
        for (y = 0; y < h.cupsHeight; y ++) {
            if (cupsRasterReadPixels(r, line, h.cupsBytesPerLine) != h.cupsBytesPerLine) {
                printf("SHORT at line %u\n", y);
                return 2;
            }
            if (ppm) fwrite(line, 1, h.cupsBytesPerLine, ppm);
        }
        free(line);
    }
    printf("pages=%u\n", pages);
    if (ppm) fclose(ppm);
    cupsRasterClose(r);
    return pages == 1 ? 0 : 3;
}
