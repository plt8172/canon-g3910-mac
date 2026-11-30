/*
 * ivec.c - Canon IVEC command blocks for the PIXMA G3910 / G3010 series
 *
 * Copyright (C) 2026  canon-g3910-mac contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * See ivec.h and docs/protocol.md for where every element comes from.
 */
#include "ivec.h"

#include <string.h>
#include <time.h>

#define XML_DECL  "<?xml version=\"1.0\" encoding=\"utf-8\" ?>"
#define NS_IVEC   " xmlns:ivec=\"http://www.canon.com/ns/cmd/2008/07/common/\""
#define NS_VCN    " xmlns:vcn=\"http://www.canon.com/ns/cmd/2008/07/canon/\""

#define HEAD_IVEC XML_DECL "<cmd" NS_IVEC "><ivec:contents><ivec:operation>"
#define HEAD_BOTH XML_DECL "<cmd" NS_IVEC NS_VCN "><ivec:contents><ivec:operation>"
#define TAIL      "</ivec:param_set></ivec:contents></cmd>"

static int
ok(FILE *out, int n)
{
    return (n < 0 || ferror(out)) ? -1 : 0;
}

void
ivec_datetime(char *buf, size_t len)
{
    time_t    now = time(NULL);
    struct tm tm;

    localtime_r(&now, &tm);
    strftime(buf, len, "%Y%m%d%H%M%S", &tm);
}

int
ivec_start_job(FILE *out, const char *service, const char *uuid,
               int forcepmdetection)
{
    /* host_environment is sent because the G3010 capability block lists it
     * (windows,mac,linux,...).  We send "linux", the exact value Canon's
     * own driver emits, so the printer sees a byte-for-byte familiar job. */
    return ok(out, fprintf(out,
        HEAD_BOTH "StartJob</ivec:operation>"
        "<ivec:param_set servicetype=\"%s\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID><ivec:bidi>0</ivec:bidi>"
        "%s"
        "<ivec:jobname/><ivec:username/><ivec:computername/>"
        "<ivec:job_description><![CDATA[%s]]></ivec:job_description>"
        "<vcn:host_environment>linux</vcn:host_environment>"
        TAIL,
        service,
        forcepmdetection ? "<vcn:forcepmdetection>OFF</vcn:forcepmdetection>" : "",
        uuid ? uuid : ""));
}

int
ivec_set_job_configuration_print(FILE *out)
{
    char stamp[32];

    ivec_datetime(stamp, sizeof(stamp));
    return ok(out, fprintf(out,
        HEAD_IVEC "SetJobConfiguration</ivec:operation>"
        "<ivec:param_set servicetype=\"print\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        "<ivec:mismatch_mode>none</ivec:mismatch_mode>"
        "<ivec:datetime>%s</ivec:datetime>"
        TAIL, stamp));
}

int
ivec_set_configuration(FILE *out, const ivec_print_settings_t *s)
{
    return ok(out, fprintf(out,
        HEAD_IVEC "SetConfiguration</ivec:operation>"
        "<ivec:param_set servicetype=\"print\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        "<ivec:papersize>%s</ivec:papersize>"
        "<ivec:papertype>%s</ivec:papertype>"
        "<ivec:borderlessprint>%s</ivec:borderlessprint>"
        "<ivec:printcolormode>%s</ivec:printcolormode>"
        "<ivec:duplexprint>%s</ivec:duplexprint>"
        TAIL,
        s->papersize, s->papertype,
        s->borderless ? "ON" : "OFF",
        s->monochrome ? "monochrome" : "color",
        s->duplex ? "ON" : "OFF"));
}

int
ivec_set_page_configuration(FILE *out, int more_pages)
{
    return ok(out, fprintf(out,
        HEAD_BOTH "VendorCmd</ivec:operation>"
        "<ivec:param_set servicetype=\"print\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        "<vcn:ijoperation>SetPageConfiguration</vcn:ijoperation>"
        "<vcn:nextpage>%s</vcn:nextpage>"
        TAIL, more_pages ? "ON" : "OFF"));
}

int
ivec_send_data_pwg(FILE *out, long size)
{
    return ok(out, fprintf(out,
        HEAD_IVEC "SendData</ivec:operation>"
        "<ivec:param_set servicetype=\"print\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        "<ivec:format>PWGRaster</ivec:format>"
        "<ivec:datasize>%ld</ivec:datasize>"
        TAIL, size));
}

int
ivec_end_job(FILE *out, const char *service)
{
    return ok(out, fprintf(out,
        HEAD_IVEC "EndJob</ivec:operation>"
        "<ivec:param_set servicetype=\"%s\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        TAIL, service));
}

int
ivec_set_job_configuration_maintenance(FILE *out)
{
    char stamp[32];

    ivec_datetime(stamp, sizeof(stamp));
    return ok(out, fprintf(out,
        HEAD_BOTH "SetJobConfiguration</ivec:operation>"
        "<ivec:param_set servicetype=\"maintenance\">"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        "<ivec:datetime>%s</ivec:datetime>"
        TAIL, stamp));
}

int
ivec_cleaning(FILE *out, const char *type, const char *inkgroup)
{
    /* Canon lists the operation's own parameters before jobID here. */
    return ok(out, fprintf(out,
        HEAD_IVEC "Cleaning</ivec:operation>"
        "<ivec:param_set servicetype=\"maintenance\">"
        "<ivec:inkgroup>%s</ivec:inkgroup><ivec:type>%s</ivec:type>"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        TAIL, inkgroup, type));
}

int
ivec_test_print(FILE *out, const char *type)
{
    return ok(out, fprintf(out,
        HEAD_IVEC "TestPrint</ivec:operation>"
        "<ivec:param_set servicetype=\"maintenance\">"
        "<ivec:type>%s</ivec:type>"
        "<ivec:jobID>" IVEC_JOB_ID "</ivec:jobID>"
        TAIL, type));
}

const char *
ivec_uuid_from_options(const char *opts)
{
    /* CUPS passes job-uuid=urn:uuid:xxxxxxxx-xxxx-... in argv[5].  Only hex
     * digits and dashes are copied, so nothing a user typed can reach the
     * CDATA section of job_description. */
    static char uuid[40];
    const char *p;
    size_t      n = 0;

    uuid[0] = '\0';
    if (!opts || !(p = strstr(opts, "job-uuid=urn:uuid:")))
        return uuid;

    for (p += strlen("job-uuid=urn:uuid:"); *p && n < 36; p ++) {
        char c = *p;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
            (c >= 'A' && c <= 'F') || c == '-')
            uuid[n ++] = c;
        else
            break;
    }
    uuid[n] = '\0';
    return uuid;
}
