/* test_core.c - unit tests for src/core, run on Linux (make test) and on the
 * nodes (@build_vms TEST). Fixtures are read from tests/data/; files in
 * tests/data/real/ (git-ignored: real portal replies) add checks when present. */
#include "vu_auth.h"
#include "vu_cat.h"
#include "vu_excl.h"
#include "vu_family.h"
#include "vu_lic.h"
#include "vl_util.h"
#include "vu_pcsi.h"
#include "vu_plan.h"
#include "vu_report.h"
#include "vu_ver.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;

#define CHECK(c)                                                                         \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(c)) {                                                                      \
            fails++;                                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                          \
        }                                                                                \
    } while (0)

#define CHECK_STR(a, b)                                                                  \
    do {                                                                                 \
        checks++;                                                                        \
        if (strcmp((a), (b)) != 0) {                                                     \
            fails++;                                                                     \
            printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b));      \
        }                                                                                \
    } while (0)

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "r");
    char *buf;
    size_t n = 0, cap = 65536, r;
    if (!f)
        return NULL;
    buf = (char *)malloc(cap + 1);
    while (buf && (r = fread(buf + n, 1, cap - n, f)) > 0) {
        n += r;
        if (n == cap) {
            char *nb = (char *)realloc(buf, cap * 2 + 1);
            if (!nb) {
                free(buf);
                buf = NULL;
                break;
            }
            buf = nb;
            cap *= 2;
        }
    }
    fclose(f);
    if (buf)
        buf[n] = '\0';
    return buf;
}

static char *need(const char *path)
{
    char *s = slurp(path);
    if (!s) {
        printf("FAIL cannot read %s\n", path);
        fails++;
    }
    return s;
}

static void test_ver(void)
{
    CHECK(vu_ver_cmp("V9.2", "V9.2-0") == 0);
    CHECK(vu_ver_cmp("V13.0-3", "V13.0-03") == 0);
    CHECK(vu_ver_cmp("V2.4-62", "V2.4-68") < 0);
    CHECK(vu_ver_cmp("V5.3-5H", "V5.3-5H-1") < 0);
    CHECK(vu_ver_cmp("V9.0-28", "V9.0-28D") < 0);
    CHECK(vu_ver_cmp("V10.1-3U1", "V10.1-4") < 0);
    CHECK(vu_ver_cmp("A3.10-0RELEASE008", "V3.10-10") < 0);
    CHECK(vu_ver_cmp("V8.4-2L2", "V8.4-2L1") > 0);
    CHECK(vu_ver_cmp("E9.2-4", "V9.2-3") > 0);
    CHECK(vu_ver_cmp("V10.0", "V9.0") > 0);
    CHECK(vu_ver_cmp("V2.8-0E1", "V2.8-1") < 0);
    CHECK(vu_ver_cmp("A10.1-3_250403", "A10.1-3_250403") == 0);
    CHECK(vu_ver_is_release("V1.0"));
    CHECK(!vu_ver_is_release("A10.1-3"));
    CHECK(!vu_ver_is_release("E9.2-4"));
    CHECK(!vu_ver_is_release("T0.2-2"));
}

static void dec(const char *kit, int rc, const char *prod, const char *ver)
{
    char p[64], v[64];
    int r = vu_kitname_decode(kit, p, sizeof p, v, sizeof v);
    checks++;
    if (r != rc || strcmp(p, prod) != 0 || strcmp(v, ver) != 0) {
        fails++;
        printf("FAIL decode %s -> %d \"%s\" \"%s\" (want %d \"%s\" \"%s\")\n", kit, r, p, v, rc,
               prod, ver);
    }
}

static void test_decode(void)
{
    dec("VSI-X86VMS-X86ASM-A1001-3_250403-1", 1, "X86ASM", "A10.1-3_250403");
    dec("X86VMS-GIT-V2.44-1B-1", 1, "GIT", "V2.44-1B");
    dec("VMS842L2A_SYS-V0500", 1, "VMS842L2A_SYS", "V5.0");
    dec("VMS842L2A_RTL-V1000", 1, "VMS842L2A_RTL", "V10.0");
    dec("X86VMS-PERFMGMT-V0301-1-ECO1", 1, "PERFMGMT", "V3.1-1ECO1");
    dec("X86VMS-ANT-V0110-14A-1", 1, "ANT", "V1.10-14A");
    dec("VSI-X86VMS-VMSI18N-V0902--1", 1, "VMSI18N", "V9.2");
    dec("X86VMS-OPENVMS-V0902-3", 1, "OPENVMS", "V9.2-3");
    dec("X86VMS-OPENVMS-E0902-4", 1, "OPENVMS", "E9.2-4");
    dec("AXPVMS-OPENVMS-V0804-2L2", 1, "OPENVMS", "V8.4-2L2");
    dec("X86VMS-ENTERPRISE-DIRECTORY-V0509-1", 1, "ENTERPRISE-DIRECTORY", "V5.9-1");
    dec("VSI-X86VMS-STUNNEL-V0556-0BA-1", 1, "STUNNEL", "V5.56-0BA");
    dec("X86VMS_CONSOLEMGR-V0301", 1, "CONSOLEMGR", "V3.1");
    dec("VMS923X_TIMEZONE-V0100-4", 1, "VMS923X_TIMEZONE", "V1.0"); /* -4: PCSI kit type */
    dec("VMS842L2A_TIMEZONE-V0100-4", 1, "VMS842L2A_TIMEZONE", "V1.0");
    dec("AXPVMS-OPENSSH-V0909A-2-1", 2, "OPENSSH", "");
    dec("AMBASSADOR_26_X86", 0, "AMBASSADOR_26_X86", "");
    dec("VSI$SUPPORT", 0, "VSI$SUPPORT", "");
}

