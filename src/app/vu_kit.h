/* vu_kit.h - downloaded kit files: MD5 check and ZIP extraction (zlib inflate).
 * VUPDATE carries its own extractor because neither node has a supported unzip
 * (the Alpha has none, x86 only SYS$COMMON:[SYSHLP.UNSUPPORTED.UNZIP]); D16. */
#ifndef VU_KIT_H
#define VU_KIT_H

#include <stddef.h>
#include <stdio.h>

/* MD5 of a file as 32 lower-case hex digits. Returns 0, -1 when unreadable. */
int vu_md5_file(const char *path, char hex[33]);

/* SHA-256 of a file as 64 lower-case hex digits (family kits, D32). 0, or -1. */
int vu_sha256_file(const char *path, char hex[65]);

/* A member's RMS record attributes, from the ZIP's VMS extra field (PKWARE tag
 * 0x000c, its ATR$C_RECATTR block), which ZIPs made on OpenVMS carry. PCSI's
 * signature check covers them: VSI's CXX V10.1-4 kit, fixed 512 with RAT=CR,
 * fails validation when written with RAT=NONE (N35). */
#define VU_RFM_UDF 0
#define VU_RFM_FIX 1
#define VU_RFM_VAR 2
#define VU_RFM_VFC 3
#define VU_RFM_STM 4
#define VU_RFM_STMLF 5
#define VU_RFM_STMCR 6
#define VU_RAT_FTN 1
#define VU_RAT_CR 2
#define VU_RAT_PRN 4
#define VU_RAT_BLK 8
typedef struct {
    int rfm;  /* VU_RFM_* */
    int rat;  /* VU_RAT_* bits */
    int lrl;  /* record size (FAT$W_RSIZE) */
    int mrs;  /* maximum record size (FAT$W_MAXREC) */
} vu_rms_attr;

/* Opens the output for one member; name is the member's base name (directories
 * dropped, already checked: no "..", no device or directory syntax); attr its RMS
 * attributes, or NULL when the ZIP doesn't record them. Return NULL to fail the
 * extraction. */
typedef FILE *(*vu_open_out)(const char *name, const vu_rms_attr *attr, void *user);

/* The RMS attributes in a central-directory extra field block (xlen bytes):
 * 1 when a VMS record-attribute block was found, else 0. */
int vu_zip_rms_attr(const unsigned char *extra, unsigned long xlen, vu_rms_attr *attr);

/* Extract every file member of zippath through op. Stored and deflated members;
 * CRC-32 checked. Returns the number of files extracted, or -1 (err says why). */
int vu_unzip(const char *zippath, vu_open_out op, void *user, char *err, size_t errsz);

#endif
