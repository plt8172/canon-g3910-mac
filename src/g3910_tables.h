/*
 * g3910_tables.h - model data for the Canon PIXMA G3910 / G3010 series
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Every value here was taken from Canon's canong3010.ppd (cnijfilter2) and
 * cross-checked against the printer capability XML embedded in that PPD
 * (CNIJ-IVEC-CAPABILITY): the printable areas below equal the capability's
 * printarea_border / printarea_borderless entries for all 23 sizes, and all
 * 11 papertype names appear in its papertype list.
 */
#ifndef G3910_TABLES_H
#define G3910_TABLES_H

typedef struct {
    const char *ppd;        /* PPD PageSize keyword */
    const char *ivec;       /* IVEC papersize */
    long        width;      /* printable area at 600 dpi, pixels */
    long        height;
    double      pt_w, pt_h; /* sheet size in points, for fallback matching */
} g3910_size_t;

static const g3910_size_t G3910_SIZES[] = {
    { "Letter",          "na_letter_8.5x11in",       4800, 6411, 612, 792  },
    { "Letter.bl",       "na_letter_8.5x11in",       5232, 6765, 612, 792  },
    { "legal",           "na_legal_8.5x14in",        4800, 8211, 612, 1008 },
    { "A5",              "iso_a5_148x210mm",         3335, 4771, 420, 595  },
    { "A4",              "iso_a4_210x297mm",         4800, 6826, 595, 842  },
    { "A4.bl",           "iso_a4_210x297mm",         5092, 7181, 595, 842  },
    { "B5",              "jis_b5_182x257mm",         4138, 5881, 516, 729  },
    { "4x6",             "na_index-4x6_4x6in",       2239, 3411, 288, 432  },
    { "4x6.bl",          "na_index-4x6_4x6in",       2532, 3765, 288, 432  },
    { "5x7in",           "na_5x7_5x7in",             2839, 4011, 360, 504  },
    { "5x7in.bl",        "na_5x7_5x7in",             3132, 4365, 360, 504  },
    { "8x10",            "custom_canon_203x254mm",   4639, 5811, 576, 720  },
    { "8x10.bl",         "custom_canon_203x254mm",   4932, 6165, 576, 720  },
    { "l",               "custom_canon_89x127mm",    1941, 2811, 252, 360  },
    { "l.bl",            "custom_canon_89x127mm",    2234, 3165, 252, 360  },
    { "Postcard",        "jpn_hagaki_100x148mm",     2201, 3307, 283, 420  },
    { "Postcard.bl",     "jpn_hagaki_100x148mm",     2494, 3661, 283, 420  },
    { "envelop10p",      "na_number-10_4.125x9.5in", 2314, 4825, 297, 684  },
    { "envelopdlp",      "iso_dl_110x220mm",         2437, 4322, 312, 624  },
    { "businesscard",    "custom_canon_55x91mm",     1138, 1960, 156, 258  },
    { "businesscard.bl", "custom_canon_55x91mm",     1431, 2314, 156, 258  },
    { "square127",       "custom_canon_127x127mm",   2716, 2716, 360, 360  },
    { "square127.bl",    "custom_canon_127x127mm",   3132, 3165, 360, 360  },
    { 0, 0, 0, 0, 0, 0 }
};

typedef struct {
    const char *ppd;        /* PPD MediaType keyword */
    const char *ivec;       /* IVEC papertype */
    int         borderless; /* capability allows borderlessprint=ON */
} g3910_media_t;

static const g3910_media_t G3910_MEDIA[] = {
    { "plain",       "stationery",                 0 },
    { "glossygold",  "custom-media-type-canon-3",  1 },
    { "luster",      "custom-media-type-canon-17", 1 },
    { "semigloss",   "custom-media-type-canon-6",  1 },
    { "glossypaper", "custom-media-type-canon-14", 1 },
    { "matte",       "custom-media-type-canon-15", 1 },
    { "photopaper",  "photographic",               1 },
    { "envelope",    "custom-media-type-canon-18", 0 },
    { "ijpostcard",  "custom-media-type-canon-11", 1 },
    { "postcard",    "custom-media-type-canon-12", 1 },
    { "highres",     "custom-media-type-canon-9",  0 },
    { 0, 0, 0 }
};

#endif /* G3910_TABLES_H */