static void test_pcsi(void)
{
    vu_inventory inv;
    const vu_product *p;
    char *t = need("tests/data/pss_axp.txt");
    if (!t)
        return;
    CHECK(vu_pcsi_parse(t, &inv) == 0);
    p = vu_inventory_find(&inv, "OPENSSH");
    CHECK(p != NULL);
    if (p) {
        CHECK_STR(p->producer, "VSI");
        CHECK_STR(p->base, "AXPVMS");
        CHECK_STR(p->ver, "V9.9-2A");
        CHECK(p->kit == VU_KIT_FULL);
    }
    p = vu_inventory_find(&inv, "OPENVMS");
    CHECK(p && p->kit == VU_KIT_PLATFORM && strcmp(p->ver, "V8.4-2L2") == 0);
    p = vu_inventory_find(&inv, "VMS");
    CHECK(p && p->kit == VU_KIT_OS);
    /* Applied patches come from the MAINTENANCE column. */
    p = vu_inventory_find(&inv, "VMS842L2A_RTL");
    CHECK(p && p->kit == VU_KIT_PATCH && p->maintenance && strcmp(p->ver, "V10.0") == 0);
    CHECK(vu_inventory_find(&inv, "VMS842L2A_NOTARY") != NULL);
    CHECK(vu_inventory_find(&inv, "VMS842L2A_DPML") != NULL);
    CHECK(vu_inventory_find(&inv, "VMS842L2A_SYS") == NULL);
    CHECK(inv.n == 33 + 3);
    vu_inventory_free(&inv);
    free(t);

    t = need("tests/data/pss_x86.txt");
    if (!t)
        return;
    CHECK(vu_pcsi_parse(t, &inv) == 0);
    p = vu_inventory_find(&inv, "X86ASM");
    CHECK(p && strcmp(p->ver, "A10.1-3_250403") == 0);
    p = vu_inventory_find(&inv, "OPENVMS");
    CHECK(p && strcmp(p->ver, "E9.2-4") == 0);
    vu_inventory_free(&inv);
    free(t);

    CHECK(vu_pcsi_parse("no table here\n", &inv) == -1);
    vu_inventory_free(&inv);
}

static void test_cat(void)
{
    vu_catalog cat;
    vu_detail d;
    char err[256];
    size_t i;
    int found = 0;
    char *t = need("tests/data/cat_axp.json");
    if (!t)
        return;
    CHECK(vu_catalog_parse(t, &cat, err, sizeof err) == 0);
    CHECK(cat.n == 26);
    for (i = 0; i < cat.n; i++) {
        const vu_entry *e = &cat.e[i];
        if (strcmp(e->kitname, "VMS842L2A_SYS-V0500") == 0) {
            found = 1;
            CHECK(e->type == 'E');
            CHECK(e->arch == VU_ARCH_AXP);
            CHECK(e->nminos == 1 && strcmp(e->minos[0], "V8.4-2L2") == 0);
            CHECK(e->package_number == 1814);
            CHECK_STR(e->product, "VMS842L2A_SYS");
            CHECK_STR(e->ver, "V5.0");
        }
        if (strcmp(e->kitname, "AXPVMS-OPENSSH-V0909A-2-1") == 0)
            CHECK_STR(e->ver, "V9.9-2A"); /* from the portal version field */
    }
    CHECK(found);
    vu_catalog_free(&cat);
    free(t);

    CHECK(vu_catalog_parse("{\"reason\":\"'sysarch' is a required property\",\"success\":false}",
                           &cat, err, sizeof err) == -3);
    CHECK(strstr(err, "sysarch") != NULL);
    CHECK(vu_catalog_parse("<html>", &cat, err, sizeof err) == -1);
    /* Shown versions follow the portal's zero padding, which the name can't give. */
    CHECK(vu_catalog_parse("[{\"name\":\"X86VMS-PERL540-V0540-02\",\"version\":\"V5.40-2\","
                           "\"type\":\"O\",\"minos\":\"V9.2-2\",\"sysarch\":[\"X86\"]},"
                           "{\"name\":\"X86VMS-COBOL-V0305-02\",\"version\":\"V3.5-02\","
                           "\"type\":\"O\",\"minos\":\"V9.2-2\",\"sysarch\":[\"X86\"]},"
                           "{\"name\":\"X86VMS-GIT-V2.44-1B-1\",\"version\":\"V2.44-1\","
                           "\"type\":\"O\",\"minos\":\"V9.2-2\",\"sysarch\":[\"X86\"]}]",
                           &cat, err, sizeof err) == 0);
    CHECK(cat.n == 3);
    if (cat.n == 3) {
        CHECK_STR(cat.e[0].ver, "V5.40-2");
        CHECK_STR(cat.e[1].ver, "V3.5-02");
        CHECK_STR(cat.e[2].ver, "V2.44-1B"); /* disagree: the name wins */
    }
    vu_catalog_free(&cat);

    t = need("tests/data/det_update.json");
    if (t) {
        CHECK(vu_detail_parse(t, &d, err, sizeof err) == 0);
        CHECK_STR(d.entry.kitname, "VMS923X_UPDATE-V0300");
        CHECK(d.restart_required == 1);
        CHECK(d.nprereq == 1 && strcmp(d.prereq[0].kitname, "VMS923X_PCSI-V0100") == 0);
        CHECK(d.prereq[0].order == 1 && d.prereq[0].package_number == 1502);
        CHECK(d.nfiles == 1 && d.files[0].size == 52252372 && d.files[0].md5[0] != '\0');
        CHECK(d.entry.nminos == 1);
        CHECK(!d.security);
        free(t);
    }
    t = need("tests/data/det_security.json");
    if (t) {
        CHECK(vu_detail_parse(t, &d, err, sizeof err) == 0);
        CHECK(d.security);
        CHECK(d.restart_required == 0);
        CHECK(d.nprereq == 2 && d.prereq[1].order == 2);
        CHECK(d.entry.nminos == 2);
        free(t);
    }
}

static const vu_finding *find(const vu_plan *pl, vu_find_t k, const char *name)
{
    size_t i;
    for (i = 0; i < pl->n; i++) {
        const vu_finding *f = &pl->f[i];
        const char *n = f->installed ? f->installed->name : f->entry->product;
        if (f->kind == k && strcmp(n, name) == 0)
            return f;
    }
    return NULL;
}

