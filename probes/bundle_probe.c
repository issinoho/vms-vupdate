/* bundle_probe.c - phase 6 probe (b): what a portal licence bundle (catalogue type
 * D, such as AMBASSADOR_27_X86) holds once downloaded.
 *
 * Signs in with the stored VUPDATE credentials, downloads the bundle's files into
 * a work directory, unpacks ZIPs, and reports each member's name, size, line count
 * and shape: LICENSE REGISTER commands, PAK listing keys ("Issuer:" ...), and what
 * vms-vlmf's vl_pak_import makes of it (products and which fields are present).
 * It never prints the text itself: the PAKs are the account's licences. The
 * caller deletes the work directory afterwards.
 *
 *   bundle_probe <package-number> <work-directory such as DEV:[DIR.BUNDLE]>
 *
 * Built by hand after @build_vms IMAGE (see docs/NOTES.md N31), with vl_lic.c and
 * vl_util.c from vms-vlmf's src/core uploaded beside it; not part of any kit. */
#include "vl_lic.h"
#include "vu_cat.h"
#include "vu_http.h"
#include "vu_kit.h"
#include "vu_plan.h"
#include "vu_portal.h"
#include "vu_store.h"

#include <ctype.h>
#include <descrip.h>
#include <lib$routines.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syidef.h>

static void syi_str(int item, char *buf, size_t sz)
{
    struct dsc$descriptor_s r;
    unsigned short len = 0;
    int code = item;
    r.dsc$w_length = (unsigned short)(sz - 1);
    r.dsc$b_dtype = DSC$K_DTYPE_T;
    r.dsc$b_class = DSC$K_CLASS_S;
    r.dsc$a_pointer = buf;
    if (!(lib$getsyi(&code, 0, &r, &len, 0, 0) & 1))
        len = 0;
    buf[len] = '\0';
    while (len && buf[len - 1] == ' ')
        buf[--len] = '\0';
}

static char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    char *b;
    size_t cap = 1 << 16, got = 0, r;
    if (!f)
        return NULL;
    b = (char *)malloc(cap + 1);
    while (b && (r = fread(b + got, 1, cap - got, f)) > 0) {
        got += r;
        if (got == cap) {
            char *nb = (char *)realloc(b, cap * 2 + 1);
            if (!nb) {
                free(b);
                b = NULL;
                break;
            }
            b = nb;
            cap *= 2;
        }
    }
    fclose(f);
    if (b)
        b[got] = '\0';
    *n = (long)got;
    return b;
}

typedef struct {
    const char *dir;
    int n;
    char names[16][128];
} members;

static FILE *open_member(const char *name, const vu_rms_attr *a, void *user)
{
    members *m = (members *)user;
    if (a)
        printf("  %s: ZIP records rfm %d, rat %d, lrl %d, mrs %d\n", name, a->rfm, a->rat, a->lrl,
               a->mrs);
    char path[400];
    if (m->n < 16)
        strncpy(m->names[m->n], name, sizeof m->names[0] - 1);
    m->n++;
    snprintf(path, sizeof path, "%s%s", m->dir, name);
    return fopen(path, "wb");
}

/* The shape of a text, never its contents. */
static void describe(const char *path, const char *name)
{
    static vl_pak paks[64];
    char keys[24][32];
    int nkeys = 0, lines = 0, reg = 0, dollar = 0, np, i, k;
    long n = 0;
    char *t = slurp(path, &n), *p;
    if (!t) {
        printf("  %s: cannot read\n", name);
        return;
    }
    for (p = t; *p; p++)
        if (!isprint((unsigned char)*p) && !isspace((unsigned char)*p))
            break;
    if (*p) {
        printf("  %s: %ld bytes, binary\n", name, n);
        free(t);
        return;
    }
    for (p = t; *p;) {
        char *e = strchr(p, '\n'), *c, *s = p;
        size_t len = e ? (size_t)(e - p) : strlen(p);
        lines++;
        while (s < p + len && (*s == ' ' || *s == '\t'))
            s++;
        if (*s == '$')
            dollar++;
        for (c = s; c + 16 <= p + len; c++)
            if (strncmp(c, "LICENSE REGISTER", 16) == 0 || strncmp(c, "license register", 16) == 0) {
                reg++;
                break;
            }
        /* "Key:" at the start of a line: the key (letters, blanks, hyphens) only. */
        c = s;
        while (c < p + len && (isalpha((unsigned char)*c) || *c == ' ' || *c == '-'))
            c++;
        if (c < p + len && *c == ':' && c > s && c - s < 31) {
            char key[32];
            memcpy(key, s, (size_t)(c - s));
            key[c - s] = '\0';
            for (k = 0; k < nkeys && strcmp(keys[k], key) != 0; k++)
                ;
            if (k == nkeys && nkeys < 24)
                strcpy(keys[nkeys++], key);
        }
        p = e ? e + 1 : p + len;
    }
    printf("  %s: %ld bytes, %d lines, %d starting with $, %d LICENSE REGISTER\n", name, n,
           lines, dollar, reg);
    if (nkeys) {
        printf("    keys:");
        for (k = 0; k < nkeys; k++)
            printf("%s \"%s\"", k ? "," : "", keys[k]);
        printf("\n");
    }
    np = vl_pak_import(t, paks, 64);
    printf("    vl_pak_import: %d PAK%s\n", np, np == 1 ? "" : "s");
    for (i = 0; i < np && i < 64; i++)
        printf("      %-24s producer %s, issuer %s, version %s, release %s, termination %s; "
               "checksum %s, hardware id %s, options %s\n",
               paks[i].product, paks[i].producer[0] ? paks[i].producer : "-",
               paks[i].issuer[0] ? paks[i].issuer : "-", paks[i].version[0] ? paks[i].version : "-",
               paks[i].release[0] ? paks[i].release : "-", paks[i].term[0] ? paks[i].term : "-",
               paks[i].checksum[0] ? "present" : "MISSING", paks[i].hwid[0] ? "present" : "none",
               paks[i].options[0] ? paks[i].options : "-");
    free(t);
}

