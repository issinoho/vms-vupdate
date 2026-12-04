/* vu_lic.c - see vu_lic.h. */
#include "vu_lic.h"
#include "vl_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The licence in force for product/producer: -2 none active, -1 one without an end
 * date, else the latest end date; *at gets its index (or -1). */
static long best_term(const vl_db *db, const char *product, const char *producer, int *at)
{
    long best = -2;
    int i;
    *at = -1;
    for (i = 0; i < db->n; i++) {
        const vl_lic *l = &db->l[i];
        long t;
        if (!vl_lic_active(l) || vl_lic_extinct(l) || vl_strcasecmp(l->product, product) != 0
            || vl_strcasecmp(l->producer, producer) != 0)
            continue;
        t = vl_lic_term_days(l);
        if (t < 0) {
            *at = i;
            return -1;
        }
        if (t > best) {
            best = t;
            *at = i;
        }
    }
    return best;
}

int vu_lic_ending(const vl_db *db, long today, int within, int *idx, int max)
{
    int i, k, n = 0;
    for (i = 0; i < db->n; i++) {
        const vl_lic *l = &db->l[i];
        int at, dup = 0;
        long t;
        if (!vl_lic_active(l) || vl_lic_extinct(l))
            continue;
        t = best_term(db, l->product, l->producer, &at);
        if (t < 0 || at != i || t > today + within)
            continue;
        for (k = 0; k < n; k++)
            if (idx[k] == i)
                dup = 1;
        if (dup || n == max)
            continue;
        /* Insert sorted by end date. */
        for (k = n; k > 0 && vl_lic_term_days(&db->l[idx[k - 1]]) > t; k--)
            idx[k] = idx[k - 1];
        idx[k] = i;
        n++;
    }
    return n;
}

void vu_lic_date(long days, char *buf, size_t sz)
{
    static const char *const mon[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                      "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    /* Civil date from days since 1970-01-01 (proleptic Gregorian). */
    long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1;
    long m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2)
        y++;
    snprintf(buf, sz, "%ld-%s-%ld", d, mon[m - 1], y);
}

size_t vu_bundle_summary(const vl_pak *paks, int n, char *buf, size_t sz)
{
    size_t need = 0;
    int i;
    char line[200], date[16];
    if (sz)
        buf[0] = '\0';
    for (i = 0; i < n; i++) {
        long d;
        int len;
        if (paks[i].term[0] && vl_parse_date(paks[i].term, &d))
            vu_lic_date(d, date, sizeof date);
        else
            strcpy(date, "-");
        len = snprintf(line, sizeof line, "%s %s %s\n", paks[i].product,
                       paks[i].producer[0] ? paks[i].producer : "-", date);
        if (len < 0)
            continue;
        if (need + (size_t)len < sz)
            strcpy(buf + need, line);
        need += (size_t)len;
    }
    return need;
}

int vu_bundle_parse(const char *text, vu_bpak *out, int max)
{
    int n = 0;
    const char *p = text;
    while (*p) {
        char line[256], prod[VL_F], prd[VL_F], date[32];
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len >= sizeof line)
            return -1;
        memcpy(line, p, len);
        line[len] = '\0';
        p = e ? e + 1 : p + len;
        if (!line[0] || line[0] == '!')
            continue; /* a comment: a bundle that couldn't be read says why */
        if (sscanf(line, "%63s %63s %31s", prod, prd, date) != 3)
            return -1;
        if (n == max)
            break;
        vl_strlcpy(out[n].product, prod, sizeof out[n].product);
        vl_strlcpy(out[n].producer, prd, sizeof out[n].producer);
        if (strcmp(date, "-") == 0)
            out[n].term = -1;
        else if (!vl_parse_date(date, &out[n].term))
            return -1;
        n++;
    }
    return n;
}

void vu_bundle_compare(const vu_bpak *b, int n, const vl_db *db, long today, int *extends,
                       int *adds, long *latest)
{
    int i, at;
    *extends = *adds = 0;
    *latest = -1;
    for (i = 0; i < n; i++) {
        long have;
        if (b[i].term >= 0 && b[i].term < today)
            continue; /* an old bundle's licence, ended already */
        have = best_term(db, b[i].product, b[i].producer, &at);
        if (b[i].term > *latest)
            *latest = b[i].term;
        if (have == -2)
            (*adds)++;
        else if (have >= 0 && (b[i].term < 0 || b[i].term > have))
            (*extends)++;
    }
}