static void test_plan_axp(void)
{
    vu_inventory inv;
    vu_catalog cat;
    vu_plan pl;
    const vu_finding *f;
    char *a = need("tests/data/pss_axp.txt"), *b = need("tests/data/cat_axp.json");
    if (!a || !b)
        return;
    vu_pcsi_parse(a, &inv);
    vu_catalog_parse(b, &cat, NULL, 0);
    CHECK(vu_plan_build(&inv, &cat, "V8.4-2L2", VU_ARCH_AXP, 0, &pl) == 0);

    /* SYS: V5.0 offered, V4.0 superseded; L1 kits never. */
    f = find(&pl, VU_F_PATCH, "VMS842L2A_SYS");
    CHECK(f && strcmp(f->entry->ver, "V5.0") == 0 && f->installed == NULL);
    CHECK(find(&pl, VU_F_PATCH, "VMS842L1A_SYS") == NULL);
    CHECK(find(&pl, VU_F_PATCH, "VMS842L2A_BACKUP") != NULL);
    /* Installed patches at the newest level are not offered. */
    CHECK(find(&pl, VU_F_PATCH, "VMS842L2A_RTL") == NULL);
    CHECK(find(&pl, VU_F_PATCH, "VMS842L2A_DPML") == NULL);
    CHECK(find(&pl, VU_F_PATCH, "VMS842L2A_NOTARY") == NULL);
    /* Installed SSL3 V3.0-22 is the newest. CURL V8.0-1A -> V8.13. */
    CHECK(find(&pl, VU_F_CURRENT, "SSL3") != NULL);
    f = find(&pl, VU_F_UPDATE, "CURL");
    CHECK(f && strcmp(f->entry->ver, "V8.13-0") == 0);
    /* OPENSSH V9.9-2A installed; V9.9-2B and V9.9-2C exist. */
    f = find(&pl, VU_F_UPDATE, "OPENSSH");
    CHECK(f && strcmp(f->entry->ver, "V9.9-2C") == 0);
    /* OS: V8.4-2L2 is the newest Alpha release. */
    CHECK(find(&pl, VU_F_OSUPGRADE, "OPENVMS") == NULL);
    CHECK(find(&pl, VU_F_CURRENT, "OPENVMS") != NULL);
    /* Not VSI: ignored. VSI but not in the catalogue: listed. */
    CHECK(find(&pl, VU_F_NOTINCAT, "BESZEL") == NULL);
    CHECK(find(&pl, VU_F_NOTINCAT, "DECSET") != NULL);
    /* The Oper System product VMS: not reported (OPENVMS stands for the OS). */
    CHECK(find(&pl, VU_F_NOTINCAT, "VMS") == NULL && find(&pl, VU_F_CURRENT, "VMS") == NULL);
    /* Ordering: patches before updates before current. */
    CHECK(pl.n > 2 && pl.f[0].kind == VU_F_PATCH);
    vu_plan_free(&pl);
    vu_catalog_free(&cat);
    vu_inventory_free(&inv);
    free(a);
    free(b);
}

static void test_plan_x86(void)
{
    vu_inventory inv;
    vu_catalog cat;
    vu_plan pl;
    const vu_finding *f;
    char *a = need("tests/data/pss_x86.txt"), *b = need("tests/data/cat_x86.json");
    if (!a || !b)
        return;
    vu_pcsi_parse(a, &inv);
    vu_catalog_parse(b, &cat, NULL, 0);
    CHECK(vu_plan_build(&inv, &cat, "E9.2-4", VU_ARCH_X86, 0, &pl) == 0);
    /* V9.2-3 patches don't apply to E9.2-4. */
    CHECK(find(&pl, VU_F_PATCH, "VMS923X_UPDATE") == NULL);
    CHECK(find(&pl, VU_F_PATCH, "VMS923X_DCL") == NULL);
    /* PERFMGMT ECO: product not installed, so not offered. */
    CHECK(find(&pl, VU_F_PATCH, "PERFMGMT") == NULL);
    f = find(&pl, VU_F_UPDATE, "APACHEWS");
    CHECK(f && strcmp(f->entry->ver, "V2.4-68") == 0);
    /* LUA V5.3-5H: the portal's "V5.3-5H-1" is the kit revision, not newer. */
    CHECK(find(&pl, VU_F_CURRENT, "LUA") != NULL);
    /* Name decoding makes X86ASM A10.1-3_250403 equal; V10.1-4 is the update. */
    f = find(&pl, VU_F_UPDATE, "X86ASM");
    CHECK(f && strcmp(f->entry->ver, "V10.1-4") == 0);
    /* CXX: release V10.1-4 offered, field-test A10.1-3_250618 not. */
    f = find(&pl, VU_F_UPDATE, "CXX");
    CHECK(f && strcmp(f->entry->ver, "V10.1-4") == 0);
    CHECK(find(&pl, VU_F_CURRENT, "VMSI18N") != NULL);
    CHECK(find(&pl, VU_F_CURRENT, "OPENSSH") != NULL);
    /* E9.2-4 node: the E9.2-4 kit is the one installed. */
    CHECK(find(&pl, VU_F_OSUPGRADE, "OPENVMS") == NULL);
    vu_plan_free(&pl);

    /* Same inventory on V9.2-3: the patches and the OS kit apply. */
    CHECK(vu_plan_build(&inv, &cat, "V9.2-3", VU_ARCH_X86, 0, &pl) == 0);
    CHECK(find(&pl, VU_F_PATCH, "VMS923X_UPDATE") != NULL);
    CHECK(find(&pl, VU_F_PATCH, "VMS923X_DCL") != NULL);
    vu_plan_free(&pl);
    {
        /* Detail merge: with the full minos list the V9.2-3 UPDATE kit stays off a
         * V9.2-2 node, and DCL V4.0 (minos V9.2-2, V9.2-3) is on it. */
        char *dj = need("tests/data/det_security.json");
        vu_detail d;
        size_t k;
        if (dj && vu_detail_parse(dj, &d, NULL, 0) == 0) {
            for (k = 0; k < cat.n; k++)
                if (cat.e[k].package_number == d.entry.package_number)
                    vu_entry_set_minos(&cat.e[k], &d);
            CHECK(vu_plan_build(&inv, &cat, "V9.2-3", VU_ARCH_X86, 0, &pl) == 0);
            CHECK(find(&pl, VU_F_PATCH, "VMS923X_DCL") != NULL);
            vu_plan_free(&pl);
        }
        free(dj);
    }
    vu_catalog_free(&cat);
    vu_inventory_free(&inv);
    free(a);
    free(b);
}