int main(int argc, char **argv)
{
    static vu_detail d;
    char key[256], node[32], sysid[32], hw[128], os[32], err[512];
    char user[VU_USER_MAX], pw[VU_PASSWORD_MAX];
    const char *store = getenv("VUPDATE$CREDENTIALS");
    vu_session s;
    char *json = NULL, *text;
    long n = 0, num;
    int rc, f;

    if (argc != 3) {
        printf("usage: bundle_probe <package-number> <work-directory>\n");
        return 1;
    }
    num = atol(argv[1]);
    if (!store || !*store)
        store = "VUPDATE$ROOT:[DATA]CREDENTIALS.DAT";
    syi_str(SYI$_SCSNODE, node, sizeof node);
    syi_str(SYI$_SCSSYSTEMID, sysid, sizeof sysid);
    syi_str(SYI$_HW_NAME, hw, sizeof hw);
    syi_str(SYI$_VERSION, os, sizeof os);
    snprintf(key, sizeof key, "%s|%s|%s", node, sysid, hw);
    if (!(text = slurp(store, &n))) {
        printf("PROBE-FAIL no credentials in %s\n", store);
        return 1;
    }
    rc = vu_store_open(key, text, user, sizeof user, pw, sizeof pw);
    vu_wipe(text, strlen(text));
    free(text);
    vu_wipe(key, sizeof key);
    if (rc != 0) {
        printf("PROBE-FAIL the credential store does not open (%d)\n", rc);
        return 1;
    }
    vu_session_init(&s, user, pw);
    vu_wipe(pw, sizeof pw);
    if (vu_http_init(getenv("VUPDATE$CA_FILE") ? getenv("VUPDATE$CA_FILE")
                                                : "VUPDATE$ROOT:[DATA]CACERT.PEM",
                     getenv("VUPDATE$PROXY")) != 0) {
        printf("PROBE-FAIL libcurl\n");
        return 1;
    }
    if ((rc = vu_portal_detail(&s, num, &json)) != VU_OK) {
        printf("PROBE-FAIL detail: %d %s\n", rc, s.err);
        return 1;
    }
    rc = vu_detail_parse(json, &d, err, sizeof err);
    free(json);
    if (rc != 0) {
        printf("PROBE-FAIL detail parse %d %s\n", rc, err);
        return 1;
    }
    printf("package %ld: %s, type %c, version %s, %d file%s; node OpenVMS %s\n", num,
           d.entry.kitname, d.entry.type, d.entry.ver, d.nfiles, d.nfiles == 1 ? "" : "s", os);
    for (f = 0; f < d.nfiles; f++) {
        const vu_file *vf = &d.files[f];
        char path[400], hex[33];
        unsigned long bytes = 0;
        FILE *out;
        const char *dlos = vu_entry_os_for(&d.entry, os);
        if (!vf->save_as[0] || strpbrk(vf->save_as, ":[]<>/\\")) {
            printf("PROBE-FAIL unusable file name\n");
            return 1;
        }
        snprintf(path, sizeof path, "%s%s", argv[2], vf->save_as);
        if (!(out = fopen(path, "wb"))) {
            printf("PROBE-FAIL cannot create %s\n", path);
            return 1;
        }
        rc = vu_portal_download(&s, vf->file_number, dlos, vf->save_as, out, &bytes);
        fclose(out);
        if (rc != VU_OK) {
            printf("PROBE-FAIL download (OS %s): %d %s\n", dlos, rc, s.err);
            return 1;
        }
        printf("file %s: %lu bytes", vf->save_as, bytes);
        if (vf->md5[0] && vu_md5_file(path, hex) == 0)
            printf(", MD5 %s", strcmp(hex, vf->md5) == 0 ? "matches" : "DIFFERS");
        printf("\n");
        {
            size_t l = strlen(vf->save_as);
            members m;
            int k, x;
            if (l > 4 && (strcmp(vf->save_as + l - 4, ".zip") == 0
                          || strcmp(vf->save_as + l - 4, ".ZIP") == 0)) {
                memset(&m, 0, sizeof m);
                m.dir = argv[2];
                x = vu_unzip(path, open_member, &m, err, sizeof err);
                printf("  ZIP: %d member%s%s%s\n", x, x == 1 ? "" : "s", x < 0 ? ": " : "",
                       x < 0 ? err : "");
                for (k = 0; k < m.n && k < 16; k++) {
                    char mp[400];
                    snprintf(mp, sizeof mp, "%s%s", argv[2], m.names[k]);
                    describe(mp, m.names[k]);
                }
            } else {
                describe(path, vf->save_as);
            }
        }
    }
    vu_session_end(&s);
    vu_http_cleanup();
    printf("PROBE-OK\n");
    return 0;
}
