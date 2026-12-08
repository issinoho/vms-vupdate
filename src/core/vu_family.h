/* vu_family.h - the ISSINOHO family of OpenVMS ports on GitHub (UPGRADE and CHECK
 * /ISSINOHO, D32): the family site's release feed (openvms.issinoho.com
 * releases.json) as catalogue rows, the releases' SHA256SUMS files, and the plan
 * findings for installed ISSINOHO products. No I/O. */
#ifndef VU_FAMILY_H
#define VU_FAMILY_H

#include "vu_plan.h"

#define VU_T_FAMILY 'G' /* vu_entry.type of a family kit (a GitHub release asset) */
#define VU_FAMILY_PRODUCER "ISSINOHO"

typedef struct {
    char repo[48];      /* vms-grep */
    char tag[48];       /* v3.12-vms4 */
    char file[96];      /* ISSINOHO-X86VMS-GREP-V0312-4-1.PCSI */
    char url[256];      /* the asset's browser_download_url */
    char sums_url[256]; /* the same release's SHA256SUMS, or "" when it has none */
    long size;
} vu_famkit;

/* Rows: e[i] is a catalogue row (type VU_T_FAMILY, package_number -(i+1), no
 * minos) for kit k[i]. Every release of every repo in the feed that has a kit for
 * the architecture gives a row, so the newest one for this node can be picked. */
typedef struct {
    vu_catalog cat;
    vu_famkit *k;
} vu_family;

/* Parse the feed for arch (VU_ARCH_X86 or VU_ARCH_AXP). Only assets named
 * ISSINOHO-<base>-<product>-<version>.PCSI for the architecture's base system, and
 * downloaded from https://github.com/issinoho/<repo>/releases/download/, are taken.
 * Returns 0; -1 when the feed isn't of the expected shape (err says where); -2 when
 * out of memory. */
int vu_family_parse(const char *json, int arch, vu_family *fam, char *err, size_t errsz);
void vu_family_free(vu_family *fam);

/* The number of distinct products (names compared without case) among the rows:
 * CHECK reports it beside the kit count, which has every release of each. */
size_t vu_family_products(const vu_family *fam);

/* The kit behind a family row (package_number -(i+1)), or NULL. */
const vu_famkit *vu_family_kit(const vu_family *fam, const vu_entry *e);

/* The number of installed products from the family's producer: when none, /ISSINOHO
 * has nothing to look at and the feed isn't fetched. */
size_t vu_family_installed(const vu_inventory *inv);

/* Add findings for installed ISSINOHO products: UPDATE when the family has a newer
 * kit (field-test rules as for VSI kits, D6), CURRENT when it has one no newer.
 * Products not in the feed are left out. Re-sorts the plan. 0, or -2. */
int vu_plan_add_family(const vu_inventory *inv, const vu_catalog *fam, int arch, int opts,
                       vu_plan *pl);

/* The SHA-256 (64 hex digits, lower case) that a SHA256SUMS text gives for file
 * ("<hex>  <name>" or "<hex> *<name>" lines). 1 found, 0 not. */
int vu_sha256sums_find(const char *text, const char *file, char hex[65]);

#endif