static void test_applies(void)
{
    vu_entry e;
    memset(&e, 0, sizeof e);
    e.type = 'O';
    e.arch = VU_ARCH_X86;
    e.nminos = 1;
    strcpy(e.minos[0], "V9.2-3");
    CHECK(vu_entry_applies(&e, "V9.2-3", VU_ARCH_X86));
    CHECK(vu_entry_applies(&e, "E9.2-4", VU_ARCH_X86));
    CHECK(!vu_entry_applies(&e, "V9.2-2", VU_ARCH_X86));
    CHECK(!vu_entry_applies(&e, "V9.2-3", VU_ARCH_AXP));
    strcpy(e.minos[0], "windows");
    CHECK(!vu_entry_applies(&e, "V9.2-3", VU_ARCH_X86));
    CHECK(vu_is_os_patch_family("VMS842L2A_SYS"));
    CHECK(vu_is_os_patch_family("VMS923X_UPDATE"));
    CHECK(!vu_is_os_patch_family("PERFMGMT"));
    CHECK(!vu_is_os_patch_family("VMSI18N"));
    {
        char b[16];
        CHECK(vu_patch_family_os("VMS923X_UPDATE", b, sizeof b) && strcmp(b, "V9.2-3") == 0);
        CHECK(vu_patch_family_os("VMS842L2A_SYS", b, sizeof b) && strcmp(b, "V8.4-2L2") == 0);
        CHECK(!vu_patch_family_os("PERFMGMT", b, sizeof b));
    }
    /* A patch whose catalogue row names an earlier minos may also cover this
     * release: fetch its detail. Not V9.1 kits on 9.2. */
    e.type = 'E';
    strcpy(e.minos[0], "V9.2-2");
    strcpy(e.product, "SOMEPATCH");
    CHECK(vu_patch_needs_detail(&e, "V9.2-3"));
    CHECK(!vu_patch_needs_detail(&e, "V9.2-2"));
    strcpy(e.minos[0], "V9.1");
    CHECK(!vu_patch_needs_detail(&e, "V9.2-3"));
    /* VMS923X kits list V9.2-2 first and apply to V9.2-3 by their name. */
    strcpy(e.minos[0], "V9.2-2");
    strcpy(e.product, "VMS923X_SORT");
    CHECK(!vu_patch_needs_detail(&e, "V9.2-3"));
    CHECK(vu_entry_applies(&e, "V9.2-3", 0));
    /* A kit made for an earlier release never applies, whatever the portal lists
     * (D26: VMS922X_UPDATE V1.0 listed for V9.2-3). */
    strcpy(e.product, "VMS922X_UPDATE");
    e.nminos = 2;
    strcpy(e.minos[1], "V9.2-3");
    CHECK(!vu_patch_needs_detail(&e, "V9.2-3"));
    CHECK(!vu_entry_applies(&e, "V9.2-3", 0));
    CHECK(vu_entry_applies(&e, "V9.2-2", 0));
    e.nminos = 1;
    strcpy(e.minos[0], "V8.4-2L1");
    strcpy(e.product, "VMS842L1A_SYS");
    CHECK(!vu_patch_needs_detail(&e, "V8.4-2L2"));
    CHECK(!vu_entry_applies(&e, "V8.4-2L2", 0));
    /* L2A kits list L1 as well: they still apply there. */
    strcpy(e.product, "VMS842L2A_DCL");
    e.nminos = 2;
    strcpy(e.minos[1], "V8.4-2L2");
    CHECK(vu_entry_applies(&e, "V8.4-2L1", 0));
    CHECK(vu_entry_applies(&e, "V8.4-2L2", 0));
    e.nminos = 1;
}

static void test_os_for(void)
{
    vu_entry e;
    memset(&e, 0, sizeof e);
    e.type = 'O';
    e.nminos = 1;
    strcpy(e.minos[0], "V9.2-3");
    CHECK_STR(vu_entry_os_for(&e, "E9.2-4"), "V9.2-3");
    CHECK_STR(vu_entry_os_for(&e, "V9.2-3"), "V9.2-3");
    e.nminos = 3;
    strcpy(e.minos[0], "V9.2-2");
    strcpy(e.minos[1], "windows");
    strcpy(e.minos[2], "V9.2-3");
    CHECK_STR(vu_entry_os_for(&e, "E9.2-4"), "V9.2-3");
    CHECK_STR(vu_entry_os_for(&e, "V9.2-2"), "V9.2-2");
    e.nminos = 2;
    strcpy(e.minos[0], "V8.4-2L1");
    strcpy(e.minos[1], "V8.4-2L2");
    CHECK_STR(vu_entry_os_for(&e, "V8.4-2L2"), "V8.4-2L2");
    e.nminos = 0;
    CHECK_STR(vu_entry_os_for(&e, "E9.2-4"), "E9.2-4");
}

static void test_order(void)
{
    const char *items[] = { "UPDATE-V0300", "DCL-V0400", "PCSI-V0100", "UPDATE-V0200" };
    const char *p0[] = { "PCSI-V0100" };
    const char *p1[] = { "UPDATE-V0200", "PCSI-V0100" };
    const char *const *pre[4];
    int np[4] = { 1, 2, 0, 0 };
    size_t order[4];
    const char *cyc_items[] = { "A", "B" };
    const char *ca[] = { "B" }, *cb[] = { "A" };
    const char *const *cpre[2];
    int cnp[2] = { 1, 1 };
    pre[0] = p0;
    pre[1] = p1;
    pre[2] = NULL;
    pre[3] = NULL;
    CHECK(vu_install_order(4, items, np, pre, order) == 0);
    /* PCSI first, then UPDATE-V0300 (its only prereq done), then UPDATE-V0200, DCL. */
    CHECK(order[0] == 2 && order[1] == 0 && order[2] == 3 && order[3] == 1);
    cpre[0] = ca;
    cpre[1] = cb;
    CHECK(vu_install_order(2, cyc_items, cnp, cpre, order) == -1);
    CHECK(order[0] == 0 && order[1] == 1);
}

static void test_auth(void)
{
    char b[256];
    vu_token t;
    CHECK(vu_form_escape("a.b-c_d*", b, sizeof b) == 8);
    CHECK_STR(b, "a.b-c_d*");
    CHECK(vu_form_escape("user@example.com", b, sizeof b) > 0);
    CHECK_STR(b, "user%40example.com");
    CHECK(vu_form_escape("p&w=d +%", b, sizeof b) > 0);
    CHECK_STR(b, "p%26w%3Dd%20%2B%25");
    CHECK(vu_form_escape("\xc3\xa9", b, sizeof b) > 0); /* UTF-8 e-acute */
    CHECK_STR(b, "%C3%A9");
    CHECK(vu_form_escape("abcd", b, 4) == -1);
    CHECK(vu_form_escape("abc", b, 4) == 3);
    CHECK(vu_token_body("u@x.org", "a&b", b, sizeof b) > 0);
    CHECK_STR(b, "client_id=sp&grant_type=password&username=u%40x.org&password=a%26b");
    CHECK(vu_token_body("u@x.org", "a&b", b, 40) == -1);

    CHECK(vu_token_parse("{\"access_token\":\"eyJ.x.y\",\"expires_in\":180,"
                         "\"token_type\":\"Bearer\"}", &t) == 0);
    CHECK_STR(t.access, "eyJ.x.y");
    CHECK(t.expires_in == 180);
    CHECK(vu_token_parse("{\"error\":\"invalid_grant\",\"error_description\":"
                         "\"Invalid user credentials\"}", &t) == -3);
    CHECK_STR(t.error, "Invalid user credentials");
    CHECK(t.access[0] == '\0');
    CHECK(vu_token_parse("{\"error\":\"unauthorized_client\"}", &t) == -3);
    CHECK_STR(t.error, "unauthorized_client");
    CHECK(vu_token_parse("<html>bad gateway</html>", &t) == -1);
    CHECK(vu_token_parse("{\"x\":1}", &t) == -1);
}

