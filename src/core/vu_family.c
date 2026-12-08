/* vu_family.c - see vu_family.h. vu_plan_add_family is in vu_plan.c, beside the
 * plan's own matching. */
#include "vu_family.h"
#include "vu_ver.h"
#include "cJSON.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void scopy(char *dst, size_t sz, const char *src)
{
    size_t l = src ? strlen(src) : 0;
    if (l >= sz)
        l = sz - 1;
    if (l)
        memcpy(dst, src, l);
    dst[l] = '\0';
}

static const char *jstr(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : NULL;
}

static int ieq(const char *a, const char *b)
{
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static int ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && ieq(s + n - m, suffix);
}

/* A file name VUPDATE will write: letters, digits, '_', '$', '-', one '.'. */
static int safe_name(const char *s)
{
    int dots = 0;
    if (!*s)
        return 0;
    for (; *s; s++) {
        if (*s == '.')
            dots++;
        else if (!isalnum((unsigned char)*s) && *s != '_' && *s != '$' && *s != '-')
            return 0;
    }
    return dots == 1;
}

/* The download URL must be this repo's own release download. */
static int url_ok(const char *url, const char *repo)
{
    static const char pre[] = "https://github.com/issinoho/";
    size_t lp = sizeof pre - 1, lr = strlen(repo);
    return strncmp(url, pre, lp) == 0 && strncmp(url + lp, repo, lr) == 0
           && strncmp(url + lp + lr, "/releases/download/", 19) == 0 && !strstr(url, "..")
           && strlen(url) < 256;
}

static void fail(char *err, size_t errsz, const char *what, const char *where)
{
    if (err && errsz)
        snprintf(err, errsz, "family feed: %s%s%s", what, where ? " in " : "", where ? where : "");
}

/* Count, then fill: pass 0 counts the rows, pass 1 writes them. */
static int walk(const cJSON *rels, int arch, vu_family *fam, int fill, size_t *n, char *err,
                size_t errsz)
{
    const char *base = arch == VU_ARCH_AXP ? "AXPVMS" : "X86VMS";
    const cJSON *repo;
    *n = 0;
    cJSON_ArrayForEach(repo, rels)
    {
        const cJSON *rel;
        const char *rname = repo->string;
        if (!rname || !*rname || strlen(rname) >= 48 || !cJSON_IsArray(repo)) {
            fail(err, errsz, "a repository's releases are not a list", rname);
            return -1;
        }
        cJSON_ArrayForEach(rel, repo)
        {
            const cJSON *assets = cJSON_GetObjectItemCaseSensitive(rel, "assets"), *a;
            const char *tag = jstr(rel, "tag_name"), *sums = "";
            if (!cJSON_IsObject(rel) || !tag || !cJSON_IsArray(assets)) {
                fail(err, errsz, "a release without tag_name or assets", rname);
                return -1;
            }
            cJSON_ArrayForEach(a, assets)
            {
                const char *an = jstr(a, "name"), *u = jstr(a, "browser_download_url");
                if (!an || !u) {
                    fail(err, errsz, "an asset without name or browser_download_url", rname);
                    return -1;
                }
                if (strcmp(an, "SHA256SUMS") == 0 && url_ok(u, rname))
                    sums = u;
            }
            cJSON_ArrayForEach(a, assets)
            {
                const char *an = jstr(a, "name"), *u = jstr(a, "browser_download_url");
                const cJSON *sz = cJSON_GetObjectItemCaseSensitive(a, "size");
                char stem[96], prod[48], ver[48];
                size_t sl, pl = strlen(VU_FAMILY_PRODUCER);
                if (!ends_with(an, ".PCSI") || strlen(an) >= sizeof stem || !safe_name(an))
                    continue;
                sl = strlen(an) - 5;
                memcpy(stem, an, sl);
                stem[sl] = '\0';
                /* ISSINOHO-<base>-...: this producer, this architecture. */
                if (strncmp(stem, VU_FAMILY_PRODUCER, pl) != 0 || stem[pl] != '-'
                    || strncmp(stem + pl + 1, base, 6) != 0 || stem[pl + 7] != '-')
                    continue;
                if (vu_kitname_decode(stem + pl + 1, prod, sizeof prod, ver, sizeof ver) != 1
                    || !prod[0] || !url_ok(u, rname))
                    continue;
                if (fill) {
                    vu_entry *e = &fam->cat.e[*n];
                    vu_famkit *k = &fam->k[*n];
                    const char *title = jstr(rel, "name"), *pub = jstr(rel, "published_at");
                    memset(e, 0, sizeof *e);
                    memset(k, 0, sizeof *k);
                    scopy(e->kitname, sizeof e->kitname, stem);
                    scopy(e->product, sizeof e->product, prod);
                    scopy(e->ver, sizeof e->ver, ver);
                    scopy(e->portal_ver, sizeof e->portal_ver, tag);
                    e->type = VU_T_FAMILY;
                    e->arch = arch;
                    e->package_number = -(long)(*n + 1);
                    if (pub && strlen(pub) >= 10) {
                        memcpy(e->release_date, pub, 10);
                        e->release_date[10] = '\0';
                    }
                    scopy(e->description, sizeof e->description, title);
                    scopy(k->repo, sizeof k->repo, rname);
                    scopy(k->tag, sizeof k->tag, tag);
                    scopy(k->file, sizeof k->file, an);
                    scopy(k->url, sizeof k->url, u);
                    scopy(k->sums_url, sizeof k->sums_url, sums);
                    k->size = cJSON_IsNumber(sz) ? (long)sz->valuedouble : 0;
                }
                (*n)++;
            }
        }
    }
    return 0;
}

