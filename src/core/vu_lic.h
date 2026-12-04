/* vu_lic.h - licence findings for CHECK (D31): registered licences that end soon,
 * and portal licence bundles that would extend or add licences. No I/O: the LMF
 * listing comes parsed by vms-vlmf's vl_parse_list (src/third/vlmf), PAKs by its
 * vl_pak_import. Read-only: VUPDATE never changes a licence. */
#ifndef VU_LIC_H
#define VU_LIC_H

#include "vl_lic.h"

#define VU_LIC_SOON 30 /* days: "ends soon" */

/* One product's licence in a bundle, as kept in the bundle summary: never the
 * authorization or the checksum. term: days since 1970, -1 when none. */
typedef struct {
    char product[VL_F], producer[VL_F];
    long term;
} vu_bpak;

/* A product whose licences all end by today + within days (or ended already):
 * the latest-ending active licence of each product and producer that has no
 * active licence without an end date. Fills idx with indexes into db->l, sorted
 * by end date; returns how many (up to max). */
int vu_lic_ending(const vl_db *db, long today, int within, int *idx, int max);

/* Bundle summary text from its PAKs: one "PRODUCT PRODUCER dd-MMM-yyyy|-" line
 * each. Returns the length needed; the text is complete when that is < sz. */
size_t vu_bundle_summary(const vl_pak *paks, int n, char *buf, size_t sz);

/* Parse a summary ("!" lines are comments). Returns the number of entries (up to max), -1 for a line it
 * can't read (a summary is our own file: the caller discards it). */
int vu_bundle_parse(const char *text, vu_bpak *out, int max);

/* What a bundle would do for this licence database, today. Bundle licences
 * that ended before today count for nothing. For each other bundle product:
 * "adds" when no active licence of that product and producer is registered,
 * "extends" when every active one ends before the bundle's (a bundle licence
 * with no end date extends any that has one). *latest gets the latest end date
 * in the bundle (-1: none ends). */
void vu_bundle_compare(const vu_bpak *b, int n, const vl_db *db, long today, int *extends,
                       int *adds, long *latest);

/* days since 1970 -> "30-APR-2027" (buf at least 12). */
void vu_lic_date(long days, char *buf, size_t sz);

#endif