static void test_kitfiles(void)
{
    char pr[32], ba[16], pd[48];
    vu_inventory inv;
    char *a = need("tests/data/pss_axp.txt");
    CHECK(vu_kitfile_kind("VSI-AXPVMS-VMS842L2A_SYS-V0500--4.PCSI$COMPRESSED") == VU_KF_COMPRESSED);
    CHECK(vu_kitfile_kind("vsi-axpvms-vms842l2a_sys-v0500--4.pcsi$compressed_esw;1") == VU_KF_MANIFEST);
    CHECK(vu_kitfile_kind("VSI-X86VMS-COBOL-V0305-02-1.PCSI") == VU_KF_PCSI);
    CHECK(vu_kitfile_kind("VSI-X86VMS-COBOL-V0305-02-1.PCSI_ESW") == VU_KF_MANIFEST);
    CHECK(vu_kitfile_kind("VSI-AXPVMS-VMS842L2A_TIMEZONE-V0100--4.PCSI$COMPRESSED_VNC") == VU_KF_MANIFEST);
    CHECK(vu_kitfile_kind("README.TXT") == VU_KF_NONE);
    CHECK(vu_kitfile_kind("COBOL_RELEASE_NOTES.PDF") == VU_KF_NONE);
    CHECK(vu_kitfile_parse("VSI-AXPVMS-VMS842L2A_SYS-V0500--4.PCSI$COMPRESSED", pr, sizeof pr,
                           ba, sizeof ba, pd, sizeof pd) == 1);
    CHECK_STR(pr, "VSI");
    CHECK_STR(ba, "AXPVMS");
    CHECK_STR(pd, "VMS842L2A_SYS");
    CHECK(vu_kitfile_parse("VSI-X86VMS-COBOL-V0305-02-1.PCSI$COMPRESSED;1", pr, sizeof pr, ba,
                           sizeof ba, pd, sizeof pd) == 1);
    CHECK_STR(pd, "COBOL");
    CHECK(vu_kitfile_parse("NOTAKIT.PCSI", pr, sizeof pr, ba, sizeof ba, pd, sizeof pd) == 0);
    if (a && vu_pcsi_parse(a, &inv) == 0) {
        /* NOTARY V2.0 is applied on the Alpha; SYS V5.0 isn't. */
        CHECK(vu_prereq_installed(&inv, "VMS842L2A_NOTARY-V0200") == 1);
        CHECK(vu_prereq_installed(&inv, "VMS842L2A_NOTARY-V0300") == 0);
        CHECK(vu_prereq_installed(&inv, "VMS842L2A_SYS-V0500") == 0);
        CHECK(vu_prereq_installed(&inv, "AXPVMS-OPENSSH-V0909-2A-1") == 1);
        vu_inventory_free(&inv);
    }
    free(a);
}

static void test_notes(void)
{
    char names[8][64];
    char *t = need("tests/data/notes_deps.txt");
    if (!t)
        return;
    CHECK(vu_notes_dependencies(t, names, 8) == 2);
    CHECK_STR(names[0], "VMS842L2A_LCKMGR-V0100");
    CHECK_STR(names[1], "VMS842L2A_NOTARY-V0200");
    CHECK(vu_notes_dependencies(t, names, 1) == 1);
    CHECK(vu_notes_dependencies("4  KIT DEPENDENCIES:\n\n     None\n\n5  PROBLEMS\n", names, 8) == 0);
    CHECK(vu_notes_dependencies("no sections at all VMS842L2A_SYS-V0500\n", names, 8) == 0);
    CHECK(vu_notes_dependencies("  4  KIT DEPENDENCIES:\r\n   VMS923X_UPDATE-V0300-1\r\n", names, 8) == 1);
    CHECK_STR(names[0], "VMS923X_UPDATE-V0300-1");
    free(t);
}

static void test_recovery(void)
{
    char names[4][48];
    int np = 0;
    char *t = need("tests/data/recovery_axp.txt"), *u = need("tests/data/recovery_none.txt");
    if (t) {
        CHECK(vu_pcsi_parse_recovery(t, names, 4, &np) == 2);
        CHECK(np == 2);
        CHECK_STR(names[0], "VMS842L2A_RMSDEF");
        CHECK_STR(names[1], "VMS842L2A_MISC");
        CHECK(vu_pcsi_parse_recovery(t, names, 1, &np) == 2 && np == 2);
    }
    if (u)
        CHECK(vu_pcsi_parse_recovery(u, names, 4, &np) == 0 && np == 0);
    CHECK(vu_kitfile_type("VSI-AXPVMS-VMS842L2A_SYS-V0500--4.PCSI$COMPRESSED") == 4);
    CHECK(vu_kitfile_type("VSI-AXPVMS-OPENSSH-V0909-2C-1.PCSI$COMPRESSED;1") == 1);
    CHECK(vu_kitfile_type("NOTYPE.PCSI") == 0);
    free(t);
    free(u);
}

