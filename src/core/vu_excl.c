/* vu_excl.c - see vu_excl.h. */
#include "vu_excl.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ieq(const char *a, const char *b)
{
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

int vu_name_matches(const char *product, const char *typed)
{
    const char *u;
    if (ieq(product, typed))
        return 1;
    return vu_is_os_patch_family(product) && (u = strchr(product, '_')) != NULL
           && ieq(u + 1, typed);
}

int vu_excl_name_ok(const char *name)
{
    size_t i;
    for (i = 0; name[i]; i++)
        if (!isalnum((unsigned char)name[i]) && name[i] != '_' && name[i] != '$'
            && name[i] != '-')
            return 0;
    return i > 0 && i < VU_XNAME;
}

static void upcopy(char *dst, const char *src, size_t sz)
{
    size_t i;
    for (i = 0; src[i] && i < sz - 1; i++)
        dst[i] = (char)toupper((unsigned char)src[i]);
    dst[i] = '\0';
}

static int grow(vu_excl_list *l)
{
    if (l->n == l->cap) {
        size_t nc = l->cap ? l->cap * 2 : 16;
        vu_excl *nx = (vu_excl *)realloc(l->x, nc * sizeof *nx);
        if (!nx)
            return -2;
        l->x = nx;
        l->cap = nc;
    }
    return 0;
}

/* A word of the file: printable, no blanks, shorter than sz. */
static int word_ok(const char *w, size_t sz)
{
    size_t i;
    for (i = 0; w[i]; i++)
        if (!isgraph((unsigned char)w[i]))
            return 0;
    return i > 0 && i < sz;
}

int vu_excl_parse(const char *text, vu_excl_list *l, int *badline)
{
    int lineno = 0;
    const char *p = text;
    *badline = 0;
    while (*p) {
        char line[256], w[5][64];
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        int nw;
        vu_excl x;
        lineno++;
        if (len >= sizeof line) {
            *badline = lineno;
            return -1;
        }
        memcpy(line, p, len);
        line[len] = '\0';
        p = e ? e + 1 : p + len;
        w[0][0] = w[1][0] = w[2][0] = w[3][0] = '\0';
        nw = sscanf(line, "%63s %63s %63s %63s %63s", w[0], w[1], w[2], w[3], w[4]);
        if (nw <= 0 || w[0][0] == '!')
            continue;
        memset(&x, 0, sizeof x);
        if (nw < 2 || nw > 4 || !vu_excl_name_ok(w[0])
            || (nw > 2 && !word_ok(w[2], sizeof x.when))
            || (nw > 3 && !word_ok(w[3], sizeof x.who))) {
            *badline = lineno;
            return -1;
        }
        if (ieq(w[1], "EXCLUDE"))
            x.how = VU_X_EXCLUDE;
        else if (ieq(w[1], "HOLD"))
            x.how = VU_X_HOLD;
        else {
            *badline = lineno;
            return -1;
        }
        upcopy(x.name, w[0], sizeof x.name);
        upcopy(x.when, w[2], sizeof x.when);
        upcopy(x.who, w[3], sizeof x.who);
        if (grow(l) != 0)
            return -2;
        l->x[l->n++] = x;
    }
    return 0;
}

void vu_excl_free(vu_excl_list *l)
{
    free(l->x);
    l->x = NULL;
    l->n = l->cap = 0;
}

int vu_excl_set(vu_excl_list *l, const char *name, int how, const char *when, const char *who)
{
    size_t i;
    vu_excl *x;
    if (!vu_excl_name_ok(name) || (how != VU_X_EXCLUDE && how != VU_X_HOLD))
        return -1;
    for (i = 0; i < l->n; i++) {
        x = &l->x[i];
        if (!ieq(x->name, name))
            continue;
        if (x->how == how)
            return 0;
        x->how = how;
        upcopy(x->when, when, sizeof x->when);
        upcopy(x->who, who, sizeof x->who);
        return 2;
    }
    if (grow(l) != 0)
        return -2;
    x = &l->x[l->n++];
    memset(x, 0, sizeof *x);
    upcopy(x->name, name, sizeof x->name);
    x->how = how;
    upcopy(x->when, when, sizeof x->when);
    upcopy(x->who, who, sizeof x->who);
    return 1;
}

int vu_excl_remove(vu_excl_list *l, const char *name)
{
    size_t i;
    for (i = 0; i < l->n; i++)
        if (ieq(l->x[i].name, name)) {
            memmove(&l->x[i], &l->x[i + 1], (l->n - i - 1) * sizeof *l->x);
            l->n--;
            return 1;
        }
    return 0;
}

size_t vu_excl_format(const vu_excl_list *l, char *buf, size_t sz)
{
    static const char head[] =
        "! VUPDATE exclusions: written by VUPDATE EXCLUDE and INCLUDE (D29).\n"
        "! product  EXCLUDE (never offered) or HOLD (no update; patches offered)  date  user\n";
    size_t need = 0, i;
    char line[128];
    if (sz)
        buf[0] = '\0';
    need = strlen(head);
    if (need < sz)
        strcpy(buf, head);
    for (i = 0; i < l->n; i++) {
        const vu_excl *x = &l->x[i];
        int n = snprintf(line, sizeof line, "%-24s %-7s %s %s\n", x->name,
                         x->how == VU_X_HOLD ? "HOLD" : "EXCLUDE",
                         x->when[0] ? x->when : "-", x->who[0] ? x->who : "-");
        if (n < 0)
            continue;
        if (need + (size_t)n < sz)
            strcpy(buf + need, line);
        need += (size_t)n;
    }
    return need;
}

const vu_excl *vu_excl_find(const vu_excl_list *l, const char *product)
{
    size_t i;
    if (!l)
        return NULL;
    for (i = 0; i < l->n; i++)
        if (vu_name_matches(product, l->x[i].name))
            return &l->x[i];
    return NULL;
}

int vu_excl_blocks(const vu_excl_list *l, const vu_entry *e)
{
    const vu_excl *x = vu_excl_find(l, e->product);
    if (!x)
        return VU_X_NONE;
    /* A layered product's ECO (PERFMGMT V3.1-1ECO1) is a patch for the held
     * version; an OpenVMS patch family's next kit is a newer version of it. */
    if (x->how == VU_X_HOLD && e->type == VU_T_PATCH && !vu_is_os_patch_family(e->product))
        return VU_X_NONE;
    return x->how;
}

size_t vu_plan_exclude(vu_plan *pl, const vu_excl_list *l)
{
    size_t i, n = 0;
    for (i = 0; i < pl->n; i++) {
        vu_finding *f = &pl->f[i];
        int how;
        f->excluded = VU_X_NONE;
        if (!f->entry || !(f->kind == VU_F_UPDATE || f->kind == VU_F_PATCH
                           || f->kind == VU_F_OSUPGRADE))
            continue;
        how = vu_excl_blocks(l, f->entry);
        if (how != VU_X_NONE) {
            f->excluded = how;
            n++;
        }
    }
    return n;
}

int vu_install_command(const char *product, const char *producer, const char *base,
                       const char *source, int flags, char *buf, size_t sz)
{
    int n = snprintf(buf, sz,
                     "PRODUCT INSTALL %s /PRODUCER=%s /BASE_SYSTEM=%s /SOURCE=%s%s "
                     "/OPTIONS=(%sNOCONFIRM)",
                     product, producer, base, source,
                     (flags & VU_IC_PATCH) ? " /SAVE_RECOVERY_DATA" : "",
                     (flags & VU_IC_UNSIGNED) ? "" : "SIGNED_KIT,");
    return n < 0 || (size_t)n >= sz ? -1 : 0;
}

static void copy(char *dst, const char *src, size_t len, size_t sz)
{
    if (len >= sz)
        len = sz - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

int vu_entry_kit_expect(const vu_entry *e, const vu_product *installed, int arch,
                        char *producer, size_t prodsz, char *base, size_t basesz)
{
    static const char *const vend[] = {"VSI", "HP", "HPE", "DEC", "CPQ", "ISSINOHO", NULL};
    static const char *const bases[] = {"X86VMS", "I64VMS", "AXPVMS", NULL};
    const char *s = e->kitname, *d;
    int got_prod = 0, got_base = 0, i;
    d = strchr(s, '-');
    for (i = 0; d && vend[i]; i++)
        if ((size_t)(d - s) == strlen(vend[i]) && strncmp(s, vend[i], (size_t)(d - s)) == 0) {
            copy(producer, s, (size_t)(d - s), prodsz);
            got_prod = 1;
            s = d + 1;
            d = strchr(s, '-');
            break;
        }
    for (i = 0; d && bases[i]; i++)
        if ((size_t)(d - s) == strlen(bases[i]) && strncmp(s, bases[i], (size_t)(d - s)) == 0) {
            copy(base, s, (size_t)(d - s), basesz);
            got_base = 1;
            break;
        }
    if (!got_prod) {
        const char *p = installed && installed->producer[0] ? installed->producer : "VSI";
        copy(producer, p, strlen(p), prodsz);
    }
    if (!got_base) {
        const char *b = arch == VU_ARCH_AXP ? "AXPVMS" : arch == VU_ARCH_I64 ? "I64VMS" : "X86VMS";
        copy(base, b, strlen(b), basesz);
    }
    return got_prod && got_base;
}
