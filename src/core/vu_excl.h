/* vu_excl.h - products excluded or held by VUPDATE EXCLUDE (D29), and the
 * PRODUCT INSTALL command UPGRADE runs or, with /DRY_RUN, shows (D18, D28). No I/O:
 * the exclusion file comes in and goes out as text. */
#ifndef VU_EXCL_H
#define VU_EXCL_H

#include "vu_plan.h"

#define VU_X_NONE 0
#define VU_X_EXCLUDE 1 /* never offered */
#define VU_X_HOLD 2    /* held at the installed version: no update, patches still offered */

#define VU_XNAME 40

typedef struct {
    char name[VU_XNAME]; /* as given, upper case */
    int how;             /* VU_X_EXCLUDE or VU_X_HOLD */
    char when[16];       /* dd-MMM-yyyy */
    char who[16];        /* user name */
} vu_excl;

typedef struct {
    vu_excl *x;
    size_t n, cap;
} vu_excl_list;

/* A product name as typed matches a product: the PCSI name, or for an OpenVMS
 * patch family the part after the family code ("MISC" for VMS842L2A_MISC).
 * Case-insensitive. */
int vu_name_matches(const char *product, const char *typed);

/* A name VUPDATE EXCLUDE accepts: 1-39 of A-Z, 0-9, _, $ and -. */
int vu_excl_name_ok(const char *name);

/* Parse the file text: "NAME EXCLUDE|HOLD date user" lines; blank lines and
 * lines starting with "!" are skipped. Appends to l. Returns 0, -1 for a line it
 * can't read (its number in *badline), -2 when out of memory. */
int vu_excl_parse(const char *text, vu_excl_list *l, int *badline);
void vu_excl_free(vu_excl_list *l);

/* Add name (or change how an existing entry excludes). Returns 1 added, 2 changed,
 * 0 already so, -1 bad name, -2 out of memory. */
int vu_excl_set(vu_excl_list *l, const char *name, int how, const char *when, const char *who);

/* Remove the entry for name (as given, case-insensitive). 1 removed, 0 not there. */
int vu_excl_remove(vu_excl_list *l, const char *name);

/* The file text, with a comment header. Returns the length it needs (excluding the
 * final NUL); the text is complete only when that is < sz. */
size_t vu_excl_format(const vu_excl_list *l, char *buf, size_t sz);

/* The entry whose name matches product (vu_name_matches), or NULL. */
const vu_excl *vu_excl_find(const vu_excl_list *l, const char *product);

/* Does the list keep catalogue kit e away? EXCLUDE: always; HOLD: unless e is a
 * layered product's patch (ECO) kit; a held OpenVMS patch family gets no newer
 * kit. VU_X_EXCLUDE / VU_X_HOLD when it does, else VU_X_NONE. */
int vu_excl_blocks(const vu_excl_list *l, const vu_entry *e);

/* Mark the findings the list keeps away (finding.excluded = VU_X_*). Only
 * actionable findings (OS upgrade, patch, update) are marked. Returns how many. */
size_t vu_plan_exclude(vu_plan *pl, const vu_excl_list *l);

/* "PRODUCT INSTALL <product> /PRODUCER=.. /BASE_SYSTEM=.. /SOURCE=<source>
 * [/SAVE_RECOVERY_DATA] /OPTIONS=(SIGNED_KIT,NOCONFIRM)" (D18). flags: VU_IC_PATCH
 * adds /SAVE_RECOVERY_DATA; VU_IC_UNSIGNED leaves SIGNED_KIT out, for family kits,
 * which carry no VSI signature (D32). Returns 0, -1 when it doesn't fit in buf. */
#define VU_IC_PATCH 1
#define VU_IC_UNSIGNED 2
int vu_install_command(const char *product, const char *producer, const char *base,
                       const char *source, int flags, char *buf, size_t sz);

/* Producer and base system to expect in catalogue kit e's PCSI file name, before it
 * is downloaded (D28): the producer the portal name starts with, else the installed
 * product's (installed may be NULL), else VSI; the base the portal name gives, else
 * that of arch (X86VMS, AXPVMS, I64VMS). Returns 1 when both came from the portal
 * name, 0 when either was a guess. */
int vu_entry_kit_expect(const vu_entry *e, const vu_product *installed, int arch,
                        char *producer, size_t prodsz, char *base, size_t basesz);

#endif