static void test_report(void)
{
    vu_product p;
    vu_entry e;
    vu_finding f;
    char b[160];
    memset(&p, 0, sizeof p);
    memset(&e, 0, sizeof e);
    strcpy(p.name, "COBOL");
    strcpy(p.ver, "V3.3-2");
    strcpy(e.product, "COBOL");
    strcpy(e.ver, "V3.3-3");
    f.kind = VU_F_UPDATE;
    f.installed = &p;
    f.entry = &e;
    vu_report_line(&f, 0, b, sizeof b);
    CHECK_STR(b, "  COBOL                V3.3-2             -> V3.3-3");
    strcpy(e.ver, "A3.4-1");
    vu_report_line(&f, VU_FL_SECURITY, b, sizeof b);
    CHECK_STR(b, "  COBOL                V3.3-2             -> A3.4-1             field test, security");
    f.kind = VU_F_PATCH;
    f.installed = NULL;
    strcpy(e.product, "VMS842L2A_SYS");
    strcpy(e.ver, "V5.0");
    vu_report_line(&f, VU_FL_SECURITY | VU_FL_REBOOT | VU_FL_DETAIL, b, sizeof b);
    CHECK_STR(b, "  VMS842L2A_SYS        (none)             -> V5.0               security, reboot");
    f.kind = VU_F_CURRENT;
    f.installed = &p;
    vu_report_line(&f, 0, b, sizeof b);
    CHECK_STR(b, "  COBOL                V3.3-2");
    f.kind = VU_F_NOTINCAT;
    f.entry = NULL;
    vu_report_line(&f, 0, b, sizeof b);
    CHECK_STR(b, "  COBOL                V3.3-2");
    CHECK(vu_finding_actionable(VU_F_PATCH) && !vu_finding_actionable(VU_F_CURRENT));
    CHECK(strcmp(vu_report_heading(VU_F_PATCH), "Patches") == 0);
}

/* Exclusions (D29) and the install command (D18, D28). */
static void test_excl(void)
{
    vu_excl_list l = {0};
    vu_inventory inv;
    vu_catalog cat;
    vu_plan pl;
    const vu_finding *f;
    char buf[1024], prod[32], base[16];
    int bad = 0;
    size_t n;
    vu_entry e;
    char *a, *b;

    CHECK(vu_excl_name_ok("OPENSSH") && vu_excl_name_ok("VMS842L2A_SYS") && vu_excl_name_ok("A$B-1"));
    CHECK(!vu_excl_name_ok("") && !vu_excl_name_ok("OPEN SSH") && !vu_excl_name_ok("X'Y")
          && !vu_excl_name_ok("1234567890123456789012345678901234567890"));
    CHECK(vu_name_matches("VMS842L2A_SYS", "sys") && vu_name_matches("OPENSSH", "OpenSSH"));
    CHECK(!vu_name_matches("OPENSSH", "SSH") && !vu_name_matches("X86ASM", "ASM"));

    CHECK(vu_excl_parse("! comment\n\nopenssh exclude 04-DEC-2026 system\r\nCURL HOLD\n"
                        "SYS EXCLUDE 01-DEC-2026 IAIN", &l, &bad) == 0);
    CHECK(l.n == 3 && strcmp(l.x[0].name, "OPENSSH") == 0 && l.x[0].how == VU_X_EXCLUDE);
    CHECK(strcmp(l.x[0].when, "04-DEC-2026") == 0 && strcmp(l.x[0].who, "SYSTEM") == 0);
    CHECK(l.x[1].how == VU_X_HOLD && l.x[1].when[0] == '\0');
    CHECK(vu_excl_parse("OK EXCLUDE\nBAD PIN\n", &l, &bad) == -1 && bad == 2);
    CHECK(vu_excl_parse("A EXCLUDE d u extra\n", &l, &bad) == -1 && bad == 1);
    CHECK(vu_excl_parse("BAD'NAME EXCLUDE\n", &l, &bad) == -1 && bad == 1);
    vu_excl_free(&l);

    CHECK(vu_excl_set(&l, "openssh", VU_X_EXCLUDE, "04-DEC-2026", "system") == 1);
    CHECK(vu_excl_set(&l, "OPENSSH", VU_X_EXCLUDE, "05-DEC-2026", "x") == 0);
    CHECK(vu_excl_set(&l, "OPENSSH", VU_X_HOLD, "05-DEC-2026", "iain") == 2);
    CHECK(strcmp(l.x[0].who, "IAIN") == 0 && l.x[0].how == VU_X_HOLD);
    CHECK(vu_excl_set(&l, "a b", VU_X_HOLD, "", "") == -1);
    CHECK(vu_excl_set(&l, "SYS", VU_X_EXCLUDE, "05-DEC-2026", "IAIN") == 1);
    n = vu_excl_format(&l, buf, sizeof buf);
    CHECK(n < sizeof buf && strstr(buf, "OPENSSH                  HOLD    05-DEC-2026 IAIN\n"));
    CHECK(vu_excl_format(&l, buf, 10) == n); /* the length it needs */
    {
        vu_excl_list r = {0};
        n = vu_excl_format(&l, buf, sizeof buf);
        CHECK(vu_excl_parse(buf, &r, &bad) == 0 && r.n == 2 && r.x[1].how == VU_X_EXCLUDE);
        vu_excl_free(&r);
    }
    CHECK(vu_excl_remove(&l, "sys") == 1 && vu_excl_remove(&l, "SYS") == 0 && l.n == 1);
    vu_excl_free(&l);

    /* On the Alpha plan: OPENSSH held, BACKUP excluded, SYS held (a patch family). */
    a = need("tests/data/pss_axp.txt");
    b = need("tests/data/cat_axp.json");
    if (a && b) {
        vu_pcsi_parse(a, &inv);
        vu_catalog_parse(b, &cat, NULL, 0);
        CHECK(vu_plan_build(&inv, &cat, "V8.4-2L2", VU_ARCH_AXP, 0, &pl) == 0);
        vu_excl_set(&l, "OPENSSH", VU_X_HOLD, "", "");
        vu_excl_set(&l, "BACKUP", VU_X_EXCLUDE, "", "");
        vu_excl_set(&l, "SYS", VU_X_HOLD, "", "");
        CHECK(vu_plan_exclude(&pl, &l) == 3);
        f = find(&pl, VU_F_UPDATE, "OPENSSH");
        CHECK(f && f->excluded == VU_X_HOLD);
        f = find(&pl, VU_F_PATCH, "VMS842L2A_BACKUP");
        CHECK(f && f->excluded == VU_X_EXCLUDE);
        f = find(&pl, VU_F_PATCH, "VMS842L2A_SYS");
        CHECK(f && f->excluded == VU_X_HOLD);
        f = find(&pl, VU_F_UPDATE, "CURL");
        CHECK(f && f->excluded == VU_X_NONE);
        CHECK(find(&pl, VU_F_CURRENT, "SSL3")->excluded == VU_X_NONE);
        /* Taken away again: nothing marked. */
        vu_excl_free(&l);
        CHECK(vu_plan_exclude(&pl, &l) == 0);
        vu_plan_free(&pl);
        vu_catalog_free(&cat);
        vu_inventory_free(&inv);
    }
    free(a);
    free(b);

    /* A held product's ECO kit is still offered; excluded, it isn't. */
    memset(&e, 0, sizeof e);
    strcpy(e.kitname, "X86VMS-PERFMGMT-V0301-1-ECO1");
    strcpy(e.product, "PERFMGMT");
    e.type = VU_T_PATCH;
    vu_excl_set(&l, "PERFMGMT", VU_X_HOLD, "", "");
    CHECK(vu_excl_blocks(&l, &e) == VU_X_NONE);
    e.type = VU_T_LP;
    CHECK(vu_excl_blocks(&l, &e) == VU_X_HOLD);
    vu_excl_set(&l, "PERFMGMT", VU_X_EXCLUDE, "", "");
    e.type = VU_T_PATCH;
    CHECK(vu_excl_blocks(&l, &e) == VU_X_EXCLUDE);
    vu_excl_free(&l);

    /* Expected kit names (D28). */
    CHECK(vu_entry_kit_expect(&e, NULL, VU_ARCH_X86, prod, sizeof prod, base, sizeof base) == 0);
    CHECK_STR(prod, "VSI");
    CHECK_STR(base, "X86VMS");
    strcpy(e.kitname, "VSI-X86VMS-REDIS-V0602-1-1");
    CHECK(vu_entry_kit_expect(&e, NULL, VU_ARCH_X86, prod, sizeof prod, base, sizeof base) == 1);
    strcpy(e.kitname, "VMS842L2A_SYS-V0500");
    {
        vu_product hp;
        memset(&hp, 0, sizeof hp);
        strcpy(hp.producer, "HP");
        CHECK(vu_entry_kit_expect(&e, &hp, VU_ARCH_AXP, prod, sizeof prod, base, sizeof base) == 0);
        CHECK_STR(prod, "HP");
        CHECK_STR(base, "AXPVMS");
    }
    CHECK(vu_install_command("VMS842L2A_SYS", "VSI", "AXPVMS", "VUPDATE$ROOT:[KITS.X]", 1, buf,
                             sizeof buf) == 0);
    CHECK_STR(buf, "PRODUCT INSTALL VMS842L2A_SYS /PRODUCER=VSI /BASE_SYSTEM=AXPVMS "
                   "/SOURCE=VUPDATE$ROOT:[KITS.X] /SAVE_RECOVERY_DATA /OPTIONS=(SIGNED_KIT,NOCONFIRM)");
    CHECK(vu_install_command("C", "VSI", "X86VMS", "D:[K]", 0, buf, 20) == -1);
    CHECK(vu_install_command("GREP", "ISSINOHO", "X86VMS", "D:[K]", VU_IC_UNSIGNED, buf,
                             sizeof buf) == 0);
    CHECK_STR(buf, "PRODUCT INSTALL GREP /PRODUCER=ISSINOHO /BASE_SYSTEM=X86VMS /SOURCE=D:[K] "
                   "/OPTIONS=(NOCONFIRM)");
    strcpy(e.kitname, "ISSINOHO-X86VMS-GREP-V0312-3-1");
    CHECK(vu_entry_kit_expect(&e, NULL, VU_ARCH_X86, prod, sizeof prod, base, sizeof base) == 1);
    CHECK_STR(prod, "ISSINOHO");
    CHECK_STR(base, "X86VMS");
}