int vu_family_parse(const char *json, int arch, vu_family *fam, char *err, size_t errsz)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *rels;
    size_t n = 0;
    int rc;
    memset(fam, 0, sizeof *fam);
    if (err && errsz)
        err[0] = '\0';
    if (!root) {
        fail(err, errsz, "not JSON", NULL);
        return -1;
    }
    rels = cJSON_GetObjectItemCaseSensitive(root, "releases");
    if (!cJSON_IsObject(root) || !cJSON_IsObject(rels)) {
        fail(err, errsz, "no \"releases\" object", NULL);
        cJSON_Delete(root);
        return -1;
    }
    rc = walk(rels, arch, fam, 0, &n, err, errsz);
    if (rc == 0) {
        fam->cat.e = (vu_entry *)calloc(n ? n : 1, sizeof *fam->cat.e);
        fam->k = (vu_famkit *)calloc(n ? n : 1, sizeof *fam->k);
        if (!fam->cat.e || !fam->k)
            rc = -2;
        else
            rc = walk(rels, arch, fam, 1, &fam->cat.n, err, errsz);
    }
    cJSON_Delete(root);
    if (rc != 0)
        vu_family_free(fam);
    return rc;
}

void vu_family_free(vu_family *fam)
{
    free(fam->cat.e);
    free(fam->k);
    memset(fam, 0, sizeof *fam);
}

size_t vu_family_products(const vu_family *fam)
{
    size_t i, j, n = 0;
    for (i = 0; i < fam->cat.n; i++) {
        for (j = 0; j < i; j++)
            if (ieq(fam->cat.e[j].product, fam->cat.e[i].product))
                break;
        if (j == i)
            n++;
    }
    return n;
}

const vu_famkit *vu_family_kit(const vu_family *fam, const vu_entry *e)
{
    long i = -e->package_number - 1;
    if (e->type != VU_T_FAMILY || i < 0 || (size_t)i >= fam->cat.n)
        return NULL;
    return &fam->k[i];
}

size_t vu_family_installed(const vu_inventory *inv)
{
    size_t i, n = 0;
    for (i = 0; i < inv->n; i++)
        if (ieq(inv->p[i].producer, VU_FAMILY_PRODUCER) && inv->p[i].kit != VU_KIT_PATCH)
            n++;
    return n;
}

int vu_sha256sums_find(const char *text, const char *file, char hex[65])
{
    const char *l = text;
    size_t fl = strlen(file);
    while (*l) {
        const char *e = strchr(l, '\n'), *p = l;
        size_t len = e ? (size_t)(e - l) : strlen(l), h = 0;
        while (h < 64 && p + h < l + len && isxdigit((unsigned char)p[h]))
            h++;
        if (h == 64 && p + 64 < l + len && p[64] == ' ') {
            const char *nm = p + 65;
            size_t nl;
            if (nm < l + len && (*nm == '*' || *nm == ' '))
                nm++;
            nl = (size_t)(l + len - nm);
            while (nl && (nm[nl - 1] == '\r' || nm[nl - 1] == ' '))
                nl--;
            if (nl == fl && strncmp(nm, file, fl) == 0) {
                for (h = 0; h < 64; h++)
                    hex[h] = (char)tolower((unsigned char)p[h]);
                hex[64] = '\0';
                return 1;
            }
        }
        l += len;
        if (*l == '\n')
            l++;
    }
    return 0;
}