/* The ISSINOHO family feed (D32), on a synthetic feed and the saved inventories. */
static void test_family(void)
{
    vu_family fam;
    vu_inventory inv;
    vu_plan pl;
    char err[200], hex[65];
    char *json = need("tests/data/family.json"), *pss = need("tests/data/pss_x86.txt");
    const vu_famkit *k;
    size_t i, nupd = 0, ncur = 0;
    const char *sums = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789ABCDEF  A.PCSI\n"
                       "1111111111111111111111111111111111111111111111111111111111111111 *B.PCSI\r\n"
                       "short  C.PCSI\n";
    if (!json || !pss)
        return;
    CHECK(vu_family_parse(json, VU_ARCH_X86, &fam, err, sizeof err) == 0);
    /* x86: grep vms3, gawk, vtop; vms-evil's assets are all refused. */
    CHECK(fam.cat.n == 3);
    CHECK(vu_family_products(&fam) == 3);
    for (i = 0; i < fam.cat.n; i++) {
        CHECK(fam.cat.e[i].type == VU_T_FAMILY);
        CHECK(fam.cat.e[i].arch == VU_ARCH_X86);
        CHECK(strcmp(fam.cat.e[i].product, "SED") != 0 && strcmp(fam.cat.e[i].product, "TAR") != 0);
    }
    CHECK_STR(fam.cat.e[0].kitname, "ISSINOHO-X86VMS-GREP-V0312-3-1");
    CHECK_STR(fam.cat.e[0].product, "GREP");
    CHECK_STR(fam.cat.e[0].ver, "V3.12-3");
    CHECK_STR(fam.cat.e[0].release_date, "2026-10-03");
    k = vu_family_kit(&fam, &fam.cat.e[0]);
    CHECK(k != NULL);
    if (k) {
        CHECK_STR(k->repo, "vms-grep");
        CHECK_STR(k->tag, "v3.12-vms3");
        CHECK_STR(k->file, "ISSINOHO-X86VMS-GREP-V0312-3-1.PCSI");
        CHECK_STR(k->sums_url, "https://github.com/issinoho/vms-grep/releases/download/v3.12-vms3/SHA256SUMS");
        CHECK(k->size == 1368064);
    }

    CHECK(vu_pcsi_parse(pss, &inv) == 0);
    CHECK(vu_family_installed(&inv) > 30);
    memset(&pl, 0, sizeof pl);
    CHECK(vu_plan_add_family(&inv, &fam.cat, VU_ARCH_X86, 0, &pl) == 0);
    for (i = 0; i < pl.n; i++) {
        const vu_finding *f = &pl.f[i];
        if (f->kind == VU_F_UPDATE) {
            nupd++;
            /* GAWK V5.4-1E1 -> V5.4-2E1; VTOP T0.1-0 -> T0.2-0 (field test kept). */
            CHECK(strcmp(f->installed->name, "GAWK") == 0 || strcmp(f->installed->name, "VTOP") == 0);
        } else if (f->kind == VU_F_CURRENT) {
            ncur++;
            CHECK_STR(f->installed->name, "GREP"); /* V3.12-3 installed */
        }
    }
    CHECK(nupd == 2 && ncur == 1 && pl.n == 3);
    vu_plan_free(&pl);
    vu_inventory_free(&inv);
    vu_family_free(&fam);

    /* Products are counted once however many releases have kits, case aside. */
    {
        vu_entry e3[3];
        vu_family f3;
        memset(e3, 0, sizeof e3);
        memset(&f3, 0, sizeof f3);
        strcpy(e3[0].product, "GREP");
        strcpy(e3[1].product, "GAWK");
        strcpy(e3[2].product, "grep");
        f3.cat.e = e3;
        f3.cat.n = 3;
        CHECK(vu_family_products(&f3) == 2);
        f3.cat.n = 0;
        CHECK(vu_family_products(&f3) == 0);
    }

    /* Alpha: grep vms4 and gawk. */
    CHECK(vu_family_parse(json, VU_ARCH_AXP, &fam, err, sizeof err) == 0);
    CHECK(fam.cat.n == 2);
    vu_family_free(&fam);

    /* A changed shape is an error, never guessed at. */
    CHECK(vu_family_parse("{\"releases\":{\"vms-grep\":{\"tag_name\":\"v1\"}}}", VU_ARCH_X86,
                          &fam, err, sizeof err) == -1);
    CHECK(strstr(err, "vms-grep") != NULL);
    CHECK(vu_family_parse("[]", VU_ARCH_X86, &fam, err, sizeof err) == -1);
    CHECK(vu_family_parse("{\"releases\":{\"r\":[{\"tag_name\":\"v1\"}]}}", VU_ARCH_X86, &fam,
                          err, sizeof err) == -1);

    CHECK(vu_sha256sums_find(sums, "A.PCSI", hex) == 1);
    CHECK_STR(hex, "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    CHECK(vu_sha256sums_find(sums, "B.PCSI", hex) == 1);
    CHECK(vu_sha256sums_find(sums, "C.PCSI", hex) == 0);
    CHECK(vu_sha256sums_find(sums, "A.PCS", hex) == 0);
    free(json);
    free(pss);
}

/* Licence findings (D31), on synthetic LMF and bundle text. */
static void test_lic(void)
{
    vl_db db;
    static vl_pak paks[8];
    vu_bpak b[8];
    int idx[8], n, ext, add;
    long today, latest;
    char buf[512], date[16];
    char *a = need("tests/data/lmf_list.txt"), *t = need("tests/data/bundle_paks.txt");
    if (!a || !t)
        return;
    vl_db_init(&db);
    CHECK(vl_parse_list(a, &db) == 7);
    today = vl_days(2026, 12, 4);
    vu_lic_date(today, date, sizeof date);
    CHECK_STR(date, "4-DEC-2026");
    vu_lic_date(vl_days(2000, 2, 29), date, sizeof date);
    CHECK_STR(date, "29-FEB-2000");
    vu_lic_date(vl_days(1970, 1, 1), date, sizeof date);
    CHECK_STR(date, "1-JAN-1970");
    /* PASCAL ended, COBOL ends 10-DEC, C's modified date 20-DEC; FORTRAN has a licence
     * with no end, BASIC is disabled, ALPHA-LP never ends. */
    n = vu_lic_ending(&db, today, VU_LIC_SOON, idx, 8);
    CHECK(n == 3);
    if (n == 3) {
        CHECK_STR(db.l[idx[0]].product, "PASCAL");
        CHECK_STR(db.l[idx[1]].product, "COBOL");
        CHECK_STR(db.l[idx[2]].product, "C");
    }
    CHECK(vu_lic_ending(&db, today, 5, idx, 8) == 1); /* only PASCAL */
    CHECK(vu_lic_ending(&db, today, VU_LIC_SOON, idx, 1) == 1);

    n = vl_pak_import(t, paks, 8);
    CHECK(n == 4);
    CHECK(vu_bundle_summary(paks, n, buf, sizeof buf) < sizeof buf);
    CHECK(strstr(buf, "COBOL VSI 30-APR-2027\n") != NULL);
    CHECK(strstr(buf, "TEST-BUNDLE") == NULL && strstr(buf, "AAAA") == NULL); /* no secrets */
    CHECK(vu_bundle_parse(buf, b, 8) == 4);
    CHECK(b[2].term == vl_days(2027, 4, 30) && strcmp(b[2].product, "DQS") == 0);
    vu_bundle_compare(b, 4, &db, today, &ext, &add, &latest);
    CHECK(ext == 2 && add == 1 && latest == vl_days(2027, 4, 30)); /* COBOL, PASCAL; DQS */
    /* The same bundle after its licences ended: nothing (AMBASSADOR_26 in 2026). */
    vu_bundle_compare(b, 4, &db, vl_days(2027, 5, 1), &ext, &add, &latest);
    CHECK(ext == 0 && add == 0 && latest == -1);
    CHECK(vu_bundle_parse("COBOL VSI\n", b, 8) == -1);
    CHECK(vu_bundle_parse("COBOL VSI 31-FEB-2027\n", b, 8) == -1);
    CHECK(vu_bundle_parse("X VSI -\n", b, 8) == 1 && b[0].term == -1);
    CHECK(vu_bundle_parse("! not available\n", b, 8) == 0);
    vl_db_free(&db);
    free(a);
    free(t);
}

/* Real portal replies, when present (Linux developer runs only). */
static void test_real(void)
{
    vu_catalog cat;
    char *t = slurp("tests/data/real/cat_x86.json");
    size_t i, noprod = 0;
    if (!t)
        return;
    CHECK(vu_catalog_parse(t, &cat, NULL, 0) == 0);
    CHECK(cat.n > 100);
    for (i = 0; i < cat.n; i++)
        if (!cat.e[i].ver[0])
            noprod++;
    CHECK(noprod == 0);
    vu_catalog_free(&cat);
    free(t);
    printf("(real portal fixtures checked)\n");
}

int main(void)
{
    test_ver();
    test_decode();
    test_pcsi();
    test_cat();
    test_applies();
    test_plan_axp();
    test_plan_x86();
    test_os_for();
    test_order();
    test_auth();
    test_report();
    test_kitfiles();
    test_notes();
    test_recovery();
    test_excl();
    test_lic();
    test_family();
    test_real();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? EXIT_FAILURE : EXIT_SUCCESS;
}
