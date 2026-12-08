/* vupdate.c - the VUPDATE verb (vupdate.cld): LOGIN, LOGOUT, CHECK, SHOW, UPGRADE,
 * EXCLUDE, INCLUDE, HELP, VERSION.
 *
 * Files (logicals override for development, see dev_setup.com):
 *   credentials  VUPDATE$CREDENTIALS, else VUPDATE$ROOT:[DATA]CREDENTIALS.DAT
 *   CA bundle    VUPDATE$CA_FILE,     else VUPDATE$ROOT:[DATA]CACERT.PEM
 *   cache        VUPDATE$ROOT:[CACHE]  catalogue 1 h, package details 24 h
 *   exclusions   VUPDATE$EXCLUSIONS,  else VUPDATE$ROOT:[DATA]EXCLUSIONS.DAT (D29)
 *   change log   VUPDATE$LOG,         else VUPDATE$ROOT:[DATA]VUPDATE.LOG (D30)
 *   family feed  VUPDATE$FAMILY_URL,  else https://openvms.issinoho.com/releases.json,
 *                cached 1 h in VUPDATE$ROOT:[CACHE]FAMILY.JSON (/ISSINOHO, D32)
 *   proxy        VUPDATE$PROXY (a URL), when defined */
#include "vu_auth.h"
#include "vu_cat.h"
#include "vu_excl.h"
#include "vu_family.h"
#include "vu_http.h"
#include "vu_kit.h"
#include "vu_lic.h"
#include "vl_util.h"
#include "vu_pcsi.h"
#include "vu_plan.h"
#include "vu_portal.h"
#include "vu_report.h"
#include "vu_store.h"
#include "vu_ver.h"
#include "vu_version.h"

#include <climsgdef.h>
#include <clidef.h>
#include <cli$routines.h>
#include <descrip.h>
#include <fcntl.h>
#include <iodef.h>
#include <hlpdef.h>
#include <lbr$routines.h>
#include <ctype.h>
#include <lib$routines.h>
#include <ssdef.h>
#include <starlet.h>
#include <sys/stat.h>
#include <stsdef.h>
#include <syidef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* POSIX, hidden by stdio.h under /STANDARD=C99 (DECC$FDOPEN via ALL_ENTRIES). */
FILE *fdopen(int fd, const char *mode);

/* Condition values of vupdate_msg.msg: customer facility 1903 (bit 27), facility-
 * specific (bit 15), messages numbered from 1. MESSAGE/LIST shows the values
 * (CURRENT %X0F6F8009, FAILED %X0F6F807A). */
#define VU_MSG(n, sev) \
    (0x08000000u | (1903u << 16) | 0x8000u | ((unsigned int)(n) << 3) | (sev))
#define VU__CURRENT VU_MSG(1, STS$K_SUCCESS)
#define VU__LOGGEDIN VU_MSG(2, STS$K_SUCCESS)
#define VU__LOGGEDOUT VU_MSG(3, STS$K_SUCCESS)
#define VU__UPDATES VU_MSG(4, STS$K_INFO)
#define VU__NOTSAVED VU_MSG(5, STS$K_INFO)
#define VU__NYI VU_MSG(6, STS$K_WARNING)
#define VU__NOCRED VU_MSG(7, STS$K_ERROR)
#define VU__AUTHFAIL VU_MSG(8, STS$K_ERROR)
#define VU__NETERR VU_MSG(9, STS$K_ERROR)
#define VU__PORTAL VU_MSG(10, STS$K_ERROR)
#define VU__BADREPLY VU_MSG(11, STS$K_ERROR)
#define VU__STORE VU_MSG(12, STS$K_ERROR)
#define VU__PCSI VU_MSG(13, STS$K_ERROR)
#define VU__NOTERM VU_MSG(14, STS$K_ERROR)
#define VU__FAILED VU_MSG(15, STS$K_ERROR)
#define VU__DOWNLOADED VU_MSG(16, STS$K_SUCCESS)
#define VU__INSTALLED VU_MSG(17, STS$K_SUCCESS)
#define VU__NOTHING VU_MSG(18, STS$K_INFO)
#define VU__NOTFOUND VU_MSG(19, STS$K_WARNING)
#define VU__REBOOT VU_MSG(20, STS$K_WARNING)
#define VU__MD5 VU_MSG(21, STS$K_ERROR)
#define VU__KIT VU_MSG(22, STS$K_ERROR)
#define VU__ABORTED VU_MSG(23, STS$K_ERROR)
#define VU__PARTIAL VU_MSG(24, STS$K_ERROR)
#define VU__RECOVERY VU_MSG(25, STS$K_ERROR)
#define VU__DRYRUN VU_MSG(26, STS$K_INFO)
#define VU__EXCLUSIONS VU_MSG(27, STS$K_SUCCESS)
#define VU__BADEXCL VU_MSG(28, STS$K_ERROR)
#define VU__EXCLUDED VU_MSG(29, STS$K_ERROR)
#define VU__FAMILY VU_MSG(30, STS$K_WARNING)
#define VU__SHA256 VU_MSG(31, STS$K_ERROR)

#define CAT_MAX_AGE 3600
#define FAMILY_MAX_AGE 3600
#define FAMILY_URL "https://openvms.issinoho.com/releases.json"
#define FAMILY_CACHE "VUPDATE$ROOT:[CACHE]FAMILY.JSON"
#define DETAIL_MAX_AGE 86400
#define BUNDLE_MAX_AGE (7L * 86400) /* licence bundle summaries (D31) */

/* ---------- small helpers ---------- */

static void dsc(struct dsc$descriptor_s *d, const char *s, size_t len)
{
    d->dsc$w_length = (unsigned short)len;
    d->dsc$b_dtype = DSC$K_DTYPE_T;
    d->dsc$b_class = DSC$K_CLASS_S;
    d->dsc$a_pointer = (char *)s;
}

static void rtrim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r'))
        s[--n] = '\0';
}

/* Print a message (and return its value with the inhibit bit, for exit). */
static unsigned int msg(unsigned int code, int nfao, const char *a, const char *b)
{
    unsigned int v[6];
    v[0] = 2 + (unsigned int)nfao;
    v[1] = code;
    v[2] = (unsigned int)nfao;
    v[3] = (unsigned int)(size_t)a;
    v[4] = (unsigned int)(size_t)b;
    fflush(stdout);
    sys$putmsg(v, 0, 0, 0);
    return code | STS$M_INHIB_MSG;
}

static unsigned int msg_n(unsigned int code, unsigned int n)
{
    unsigned int v[4];
    v[0] = 3;
    v[1] = code;
    v[2] = 1;
    v[3] = n;
    fflush(stdout);
    sys$putmsg(v, 0, 0, 0);
    return code | STS$M_INHIB_MSG;
}

#define VU_E_CRED -6 /* credentials missing or unusable: message already shown */
static unsigned int cred_status;

/* A message with a number then a string (!UL, !AZ). */
static unsigned int msg_ns(unsigned int code, unsigned int n, const char *a)
{
    unsigned int v[5];
    v[0] = 4;
    v[1] = code;
    v[2] = 2;
    v[3] = n;
    v[4] = (unsigned int)(size_t)a;
    fflush(stdout);
    sys$putmsg(v, 0, 0, 0);
    return code | STS$M_INHIB_MSG;
}

/* A message with two numbers (!UL, !UL). */
static unsigned int msg_nn(unsigned int code, unsigned int a, unsigned int b)
{
    unsigned int v[5];
    v[0] = 4;
    v[1] = code;
    v[2] = 2;
    v[3] = a;
    v[4] = b;
    fflush(stdout);
    sys$putmsg(v, 0, 0, 0);
    return code | STS$M_INHIB_MSG;
}

static unsigned int portal_msg(int rc, const char *err)
{
    switch (rc) {
    case VU_E_CRED: return cred_status;
    case VU_E_AUTH: return msg(VU__AUTHFAIL, 1, err, 0);
    case VU_E_NET: return msg(VU__NETERR, 1, err, 0);
    case VU_E_PORTAL: return msg(VU__PORTAL, 1, err, 0);
    case VU_E_REPLY: return msg(VU__BADREPLY, 1, err, 0);
    default: return msg(VU__FAILED, 1, err[0] ? err : "out of memory", 0);
    }
}

static const char *path_of(const char *logical, const char *dflt)
{
    const char *v = getenv(logical);
    return v && *v ? v : dflt;
}

static int present(const char *entity)
{
    struct dsc$descriptor_s d;
    unsigned int st;
    dsc(&d, entity, strlen(entity));
    st = cli$present(&d);
    return st == CLI$_PRESENT || st == CLI$_DEFAULTED;
}

static int value(const char *entity, char *buf, size_t sz)
{
    struct dsc$descriptor_s d, r;
    unsigned short len = 0;
    dsc(&d, entity, strlen(entity));
    dsc(&r, buf, sz - 1);
    if (!(cli$get_value(&d, &r, &len) & 1)) {
        buf[0] = '\0';
        return 0;
    }
    buf[len] = '\0';
    return 1;
}

static void syi_str(int item, char *buf, size_t sz)
{
    struct dsc$descriptor_s r;
    unsigned short len = 0;
    int code = item;
    dsc(&r, buf, sz - 1);
    if (!(lib$getsyi(&code, 0, &r, &len, 0, 0) & 1))
        len = 0;
    buf[len] = '\0';
    rtrim(buf);
}

/* Read a whole file (text) into malloc'd memory; NULL when missing. */
static char *slurp(const char *path, size_t max)
{
    FILE *f = fopen(path, "r");
    size_t n = 0, cap = 65536, r;
    char *buf;
    if (!f)
        return NULL;
    buf = (char *)malloc(cap + 1);
    while (buf && (r = fread(buf + n, 1, cap - n, f)) > 0) {
        n += r;
        if (n == cap) {
            char *nb = cap * 2 > max ? NULL : (char *)realloc(buf, cap * 2 + 1);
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

static int write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    size_t n = strlen(text);
    if (!f)
        return -1;
    if (fwrite(text, 1, n, f) != n) {
        fclose(f);
        return -1;
    }
    return fclose(f) ? -1 : 0;
}

/* Delete every version below the newest ("file;-1" names the next lower one). */
static void purge(const char *path)
{
    char spec[300];
    snprintf(spec, sizeof spec, "%s;-1", path);
    while (remove(spec) == 0)
        ;
}

static long age_of(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    return (long)(time(NULL) - st.st_mtime);
}

/* ---------- change log (D30) and exclusions (D29) ---------- */

/* Append one line to the change log: time, node, user, text. A log that can't be
 * written warns once; the change itself goes ahead. */
static void log_change(const char *text)
{
    static int warned;
    const char *path = path_of("VUPDATE$LOG", "VUPDATE$ROOT:[DATA]VUPDATE.LOG");
    const char *who = getenv("USER");
    char when[32], node[32];
    time_t now = time(NULL);
    FILE *f = fopen(path, "a");
    if (!f) {
        if (!warned)
            printf("  (warning: cannot write the change log %s)\n", path);
        warned = 1;
        return;
    }
    strftime(when, sizeof when, "%d-%b-%Y %H:%M:%S", localtime(&now));
    syi_str(SYI$_SCSNODE, node, sizeof node);
    fprintf(f, "%s %s %s %s\n", when, node, who && *who ? who : "?", text);
    fclose(f);
}

static const char *excl_path(void)
{
    return path_of("VUPDATE$EXCLUSIONS", "VUPDATE$ROOT:[DATA]EXCLUSIONS.DAT");
}

/* The exclusion list; none when the file doesn't exist. 0 or a message value. */
static unsigned int excl_load(vu_excl_list *l)
{
    struct stat sb;
    char *t;
    int bad = 0, rc;
    memset(l, 0, sizeof *l);
    if (stat(excl_path(), &sb) != 0)
        return 0;
    if (!(t = slurp(excl_path(), 1L << 20)))
        return msg(VU__KIT, 2, excl_path(), "cannot be read (privileges?)");
    rc = vu_excl_parse(t, l, &bad);
    free(t);
    if (rc == -1) {
        vu_excl_free(l);
        return msg_ns(VU__BADEXCL, (unsigned int)bad, excl_path());
    }
    return rc ? msg(VU__FAILED, 1, "out of memory", 0) : 0;
}

/* ---------- terminal input ---------- */

/* Prompt on SYS$COMMAND; echo off for passwords. Returns 0 when there is no
 * terminal (batch) or the read failed or was ended with Ctrl/Z. */
static int ask(const char *prompt, int echo, char *out, size_t sz)
{
    struct dsc$descriptor_s d;
    unsigned short chan, iosb[4];
    unsigned int st, fn = IO$_READPROMPT | (echo ? 0 : IO$M_NOECHO);
    int ok = 0;
    out[0] = '\0';
    if (!isatty(0))
        return 0;
    dsc(&d, "SYS$COMMAND", 11);
    fflush(stdout);
    if (!(sys$assign(&d, &chan, 0, 0, 0) & 1))
        return 0;
    st = sys$qiow(0, chan, fn, (void *)iosb, 0, 0, out, (unsigned int)sz - 1, 0, 0,
                  (void *)prompt, (unsigned int)strlen(prompt));
    if ((st & 1) && (iosb[0] & 1)) {
        out[iosb[1]] = '\0';
        ok = 1;
    }
    sys$dassgn(chan);
    return ok;
}

static int http_start(void)
{
    return vu_http_init(path_of("VUPDATE$CA_FILE", "VUPDATE$ROOT:[DATA]CACERT.PEM"),
                        getenv("VUPDATE$PROXY"));
}

/* ---------- credentials ---------- */

/* Node identity the store is sealed with (vu_store.h explains what this buys). */
static void node_key(char *buf, size_t sz)
{
    char node[32], sysid[32], hw[128];
    syi_str(SYI$_SCSNODE, node, sizeof node);
    syi_str(SYI$_SCSSYSTEMID, sysid, sizeof sysid);
    syi_str(SYI$_HW_NAME, hw, sizeof hw);
    snprintf(buf, sz, "%s|%s|%s", node, sysid, hw);
}

static const char *store_path(void)
{
    return path_of("VUPDATE$CREDENTIALS", "VUPDATE$ROOT:[DATA]CREDENTIALS.DAT");
}

/* Load the stored credentials into a session. Returns 0 or a message value. */
static unsigned int load_session(vu_session *s)
{
    char key[256], user[VU_USER_MAX], pw[VU_PASSWORD_MAX];
    char *text = slurp(store_path(), VU_STORE_TEXT_MAX * 4);
    int rc;
    if (!text)
        return msg(VU__NOCRED, 1, store_path(), 0);
    node_key(key, sizeof key);
    rc = vu_store_open(key, text, user, sizeof user, pw, sizeof pw);
    vu_wipe(text, strlen(text));
    free(text);
    vu_wipe(key, sizeof key);
    if (rc == -2)
        return msg(VU__STORE, 2, store_path(),
                   "does not open on this node (copied, SCSNODE changed, or modified): "
                   "use VUPDATE LOGIN again");
    if (rc != 0)
        return msg(VU__STORE, 2, store_path(), "is not a VUPDATE credential file");
    vu_session_init(s, user, pw);
    vu_wipe(pw, sizeof pw);
    return 0;
}

static unsigned int do_login(void)
{
    char user[VU_USER_MAX], pw[VU_PASSWORD_MAX], key[256], text[VU_STORE_TEXT_MAX];
    vu_session s;
    char *who = NULL;
    int rc, fd;
    size_t n;
    if (!value("USERNAME", user, sizeof user)) {
        if (!ask("VSI portal user (e-mail): ", 1, user, sizeof user))
            return msg(VU__NOTERM, 1, "VUPDATE LOGIN", 0);
    }
    rtrim(user);
    if (!user[0])
        return msg(VU__AUTHFAIL, 1, "no user name given", 0);
    if (!ask("Password: ", 0, pw, sizeof pw))
        return msg(VU__NOTERM, 1, "VUPDATE LOGIN", 0);
    vu_session_init(&s, user, pw);
    vu_wipe(pw, sizeof pw);
    if (http_start() != 0) {
        vu_session_end(&s);
        return msg(VU__FAILED, 1, "cannot initialise libcurl", 0);
    }
    /* Prove the credentials before saving them: a token, then /vsp/whoami. */
    rc = vu_portal_signin(&s);
    if (rc == VU_OK)
        rc = vu_portal_whoami(&s, &who);
    free(who);
    vu_http_cleanup();
    if (rc != VU_OK) {
        unsigned int st = portal_msg(rc, s.err);
        vu_session_end(&s);
        return st;
    }
    node_key(key, sizeof key);
    rc = vu_store_seal(key, s.user, s.password, text, sizeof text);
    vu_wipe(key, sizeof key);
    vu_session_end(&s);
    if (rc != 0)
        return msg(VU__STORE, 2, store_path(), "cannot seal the credentials");
    /* Owner read/write only (S:RWED and O:RWED, G and W none). */
    fd = open(store_path(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    n = strlen(text);
    if (fd < 0 || write(fd, text, n) != (ssize_t)n || close(fd) != 0) {
        vu_wipe(text, sizeof text);
        if (fd >= 0)
            remove(store_path());
        return msg(VU__STORE, 2, store_path(), "cannot be written");
    }
    vu_wipe(text, sizeof text);
    purge(store_path());
    return msg(VU__LOGGEDIN, 2, user, store_path());
}

static unsigned int do_logout(void)
{
    int n = 0;
    while (remove(store_path()) == 0)
        n++;
    if (!n)
        return msg(VU__NOTSAVED, 1, store_path(), 0);
    return msg(VU__LOGGEDOUT, 1, store_path(), 0);
}

/* ---------- CHECK ---------- */

/* PRODUCT SHOW PRODUCT * /FULL in a subprocess, its output in a scratch file. */
/* Run a DCL command in a subprocess and return its output (malloc'd, or NULL),
 * with *status its completion status. NOCLISYM: a user's PRODUCT symbol must not
 * run instead. NOLOGNAM: the caller's process logicals are not copied; a
 * user-mode SYS$OUTPUT (DEFINE/USER before VUPDATE, as the nightly job does)
 * would otherwise receive the output instead of our file (N25). */
static char *capture(const char *cmd, unsigned int *status)
{
    char out[64];
    struct dsc$descriptor_s dc, di, dout;
    unsigned int st, flags = CLI$M_NOCLISYM | CLI$M_NOKEYPAD | CLI$M_NOLOGNAM;
    char *text;
    *status = 0;
    snprintf(out, sizeof out, "SYS$SCRATCH:VUPDATE_%X.LIS", (unsigned int)getpid());
    dsc(&dc, cmd, strlen(cmd));
    dsc(&di, "NL:", 3);
    dsc(&dout, out, strlen(out));
    st = lib$spawn(&dc, &di, &dout, &flags, 0, 0, status, 0, 0, 0, 0, 0, 0);
    if (!(st & 1))
        *status = st;
    text = slurp(out, 8L << 20);
    while (remove(out) == 0)
        ;
    return text;
}

/* PRODUCT SHOW PRODUCT * /FULL into an inventory. */
static unsigned int inventory(vu_inventory *inv)
{
    char why[64];
    unsigned int status;
    char *text = capture("PRODUCT SHOW PRODUCT * /FULL", &status);
    int rc;
    if (!(status & 1)) {
        free(text);
        snprintf(why, sizeof why, "PRODUCT SHOW PRODUCT failed (%%X%08X)", status);
        return msg(VU__PCSI, 1, why, 0);
    }
    if (!text)
        return msg(VU__PCSI, 1, "no output from PRODUCT SHOW PRODUCT", 0);
    rc = vu_pcsi_parse(text, inv);
    free(text);
    if (rc != 0)
        return msg(VU__PCSI, 1, rc == -2 ? "out of memory" : "no product table in the output", 0);
    return 0;
}

/* Patch recovery data on the system (PRODUCT SHOW RECOVERY_DATA): the number of
 * sets, -1 when it can't be read. Installing a full kit deletes all of it (N26).
 * VUPDATE$TEST_RECOVERY_FILE, for tests only, names a saved listing to use. */
static int recovery_sets(char names[][48], int max, int *npatches)
{
    const char *test = getenv("VUPDATE$TEST_RECOVERY_FILE");
    unsigned int status = 1;
    char *text;
    int n;
    *npatches = 0;
    text = test && *test ? slurp(test, 1L << 20) : capture("PRODUCT SHOW RECOVERY_DATA", &status);
    if (!text)
        return -1;
    n = vu_pcsi_parse_recovery(text, names, max, npatches);
    /* NORDSET (none) is a success status; anything else unreadable is "unknown". */
    if (n == 0 && !strstr(text, "NORDSET") && !(status & 1))
        n = -1;
    free(text);
    return n;
}

/* Fetch a reply through the cache: path is used when younger than max_age (and
 * refresh is 0); otherwise fetched and written back. *from_cache says which. */
typedef int (*fetch_fn)(vu_session *, const void *, char **);

static int fetch_cat(vu_session *s, const void *arch, char **json)
{
    return vu_portal_catalog(s, (const char *)arch, json);
}

static int fetch_det(vu_session *s, const void *num, char **json)
{
    return vu_portal_detail(s, *(const long *)num, json);
}

/* The credentials are loaded on the first fetch, so a CHECK answered from the
 * cache needs neither them nor the network. When loading fails, cached() returns
 * VU_E_CRED and cred_status holds the message value already shown. */
static int cached(vu_session *s, const char *path, long max_age, int refresh, fetch_fn fn,
                  const void *arg, char **json, long *age)
{
    int rc;
    *age = refresh ? -1 : age_of(path);
    if (*age >= 0 && *age < max_age && (*json = slurp(path, 32L << 20)) != NULL)
        return VU_OK;
    *age = -1;
    *json = NULL;
    if (!s->user[0] && (cred_status = load_session(s)) != 0)
        return VU_E_CRED;
    rc = fn(s, arg, json);
    if (rc == VU_OK) {
        if (write_file(path, *json) != 0)
            remove(path); /* never leave a partial cache file */
        else
            purge(path);
    }
    return rc;
}

/* ---------- shared: inventory, catalogue and plan ---------- */

typedef struct {
    vu_session s;
    vu_inventory inv;
    vu_catalog cat;
    vu_plan pl;
    vu_excl_list excl;
    vu_family fam; /* /ISSINOHO: the family feed's kits for this architecture (D32) */
    int *flags; /* VU_FL_* per finding */
    char arch_name[32], node[32], os[32];
    const char *arch;
    int archbit, opts, refresh;
    long cat_age, fam_age;
    int have_inv, have_cat, have_plan, http;
    int family;     /* /ISSINOHO given */
    int have_fam;   /* the feed was read (only when an ISSINOHO product is installed) */
    int no_vsi;     /* /ISSINOHO without VSI credentials: the VSI catalogue is skipped */
    char fam_err[200]; /* why the feed couldn't be read, for the report */
} ctx_t;

static void ctx_close(ctx_t *c)
{
    free(c->flags);
    vu_excl_free(&c->excl);
    if (c->have_fam)
        vu_family_free(&c->fam);
    if (c->have_plan)
        vu_plan_free(&c->pl);
    if (c->have_cat)
        vu_catalog_free(&c->cat);
    if (c->have_inv)
        vu_inventory_free(&c->inv);
    if (c->http)
        vu_http_cleanup();
    vu_session_end(&c->s);
    memset(c, 0, sizeof *c);
}

static int same_name(const char *a, const char *b)
{
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

/* A product name as typed: the PCSI name, or for an OpenVMS patch family the part
 * after the family code ("MISC" for VMS842L2A_MISC). */
static int name_matches(const char *product, const char *typed)
{
    const char *u;
    if (same_name(product, typed))
        return 1;
    return vu_is_os_patch_family(product) && (u = strchr(product, '_')) != NULL
           && same_name(u + 1, typed);
}

/* A package detail through the 24 h cache. Returns 0 or a message value. */
static unsigned int get_detail(ctx_t *c, long num, vu_detail *d)
{
    char dpath[96], err[512];
    char *json = NULL;
    long age;
    int rc;
    snprintf(dpath, sizeof dpath, "VUPDATE$ROOT:[CACHE]DETAIL_%ld.JSON", num);
    rc = cached(&c->s, dpath, DETAIL_MAX_AGE, c->refresh, fetch_det, &num, &json, &age);
    if (rc != VU_OK)
        return portal_msg(rc, c->s.err);
    rc = vu_detail_parse(json, d, err, sizeof err);
    free(json);
    if (rc != 0) {
        remove(dpath);
        return rc == -3 ? msg(VU__PORTAL, 1, err, 0) : msg(VU__BADREPLY, 1, "package detail", 0);
    }
    return 0;
}

/* The family feed (D32), through its 1 h cache: GitHub releases of the ISSINOHO
 * ports, as the family site publishes them. No credentials. On failure c->fam_err
 * says why and the run goes on without the family: a VSI check is never lost to it. */
static void family_open(ctx_t *c)
{
    const char *url = path_of("VUPDATE$FAMILY_URL", FAMILY_URL);
    char *json = NULL, err[200];
    int rc;
    c->fam_age = c->refresh ? -1 : age_of(FAMILY_CACHE);
    if (c->fam_age < 0 || c->fam_age >= FAMILY_MAX_AGE || !(json = slurp(FAMILY_CACHE, 8L << 20))) {
        vu_resp r;
        c->fam_age = -1;
        if (vu_http_request("GET", url, NULL, NULL, 8L << 20, &r) != 0) {
            snprintf(c->fam_err, sizeof c->fam_err, "%s: %s", url, r.err);
            return;
        }
        if (r.status != 200) {
            snprintf(c->fam_err, sizeof c->fam_err, "%s: HTTP %ld", url, r.status);
            vu_resp_free(&r);
            return;
        }
        json = r.data; /* not cached until it parses */
        r.data = NULL;
        rc = vu_family_parse(json, c->archbit, &c->fam, err, sizeof err);
        if (rc == 0 && write_file(FAMILY_CACHE, json) == 0)
            purge(FAMILY_CACHE);
    } else {
        rc = vu_family_parse(json, c->archbit, &c->fam, err, sizeof err);
        if (rc != 0)
            remove(FAMILY_CACHE);
    }
    free(json);
    if (rc != 0) {
        snprintf(c->fam_err, sizeof c->fam_err, "%s", rc == -2 ? "out of memory" : err);
        return;
    }
    c->have_fam = 1;
}

/* Inventory, catalogue (minos merged, D7), plan and flags. 0 or a message value. */
static unsigned int ctx_open(ctx_t *c)
{
    char cpath[96], err[512];
    const vu_product *osp;
    char *json = NULL;
    unsigned int st;
    size_t i;
    int rc;

    syi_str(SYI$_ARCH_NAME, c->arch_name, sizeof c->arch_name);
    syi_str(SYI$_SCSNODE, c->node, sizeof c->node);
    c->archbit = vu_arch_from_name(c->arch_name);
    c->arch = vu_arch_portal_name(c->archbit);
    if (c->archbit != VU_ARCH_X86 && c->archbit != VU_ARCH_AXP)
        return msg(VU__FAILED, 1, "VUPDATE supports x86-64 and Alpha only", 0);
    if ((st = inventory(&c->inv)) != 0)
        return st;
    c->have_inv = 1;
    /* The running version as PCSI names it (V8.4-2L2, E9.2-4): both have the
     * platform product OPENVMS; Alpha also the OS product VMS. */
    osp = vu_inventory_find(&c->inv, "OPENVMS");
    if (!osp || !osp->ver[0])
        osp = vu_inventory_find(&c->inv, "VMS");
    if (osp && osp->ver[0])
        strcpy(c->os, osp->ver);
    else
        syi_str(SYI$_VERSION, c->os, sizeof c->os);

    if (http_start() != 0)
        return msg(VU__FAILED, 1, "cannot initialise libcurl", 0);
    c->http = 1;
    /* /ISSINOHO matters only with an ISSINOHO product installed; otherwise it does
     * nothing at all: no fetch, no report lines (D32). */
    if (c->family && !vu_family_installed(&c->inv))
        c->family = 0;
    snprintf(cpath, sizeof cpath, "VUPDATE$ROOT:[CACHE]CATALOG_%s.JSON", c->arch);
    /* A family-only node, never signed in to VSI: the family is still checked. */
    {
        struct stat sb;
        long a = age_of(cpath);
        if (c->family && stat(store_path(), &sb) != 0 && (c->refresh || a < 0 || a >= CAT_MAX_AGE))
            c->no_vsi = 1;
    }
    if (c->no_vsi) {
        c->cat.e = NULL;
        c->cat.n = 0;
        c->cat_age = -1;
    } else {
        rc = cached(&c->s, cpath, CAT_MAX_AGE, c->refresh, fetch_cat, c->arch, &json, &c->cat_age);
        if (rc != VU_OK)
            return portal_msg(rc, c->s.err);
        rc = vu_catalog_parse(json, &c->cat, err, sizeof err);
        free(json);
        if (rc != 0) {
            remove(cpath);
            return rc == -3 ? msg(VU__PORTAL, 1, err, 0) : msg(VU__BADREPLY, 1, "catalogue", 0);
        }
    }
    c->have_cat = 1;

    /* Catalogue rows carry only the first minos of a patch (D7). */
    for (i = 0; i < c->cat.n; i++) {
        static vu_detail d;
        if (!vu_patch_needs_detail(&c->cat.e[i], c->os))
            continue;
        if ((st = get_detail(c, c->cat.e[i].package_number, &d)) != 0)
            return st;
        vu_entry_set_minos(&c->cat.e[i], &d);
    }

    if (vu_plan_build(&c->inv, &c->cat, c->os, c->archbit, c->opts, &c->pl) != 0)
        return msg(VU__FAILED, 1, "out of memory", 0);
    c->have_plan = 1;
    if (c->family) {
        family_open(c);
        if (!c->have_fam)
            msg(VU__FAMILY, 1, c->fam_err, 0);
        else if (vu_plan_add_family(&c->inv, &c->fam.cat, c->archbit, c->opts, &c->pl) != 0)
            return msg(VU__FAILED, 1, "out of memory", 0);
    }
    c->flags = (int *)calloc(c->pl.n ? c->pl.n : 1, sizeof *c->flags);
    if (!c->flags)
        return msg(VU__FAILED, 1, "out of memory", 0);
    /* Patches: flags from their detail; updates: from the catalogue text. */
    for (i = 0; i < c->pl.n; i++) {
        const vu_finding *f = &c->pl.f[i];
        static vu_detail d;
        if (!f->entry || !vu_finding_actionable(f->kind) || f->entry->type == VU_T_FAMILY)
            continue;
        if (f->kind == VU_F_PATCH) {
            if ((st = get_detail(c, f->entry->package_number, &d)) != 0)
                return st;
            c->flags[i] = VU_FL_DETAIL | (d.security ? VU_FL_SECURITY : 0)
                          | (d.restart_required == 1 ? VU_FL_REBOOT : 0);
        } else if (vu_text_is_security(f->entry->description)) {
            c->flags[i] = VU_FL_SECURITY;
        }
    }
    if ((st = excl_load(&c->excl)) != 0)
        return st;
    vu_plan_exclude(&c->pl, &c->excl);
    return 0;
}

static void ctx_options(ctx_t *c)
{
    memset(c, 0, sizeof *c); /* the session signs in on the first portal request */
    c->refresh = present("REFRESH");
    c->family = present("ISSINOHO");
    if (present("FIELD_TEST"))
        c->opts |= VU_OPT_FIELD_TEST;
}

/* ---------- CHECK ---------- */

static void licence_report(ctx_t *c, FILE *out);

static unsigned int do_check(void)
{
    ctx_t c;
    char line[160], outspec[256], when[32];
    int only_sec = present("SECURITY"), show_all = present("ALL");
    unsigned int st;
    size_t i, k, nact = 0, nvsi = 0;
    FILE *out = stdout;
    time_t now = time(NULL);
    /* Report order (vu_plan's sort order), not the enum's. */
    static const vu_find_t order[] = {VU_F_OSUPGRADE, VU_F_PATCH, VU_F_UPDATE, VU_F_CURRENT,
                                      VU_F_NOTINCAT};

    ctx_options(&c);
    if ((st = ctx_open(&c)) != 0) {
        ctx_close(&c);
        return st;
    }
    if (value("OUTPUT", outspec, sizeof outspec) && !(out = fopen(outspec, "w"))) {
        ctx_close(&c);
        return msg(VU__FAILED, 1, "cannot create the /OUTPUT file", 0);
    }
    strftime(when, sizeof when, "%d-%b-%Y %H:%M", localtime(&now));
    fprintf(out, "VUPDATE CHECK on %s: OpenVMS %s %s, %s\n", c.node, c.os, c.arch_name, when);
    if (c.no_vsi)
        fprintf(out, "VSI catalogue: not checked (no VUPDATE LOGIN on this node)\n");
    else if (c.cat_age >= 0)
        fprintf(out, "VSI catalogue: %lu kits (cached %ld min ago; /REFRESH to fetch now)\n",
                (unsigned long)c.cat.n, c.cat_age / 60);
    else
        fprintf(out, "VSI catalogue: %lu kits (fetched now)\n", (unsigned long)c.cat.n);
    /* The nightly job skips this line as it does the one above. A feed that failed
     * is reported as a finding instead, so the nightly job notices. */
    if (c.have_fam && c.fam_age >= 0)
        fprintf(out, "ISSINOHO family: %lu products, %lu kits for %s (cached %ld min ago)\n",
                (unsigned long)vu_family_products(&c.fam), (unsigned long)c.fam.cat.n, c.arch,
                c.fam_age / 60);
    else if (c.have_fam)
        fprintf(out, "ISSINOHO family: %lu products, %lu kits for %s (fetched now)\n",
                (unsigned long)vu_family_products(&c.fam), (unsigned long)c.fam.cat.n, c.arch);
    if (only_sec)
        fprintf(out, "Showing security fixes only (/SECURITY).\n");
    for (k = 0; k < sizeof order / sizeof order[0]; k++) {
        int head = 0;
        for (i = 0; i < c.pl.n; i++) {
            const vu_finding *f = &c.pl.f[i];
            if (f->kind != order[k] || (!vu_finding_actionable(f->kind) && !show_all)
                || f->excluded || (f->entry && f->entry->type == VU_T_FAMILY))
                continue;
            if (only_sec && !(c.flags[i] & VU_FL_SECURITY))
                continue;
            if (!head) {
                fprintf(out, "\n%s\n", vu_report_heading(f->kind));
                head = 1;
            }
            vu_report_line(f, c.flags[i], line, sizeof line);
            fprintf(out, "%s\n", line);
        }
    }
    /* The family (D32): its own sections, after VSI's kits. Family kits carry no
     * security flag, so /SECURITY leaves them out. */
    if (c.family && !only_sec) {
        int pass;
        if (!c.have_fam)
            fprintf(out, "\n(ISSINOHO family not checked: %s)\n", c.fam_err);
        for (pass = 0; pass < 2 && c.have_fam; pass++) {
            int head = 0;
            if (pass == 1 && !show_all)
                break;
            for (i = 0; i < c.pl.n; i++) {
                const vu_finding *f = &c.pl.f[i];
                if (!f->entry || f->entry->type != VU_T_FAMILY || f->excluded
                    || f->kind != (pass ? VU_F_CURRENT : VU_F_UPDATE))
                    continue;
                if (!head)
                    fprintf(out, "\n%s\n", pass ? "ISSINOHO family, up to date"
                                                 : "Updates from the ISSINOHO family (GitHub)");
                head = 1;
                vu_report_line(f, 0, line, sizeof line);
                fprintf(out, "%s\n", line);
            }
        }
    }
    /* Licences (D31): read-only, not in the exit status. */
    if (!only_sec)
        licence_report(&c, out);
    /* Excluded findings last, under their own heading: the nightly job reads no
     * further (D29). */
    {
        int head = 0;
        for (i = 0; i < c.pl.n; i++) {
            const vu_finding *f = &c.pl.f[i];
            if (!f->excluded || (only_sec && !(c.flags[i] & VU_FL_SECURITY)))
                continue;
            if (!head) {
                fprintf(out, "\nExcluded on this node (VUPDATE EXCLUDE; not counted)\n");
                head = 1;
            }
            vu_report_line(f, c.flags[i], line, sizeof line);
            fprintf(out, "%s  [%s]\n", line, f->excluded == VU_X_HOLD ? "held" : "excluded");
        }
    }
    for (i = 0; i < c.pl.n; i++) {
        if (c.pl.f[i].installed && c.pl.f[i].kind != VU_F_PATCH
            && !(c.pl.f[i].entry && c.pl.f[i].entry->type == VU_T_FAMILY))
            nvsi++;
        if (vu_finding_actionable(c.pl.f[i].kind) && !c.pl.f[i].excluded
            && (!only_sec || (c.flags[i] & VU_FL_SECURITY)))
            nact++;
    }
    if (!show_all)
        fprintf(out, "\n(/ALL also lists the products that are up to date or not in the "
                     "catalogue.)\n");
    if (out != stdout)
        fclose(out);
    ctx_close(&c);
    return nact ? msg_n(VU__UPDATES, (unsigned int)nact) : msg_n(VU__CURRENT, (unsigned int)nvsi);
}

/* ---------- SHOW ---------- */

static int prereq_applies(const ctx_t *c, const vu_prereq *q);

static const char *type_name(char t)
{
    switch (t) {
    case VU_T_PATCH: return "patch (ECO)";
    case VU_T_LP: return "layered product";
    case VU_T_OPEN: return "open source";
    case VU_T_OS: return "OpenVMS";
    case VU_T_LICENCE: return "licence bundle";
    case VU_T_WINDOWS: return "Windows tool";
    default: return "?";
    }
}

/* Print text wrapped at 76 columns with an indent, whitespace collapsed. */
static void wrap(const char *t, const char *indent)
{
    size_t col = 0, il = strlen(indent);
    while (*t) {
        size_t wl = 0;
        while (*t && isspace((unsigned char)*t))
            t++;
        while (t[wl] && !isspace((unsigned char)t[wl]))
            wl++;
        if (!wl)
            break;
        if (col && col + 1 + wl > 76) {
            printf("\n");
            col = 0;
        }
        if (!col) {
            printf("%s", indent);
            col = il;
        } else {
            printf(" ");
            col++;
        }
        printf("%.*s", (int)wl, t);
        col += wl;
        t += wl;
    }
    if (col)
        printf("\n");
}

static void mb(unsigned long bytes, char *buf, size_t sz)
{
    snprintf(buf, sz, "%lu.%lu MB", bytes / 1048576UL, (bytes % 1048576UL) * 10 / 1048576UL);
}

static unsigned int do_show(void)
{
    ctx_t c;
    char name[64], size[32];
    const vu_entry *target = NULL;
    const vu_product *have;
    static vu_detail d;
    unsigned int st;
    size_t i;
    int j, others = 0;

    value("PRODUCT", name, sizeof name);
    ctx_options(&c);
    if ((st = ctx_open(&c)) != 0) {
        ctx_close(&c);
        return st;
    }
    /* A short patch name ("MISC") means this OpenVMS version's family kit. */
    for (i = 0; i < c.cat.n; i++) {
        char fam[16];
        if (!same_name(c.cat.e[i].product, name) && name_matches(c.cat.e[i].product, name)
            && vu_patch_family_os(c.cat.e[i].product, fam, sizeof fam) && same_name(fam, c.os)) {
            strncpy(name, c.cat.e[i].product, sizeof name - 1);
            break;
        }
    }
    /* The planned target, else the newest applicable kit, else the newest kit. */
    for (i = 0; i < c.pl.n; i++)
        if (c.pl.f[i].entry && same_name(c.pl.f[i].entry->product, name))
            target = c.pl.f[i].entry;
    for (i = 0; i < c.cat.n && !target; i++) {
        const vu_entry *e = &c.cat.e[i];
        size_t k;
        if (!same_name(e->product, name) || !vu_entry_applies(e, c.os, c.archbit))
            continue;
        for (k = 0; k < c.cat.n; k++)
            if (same_name(c.cat.e[k].product, name) && vu_entry_applies(&c.cat.e[k], c.os, c.archbit)
                && vu_ver_cmp(c.cat.e[k].ver, e->ver) > 0)
                break;
        if (k == c.cat.n)
            target = e;
    }
    if (!target) {
        const vu_entry *best = NULL;
        for (i = 0; i < c.cat.n; i++)
            if (same_name(c.cat.e[i].product, name)
                && (!best || vu_ver_cmp(c.cat.e[i].ver, best->ver) > 0))
                best = &c.cat.e[i];
        target = best;
    }
    if (!target) {
        ctx_close(&c);
        return msg(VU__NOTFOUND, 2, name, "not in the VSI catalogue for this architecture");
    }
    if ((st = get_detail(&c, target->package_number, &d)) != 0) {
        ctx_close(&c);
        return st;
    }
    have = vu_inventory_find(&c.inv, target->product);
    printf("%s (%s)\n", target->kitname, type_name(target->type));
    printf("  Installed:        %s\n", have ? have->ver : "(not installed)");
    printf("  This kit:         %s, released %s%s\n", target->ver,
           target->release_date[0] ? target->release_date : "?",
           vu_ver_is_release(target->ver) ? "" : " (field test)");
    printf("  For this node:    %s (OpenVMS %s)\n",
           vu_entry_applies(target, c.os, c.archbit) ? "yes" : "NO", c.os);
    printf("  OpenVMS versions:");
    for (j = 0; j < d.entry.nminos; j++)
        printf("%s %s", j ? "," : "", d.entry.minos[j]);
    printf("%s\n", d.entry.nminos ? "" : " (any)");
    printf("  Restart required: %s\n",
           d.restart_required == 1 ? "yes" : d.restart_required == 0 ? "no" : "not given");
    printf("  Security fix:     %s\n", d.security ? "yes (by its description)" : "not stated");
    for (j = 0; j < d.nfiles; j++) {
        mb((unsigned long)d.files[j].size, size, sizeof size);
        printf("  File:             %s, %s, MD5 %s\n", d.files[j].save_as, size,
               d.files[j].md5[0] ? d.files[j].md5 : "(none given)");
    }
    for (j = 0; j < d.nprereq; j++)
        printf("  Needs first:      %s%s\n", d.prereq[j].kitname,
               !prereq_applies(&c, &d.prereq[j])               ? " (for another OpenVMS version)"
               : vu_prereq_installed(&c.inv, d.prereq[j].kitname) ? " (installed)"
                                                                 : "");
    for (i = 0; i < c.cat.n; i++) {
        const vu_entry *e = &c.cat.e[i];
        if (e == target || !same_name(e->product, name))
            continue;
        printf("%s %s%s", others++ ? "," : "  Other kits:      ", e->ver,
               vu_ver_is_release(e->ver) ? "" : " (field test)");
    }
    if (others)
        printf("\n");
    printf("\n");
    wrap(d.description[0] ? d.description : target->description, "  ");
    ctx_close(&c);
    return SS$_NORMAL;
}

/* ---------- UPGRADE ---------- */

#define MAX_JOBS 64

typedef struct {
    const vu_entry *e;
    vu_detail d;
    int prereq_only;  /* added as a prerequisite of another kit */
    int reboot;
    const char *blocked; /* why it can't be installed in this run, or NULL */
    char dir[256];    /* kit directory */
    char kitfile[128];
    int nfirst;          /* kits from the same archive to install first (N22) */
    char first[4][128];
} job_t;

static job_t *jobs;
static size_t njobs;

static int job_index(long package_number)
{
    size_t i;
    for (i = 0; i < njobs; i++)
        if (jobs[i].e->package_number == package_number)
            return (int)i;
    return -1;
}

/* Add a job for entry e; fetches its detail. 0, or a message value. */
static unsigned int add_job(ctx_t *c, const vu_entry *e, int prereq_only)
{
    job_t *j;
    unsigned int st;
    if (job_index(e->package_number) >= 0)
        return 0;
    if (njobs == MAX_JOBS)
        return msg(VU__FAILED, 1, "too many kits in one UPGRADE", 0);
    j = &jobs[njobs];
    memset(j, 0, sizeof *j);
    j->e = e;
    j->prereq_only = prereq_only;
    if (e->type == VU_T_FAMILY) {
        /* A family kit has no portal detail: one file, no prerequisites (D32). */
        const vu_famkit *k = vu_family_kit(&c->fam, e);
        if (!k)
            return msg(VU__FAILED, 1, "family kit not found", 0);
        j->d.entry = *e;
        j->d.restart_required = 0;
        j->d.nfiles = 1;
        strncpy(j->d.files[0].filename, k->file, sizeof j->d.files[0].filename - 1);
        strncpy(j->d.files[0].save_as, k->file, sizeof j->d.files[0].save_as - 1);
        j->d.files[0].size = k->size;
        njobs++;
        return 0;
    }
    if ((st = get_detail(c, e->package_number, &j->d)) != 0)
        return st;
    j->reboot = j->d.restart_required == 1;
    njobs++;
    return 0;
}

/* Does a prerequisite apply to this node? Patch details list the variants for
 * several OpenVMS versions (an L2 kit names both VMS842L1A_NOTARY and
 * VMS842L2A_NOTARY, N19): one made for another version is skipped. */
static int prereq_applies(const ctx_t *c, const vu_prereq *q)
{
    char prod[48], ver[48], fam[16];
    size_t k;
    for (k = 0; k < c->cat.n; k++)
        if (c->cat.e[k].package_number == q->package_number)
            return vu_entry_applies(&c->cat.e[k], c->os, c->archbit);
    if (vu_kitname_decode(q->kitname, prod, sizeof prod, ver, sizeof ver)
        && vu_patch_family_os(prod, fam, sizeof fam))
        return same_name(fam, c->os);
    return 1;
}

/* VMS directory for a kit under the work directory: [KITS] + .<kitname>. */
static int kit_dir(const char *work, const char *kitname, char *out, size_t sz)
{
    char sub[80];
    size_t i, n = strlen(work);
    if (n < 2 || work[n - 1] != ']')
        return -1;
    for (i = 0; kitname[i] && i < sizeof sub - 1; i++)
        sub[i] = isalnum((unsigned char)kitname[i]) ? (char)toupper((unsigned char)kitname[i]) : '_';
    sub[i] = '\0';
    if (n + 1 + i + 1 >= sz)
        return -1;
    snprintf(out, sz, "%.*s.%s]", (int)(n - 1), work, sub);
    return 0;
}

static int make_dir(const char *dir)
{
    struct dsc$descriptor_s d;
    dsc(&d, dir, strlen(dir));
    return (lib$create_dir(&d, 0, 0, 0, 0, 0) & 1) ? 0 : -1;
}

/* Delete a kit directory's files and the directory itself. */
static void remove_dir(const char *dir)
{
    char spec[300], cmd[400];
    struct dsc$descriptor_s dc;
    unsigned int flags = CLI$M_NOCLISYM | CLI$M_NOKEYPAD, status = 0;
    size_t n = strlen(dir);
    const char *dot;
    /* DELETE dir*.*;* then the .DIR file in the parent. */
    snprintf(cmd, sizeof cmd, "DELETE/NOLOG/NOCONFIRM %s*.*;*", dir);
    dsc(&dc, cmd, strlen(cmd));
    lib$spawn(&dc, 0, 0, &flags, 0, 0, &status, 0, 0, 0, 0, 0, 0);
    dot = dir + n - 1;
    while (dot > dir && *dot != '.' && *dot != '[')
        dot--;
    if (*dot == '.') {
        snprintf(spec, sizeof spec, "%.*s]%.*s.DIR;1", (int)(dot - dir), dir,
                 (int)(n - 2 - (size_t)(dot - dir)), dot + 1);
        snprintf(cmd, sizeof cmd, "SET SECURITY/PROTECTION=(O:RWED) %s", spec);
        dsc(&dc, cmd, strlen(cmd));
        lib$spawn(&dc, 0, 0, &flags, 0, 0, &status, 0, 0, 0, 0, 0, 0);
        snprintf(cmd, sizeof cmd, "DELETE/NOLOG/NOCONFIRM %s", spec);
        dsc(&dc, cmd, strlen(cmd));
        lib$spawn(&dc, 0, 0, &flags, 0, 0, &status, 0, 0, 0, 0, 0, 0);
    }
}

typedef struct {
    const char *dir;
    int nkits;
    char kitfile[8][128]; /* the first 8 PCSI kits in the archive */
    char attrs[8][64];    /* SET FILE/ATTRIBUTE values to give each afterwards, or "" */
} unzip_ctx;

/* A PCSI kit gets the record format the ZIP recorded for it: ZIPs made on OpenVMS
 * carry it, and PCSI's signature check covers it (CXX V10.1-4 is fixed 512 with
 * RAT=CR and fails validation as RAT=NONE; N35, D33). The data is always written
 * with RAT=NONE, the one way the C RTL writes binary records byte for byte (with
 * RAT=CR it lost the last 512-byte record); the recorded attributes are set
 * afterwards (set_attrs). Without a record, compressed kits are fixed 512-byte
 * records, as VSI's instructions for transferred kits ask (D16), plain .PCSI kits
 * fixed 8192, the format PCSI itself gives them (D26). Other files are stream
 * files. */
static FILE *open_member(const char *name, const vu_rms_attr *a, void *user)
{
    unzip_ctx *u = (unzip_ctx *)user;
    char path[400], rfm[16], mrs[16];
    int kind = vu_kitfile_kind(name), fd, k = u->nkits;
    snprintf(path, sizeof path, "%s%s", u->dir, name);
    if (kind != VU_KF_PCSI && kind != VU_KF_COMPRESSED)
        return fopen(path, "wb");
    if (k < 8) {
        strncpy(u->kitfile[k], name, sizeof u->kitfile[0] - 1);
        u->attrs[k][0] = '\0';
    }
    u->nkits++;
    if (a && a->rfm == VU_RFM_FIX && (a->lrl > 0 || a->mrs > 0)) {
        int size = a->lrl > 0 ? a->lrl : a->mrs;
        snprintf(rfm, sizeof rfm, "rfm=fix");
        snprintf(mrs, sizeof mrs, "mrs=%d", size);
        if (k < 8 && (a->rat & (VU_RAT_FTN | VU_RAT_CR | VU_RAT_PRN | VU_RAT_BLK))) {
            char *t = u->attrs[k];
            snprintf(t, sizeof u->attrs[0], "RFM:FIX,LRL:%d,MRS:%d", size, size);
            if (a->rat & VU_RAT_FTN)
                strcat(t, ",RAT:FTN");
            if (a->rat & VU_RAT_CR)
                strcat(t, ",RAT:CR");
            if (a->rat & VU_RAT_PRN)
                strcat(t, ",RAT:PRN");
            if (a->rat & VU_RAT_BLK)
                strcat(t, ",RAT:BLK");
        }
    } else if (a && a->rfm == VU_RFM_STMLF && !a->rat) {
        snprintf(rfm, sizeof rfm, "rfm=stmlf");
        snprintf(mrs, sizeof mrs, "mrs=0");
    } else {
        /* None recorded, or one VUPDATE doesn't reproduce: as before (D16, D26). */
        strcpy(rfm, "rfm=fix");
        strcpy(mrs, kind == VU_KF_PCSI ? "mrs=8192" : "mrs=512");
    }
    /* open() takes the RMS keywords (fopen is two-argument under /STANDARD=C99). */
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0, rfm, mrs, "rat=none");
    return fd < 0 ? NULL : fdopen(fd, "wb");
}

/* Give the unpacked kits the record attributes their ZIP recorded (open_member).
 * 0, or a message value. */
static unsigned int set_attrs(const unzip_ctx *u)
{
    int k;
    for (k = 0; k < u->nkits && k < 8; k++) {
        char cmd[400];
        struct dsc$descriptor_s dc;
        unsigned int st, status = 0, flags = CLI$M_NOCLISYM | CLI$M_NOKEYPAD;
        if (!u->attrs[k][0])
            continue;
        snprintf(cmd, sizeof cmd, "SET FILE/ATTRIBUTE=(%s) %s%s", u->attrs[k], u->dir,
                 u->kitfile[k]);
        dsc(&dc, cmd, strlen(cmd));
        st = lib$spawn(&dc, 0, 0, &flags, 0, 0, &status, 0, 0, 0, 0, 0, 0);
        if (!(st & 1) || !(status & 1))
            return msg(VU__KIT, 2, u->kitfile[k], "SET FILE/ATTRIBUTE failed: the kit is kept");
    }
    return 0;
}

/* Download one of a kit's files to path and check its MD5. 0 or a message value. */
/* The version a job's downloads name: from the detail's minos list (fuller than
 * the catalogue row's), else the row's. */
static const char *job_os(const ctx_t *c, const job_t *j)
{
    return vu_entry_os_for(j->d.entry.nminos > 0 ? &j->d.entry : j->e, c->os);
}

static unsigned int download_file(ctx_t *c, const vu_file *f, const char *os, const char *path,
                                  int quiet)
{
    char hex[33], size[32];
    unsigned long bytes = 0;
    FILE *out;
    int rc;
    if (!c->s.user[0] && (cred_status = load_session(&c->s)) != 0)
        return cred_status;
    if (!quiet) {
        mb((unsigned long)f->size, size, sizeof size);
        printf("  downloading %s (%s) ...\n", f->save_as, size);
        fflush(stdout);
    }
    if (!(out = fopen(path, "wb")))
        return msg(VU__KIT, 2, path, "cannot create the file");
    rc = vu_portal_download(&c->s, f->file_number, os, f->save_as, out, &bytes);
    if (fclose(out) != 0 && rc == VU_OK) {
        rc = VU_E_NET;
        strcpy(c->s.err, "cannot write the kit file (disk full?)");
    }
    if (rc != VU_OK) {
        remove(path);
        return portal_msg(rc, c->s.err);
    }
    if (f->md5[0]) {
        if (vu_md5_file(path, hex) != 0)
            return msg(VU__KIT, 2, path, "cannot read back the download");
        if (!same_name(hex, f->md5)) {
            remove(path);
            return msg(VU__MD5, 2, f->save_as, f->md5);
        }
        if (!quiet)
            printf("  MD5 %s matches\n", hex);
    } else if (!quiet) {
        printf("  (the portal gives no MD5 for %s: not verified)\n", f->save_as);
    }
    return 0;
}

/* The release notes (.TXT among the kit's files), cached by file number; their
 * KIT DEPENDENCIES are added to the job's prerequisites (N22). 0 or a message. */
static unsigned int notes_prereqs(ctx_t *c, job_t *j)
{
    char names[VU_MAXPREREQ][64], path[96];
    char *text;
    int k, n, q;
    unsigned int st;
    for (k = 0; k < j->d.nfiles; k++) {
        const vu_file *f = &j->d.files[k];
        size_t l = strlen(f->save_as);
        if (l > 4 && same_name(f->save_as + l - 4, ".TXT"))
            break;
    }
    if (k == j->d.nfiles)
        return 0; /* no release notes offered */
    snprintf(path, sizeof path, "VUPDATE$ROOT:[CACHE]NOTES_%ld.TXT", j->d.files[k].file_number);
    if (age_of(path) < 0 && (st = download_file(c, &j->d.files[k], job_os(c, j), path, 1)) != 0)
        return st;
    if (!(text = slurp(path, 4L << 20)))
        return 0;
    n = vu_notes_dependencies(text, names, VU_MAXPREREQ);
    free(text);
    for (q = 0; q < n && j->d.nprereq < VU_MAXPREREQ; q++) {
        vu_prereq *p;
        int have = 0, x;
        size_t e;
        for (x = 0; x < j->d.nprereq; x++)
            if (same_name(j->d.prereq[x].kitname, names[q]))
                have = 1;
        if (have)
            continue;
        p = &j->d.prereq[j->d.nprereq++];
        memset(p, 0, sizeof *p);
        strncpy(p->kitname, names[q], sizeof p->kitname - 1);
        printf("  %s: its release notes also need %s\n", j->e->kitname, names[q]);
        if (vu_prereq_installed(&c->inv, names[q]))
            continue;
        /* The named kit, or the newest applicable catalogue kit of that product at
         * that version or later (a note may name a kit since superseded). */
        {
            char prod[48], ver[48];
            const vu_entry *best = NULL;
            if (vu_kitname_decode(names[q], prod, sizeof prod, ver, sizeof ver))
                for (e = 0; e < c->cat.n; e++) {
                    const vu_entry *ce = &c->cat.e[e];
                    if (!same_name(ce->product, prod) || vu_ver_cmp(ce->ver, ver) < 0
                        || !vu_entry_applies(ce, c->os, c->archbit))
                        continue;
                    if (!best || vu_ver_cmp(ce->ver, best->ver) > 0)
                        best = ce;
                }
            if (best) {
                p->package_number = best->package_number;
                strncpy(p->kitname, best->kitname, sizeof p->kitname - 1);
            }
        }
    }
    return 0;
}

/* A family kit (D32): the release's SHA256SUMS, then the .PCSI from GitHub into
 * the kit directory, its SHA-256 checked, then given the fixed 8192-byte record
 * format PCSI needs (as the family's READMEs do by hand). 0 or a message value. */
static unsigned int fetch_family_job(ctx_t *c, job_t *j)
{
    const vu_famkit *k = vu_family_kit(&c->fam, j->e);
    char path[400], spath[400], want[65], got[65], size[32], cmd[500];
    char *sums;
    struct dsc$descriptor_s dc;
    unsigned int status = 0, st, flags = CLI$M_NOCLISYM | CLI$M_NOKEYPAD;
    vu_resp r;
    FILE *out;
    int rc;
    if (!k)
        return msg(VU__FAILED, 1, "family kit not found", 0);
    if (!k->sums_url[0])
        return msg(VU__KIT, 2, k->file, "its GitHub release has no SHA256SUMS: not downloaded");
    snprintf(spath, sizeof spath, "%sSHA256SUMS.TXT", j->dir);
    if (!(out = fopen(spath, "wb")))
        return msg(VU__KIT, 2, spath, "cannot create the file");
    rc = vu_http_download(k->sums_url, NULL, out, &r);
    fclose(out);
    if (rc != 0 || r.status != 200) {
        char why[300];
        if (rc != 0)
            snprintf(why, sizeof why, "SHA256SUMS: %s", r.err);
        else
            snprintf(why, sizeof why, "SHA256SUMS: HTTP %ld", r.status);
        free(r.data);
        remove(spath);
        return msg(VU__KIT, 2, k->file, why);
    }
    free(r.data);
    sums = slurp(spath, 1L << 20);
    while (remove(spath) == 0)
        ;
    rc = sums && vu_sha256sums_find(sums, k->file, want);
    free(sums);
    if (!rc)
        return msg(VU__KIT, 2, k->file, "not listed in its release's SHA256SUMS: not downloaded");

    snprintf(path, sizeof path, "%s%s", j->dir, k->file);
    mb((unsigned long)k->size, size, sizeof size);
    printf("  downloading %s (%s) from GitHub, %s %s ...\n", k->file, size, k->repo, k->tag);
    fflush(stdout);
    if (!(out = fopen(path, "wb")))
        return msg(VU__KIT, 2, path, "cannot create the file");
    rc = vu_http_download(k->url, NULL, out, &r);
    if (fclose(out) != 0 && rc == 0) {
        rc = -1;
        strcpy(r.err, "cannot write the kit file (disk full?)");
    }
    if (rc != 0 || r.status != 200) {
        char why[300];
        if (rc != 0)
            snprintf(why, sizeof why, "download failed: %s", r.err);
        else
            snprintf(why, sizeof why, "download failed: HTTP %ld", r.status);
        free(r.data);
        remove(path);
        return msg(VU__KIT, 2, k->file, why);
    }
    free(r.data);
    if (vu_sha256_file(path, got) != 0)
        return msg(VU__KIT, 2, path, "cannot read back the download");
    if (strcmp(got, want) != 0) {
        remove(path);
        return msg(VU__SHA256, 2, k->file, want);
    }
    printf("  SHA-256 %s matches SHA256SUMS\n", got);
    snprintf(cmd, sizeof cmd, "SET FILE/ATTRIBUTE=(RFM:FIX,LRL:8192,MRS:8192,RAT:NONE) %s", path);
    dsc(&dc, cmd, strlen(cmd));
    st = lib$spawn(&dc, 0, 0, &flags, 0, 0, &status, 0, 0, 0, 0, 0, 0);
    if (!(st & 1) || !(status & 1))
        return msg(VU__KIT, 2, path, "SET FILE/ATTRIBUTE failed: the kit is kept");
    strncpy(j->kitfile, k->file, sizeof j->kitfile - 1);
    printf("  kit: %s%s\n", j->dir, j->kitfile);
    return 0;
}

/* Download, verify and unpack one job into its directory. 0 or a message value. */
static unsigned int fetch_job(ctx_t *c, job_t *j, const char *work)
{
    int k;
    if (kit_dir(work, j->e->kitname, j->dir, sizeof j->dir) != 0)
        return msg(VU__KIT, 2, work, "/WORK must be a directory such as DEV:[DIR]");
    if (make_dir(j->dir) != 0)
        return msg(VU__KIT, 2, j->dir, "cannot create the directory");
    if (j->e->type == VU_T_FAMILY)
        return fetch_family_job(c, j);
    for (k = 0; k < j->d.nfiles; k++) {
        const vu_file *f = &j->d.files[k];
        char path[400], err[256];
        unsigned int st;
        int n;
        unzip_ctx u;
        if (!f->save_as[0] || strpbrk(f->save_as, ":[]<>/\\") || strstr(f->save_as, ".."))
            return msg(VU__KIT, 2, j->e->kitname, "the portal gave an unusable file name");
        snprintf(path, sizeof path, "%s%s", j->dir, f->save_as);
        if ((st = download_file(c, f, job_os(c, j), path, 0)) != 0)
            return st;
        if (vu_kitfile_kind(f->save_as) != VU_KF_NONE) {
            strncpy(j->kitfile, f->save_as, sizeof j->kitfile - 1);
            continue;
        }
        n = (int)strlen(f->save_as);
        if (!(n > 4 && same_name(f->save_as + n - 4, ".ZIP"))
            && !(n > 7 && same_name(f->save_as + n - 7, ".ZIPEXE")))
            continue; /* release notes and the like stay as they are */
        memset(&u, 0, sizeof u);
        u.dir = j->dir;
        n = vu_unzip(path, open_member, &u, err, sizeof err);
        if (n < 0)
            return msg(VU__KIT, 2, f->save_as, err);
        if ((st = set_attrs(&u)) != 0)
            return st;
        while (remove(path) == 0)
            ;
        if (j->e->type == VU_T_LICENCE) {
            printf("  unpacked %d file%s into %s\n", n, n == 1 ? "" : "s", j->dir);
            continue; /* PAKs, no PCSI kit (D31) */
        }
        if (u.nkits == 0)
            return msg(VU__KIT, 2, f->save_as, "holds no PCSI kit");
        if (u.nkits > 8)
            return msg(VU__KIT, 2, f->save_as, "holds more than 8 PCSI kits");
        /* Several kits (PWDMGMT's container also carries the PCSI patches it
         * recommends): use the one for this product, list the others. */
        {
            int x, pick = u.nkits == 1 ? 0 : -1;
            for (x = 0; x < u.nkits && pick < 0; x++) {
                char pr[32], ba[16], pd[64];
                if (vu_kitfile_parse(u.kitfile[x], pr, sizeof pr, ba, sizeof ba, pd, sizeof pd)
                    && same_name(pd, j->e->product))
                    pick = x;
            }
            if (pick < 0)
                return msg(VU__KIT, 2, f->save_as, "holds several PCSI kits, none for this product");
            for (x = 0; x < u.nkits; x++) {
                char pr[32], ba[16], pd[64], fam[16];
                int named = 0, p;
                if (x == pick)
                    continue;
                /* Install it first when the kit's prerequisites (its release notes)
                 * name it, it is made for this OpenVMS version and isn't installed. */
                if (vu_kitfile_parse(u.kitfile[x], pr, sizeof pr, ba, sizeof ba, pd, sizeof pd)
                    && vu_patch_family_os(pd, fam, sizeof fam) && same_name(fam, c->os)
                    && !vu_inventory_find(&c->inv, pd) && j->nfirst < 4) {
                    for (p = 0; p < j->d.nprereq; p++) {
                        char dp[48], dv[48];
                        if (vu_kitname_decode(j->d.prereq[p].kitname, dp, sizeof dp, dv, sizeof dv)
                            && same_name(dp, pd))
                            named = 1;
                    }
                }
                if (named) {
                    strcpy(j->first[j->nfirst++], u.kitfile[x]);
                    printf("  also in the archive, installed first: %s\n", u.kitfile[x]);
                } else {
                    printf("  also in the archive (not installed): %s\n", u.kitfile[x]);
                }
            }
            strcpy(j->kitfile, u.kitfile[pick]);
        }
    }
    if (j->e->type == VU_T_LICENCE) {
        printf("  a licence bundle: nothing for PRODUCT INSTALL. Register its PAKs with VLMF\n"
               "  (GOLD A reads the LICENSE REGISTER procedure, the .TXT file) or LICENSE REGISTER.\n");
        return 0;
    }
    if (!j->kitfile[0])
        return msg(VU__KIT, 2, j->e->kitname, "no PCSI kit among its files");
    printf("  kit: %s%s\n", j->dir, j->kitfile);
    return 0;
}

/* PRODUCT INSTALL in a subprocess on this terminal. 0 or a message value. */
/* Set when the user accepted losing patch recovery data (asked, or
 * /DISCARD_RECOVERY_DATA); patched_this_run when this run installed a patch. */
static int recovery_ok, patched_this_run;

static int is_patch_kit(int type)
{
    return type == 4 || type == 7; /* patch, mandatory update */
}

/* vu_install_command's flags for a job: patches keep recovery data; family kits
 * carry no VSI signature, so no SIGNED_KIT (D32). */
static int job_ic(const job_t *j)
{
    return (j->e->type == VU_T_PATCH ? VU_IC_PATCH : 0)
           | (j->e->type == VU_T_FAMILY ? VU_IC_UNSIGNED : 0);
}

static unsigned int install_kit(job_t *j, const char *kitfile)
{
    char producer[32], base[16], product[64], cmd[600];
    struct dsc$descriptor_s dc;
    unsigned int st, status = 0, flags = CLI$M_NOCLISYM | CLI$M_NOKEYPAD;
    int ktype = vu_kitfile_type(kitfile);
    if (!vu_kitfile_parse(kitfile, producer, sizeof producer, base, sizeof base, product,
                          sizeof product))
        return msg(VU__KIT, 2, kitfile, "is not a producer-base-product-version kit name");
    /* Second line of defence (D25): a full kit (any type but patch, or none
     * given) is installed only when no recovery data would be lost, or the user
     * accepted that. */
    if (!is_patch_kit(ktype) && !recovery_ok) {
        char names[1][48];
        int np, sets = patched_this_run ? 1 : recovery_sets(names, 1, &np);
        if (sets != 0)
            return msg(VU__KIT, 2, product,
                       sets < 0 ? "not installed: can't tell whether it would delete patch "
                                  "recovery data (PRODUCT SHOW RECOVERY_DATA failed)"
                                : "not installed: it would delete patch recovery data "
                                  "(see /DISCARD_RECOVERY_DATA)");
    }
    /* SIGNED_KIT: PCSI refuses a kit whose VSI signature doesn't validate (D18);
     * family kits have none and were checked by SHA-256 instead (D32).
     * NOCONFIRM skips only PCSI's "these products?" question: the user has already
     * confirmed VUPDATE's list (or gave /NOCONFIRM). Kit questions are still asked. */
    if (vu_install_command(product, producer, base, j->dir, job_ic(j), cmd, sizeof cmd) != 0)
        return msg(VU__KIT, 2, kitfile, "the PRODUCT INSTALL command is too long");
    printf("  $ %s\n", cmd);
    fflush(stdout);
    log_change(cmd);
    dsc(&dc, cmd, strlen(cmd));
    st = lib$spawn(&dc, 0, 0, &flags, 0, 0, &status, 0, 0, 0, 0, 0, 0);
    {
        char done[120];
        snprintf(done, sizeof done, "  status %%X%08X: %s %s", (st & 1) ? status : st,
                 product, (st & 1) && (status & 1) ? "installed" : "NOT installed");
        log_change(done);
    }
    if (!(st & 1) || !(status & 1)) {
        char why[80];
        snprintf(why, sizeof why, "PRODUCT INSTALL failed (%%X%08X); the kit is kept",
                 (st & 1) ? status : st);
        return msg(VU__KIT, 2, product, why);
    }
    if (is_patch_kit(ktype))
        patched_this_run = 1;
    return 0;
}

/* The archive's kits to go first, then the kit itself, each its own PRODUCT INSTALL. */
static unsigned int install_job(job_t *j)
{
    unsigned int st;
    int x;
    for (x = 0; x < j->nfirst; x++)
        if ((st = install_kit(j, j->first[x])) != 0)
            return st;
    return install_kit(j, j->kitfile);
}

/* UPGRADE /DRY_RUN (D28): each kit's PRODUCT INSTALL command, nothing installed.
 * fetch: download and unpack (with /DOWNLOAD_ONLY), so the commands are the exact
 * ones from the .PCSI file names; else expected from the portal kit name. */
static unsigned int dry_run(ctx_t *c, const size_t *order, const char *work, int fetch)
{
    char cmd[600], producer[32], base[16], product[64];
    unsigned int n = 0;
    size_t i;
    int x;
    if (fetch && make_dir(work) != 0)
        return msg(VU__KIT, 2, work, "cannot create the work directory");
    if (fetch)
        printf("\nThe PRODUCT INSTALL commands, read from the downloaded kits:\n");
    else
        printf("\nThe PRODUCT INSTALL commands to expect. Product, producer and base system\n"
               "come from the portal's kit names; /DRY_RUN/DOWNLOAD_ONLY downloads the kits\n"
               "and shows the exact commands, with any other kits an archive installs first.\n");
    for (i = 0; i < njobs; i++) {
        job_t *j = &jobs[order[i]];
        int patch = job_ic(j);
        printf("\n[%lu/%lu] %s\n", (unsigned long)(i + 1), (unsigned long)njobs, j->e->kitname);
        if (fetch) {
            if (!j->kitfile[0] && fetch_job(c, j, work) != 0) {
                printf("  (not downloaded, so no command)\n");
                continue;
            }
            if (j->e->type == VU_T_LICENCE) {
                n++;
                continue; /* fetch_job said what to do with it */
            }
            for (x = 0; x <= j->nfirst; x++) {
                const char *kf = x < j->nfirst ? j->first[x] : j->kitfile;
                if (!vu_kitfile_parse(kf, producer, sizeof producer, base, sizeof base, product,
                                      sizeof product)
                    || vu_install_command(product, producer, base, j->dir, patch, cmd,
                                          sizeof cmd) != 0) {
                    msg(VU__KIT, 2, kf, "is not a producer-base-product-version kit name");
                    continue;
                }
                printf("  $ %s\n", cmd);
            }
        } else {
            if (kit_dir(work, j->e->kitname, j->dir, sizeof j->dir) != 0)
                return msg(VU__KIT, 2, work, "/WORK must be a directory such as DEV:[DIR]");
            vu_entry_kit_expect(j->e, vu_inventory_find(&c->inv, j->e->product), c->archbit,
                                producer, sizeof producer, base, sizeof base);
            if (vu_install_command(j->e->product, producer, base, j->dir, patch, cmd,
                                   sizeof cmd) == 0)
                printf("  $ %s\n", cmd);
        }
        n++;
    }
    if (fetch)
        printf("\nThe kits stay in %s.\n", work);
    return msg_n(VU__DRYRUN, n);
}

static unsigned int do_upgrade(void)
{
    ctx_t c;
    char names[16][64], work[256], line[120], size[32];
    int nnames = 0, all = present("ALL"), only_sec = present("SECURITY");
    int download_only = present("DOWNLOAD_ONLY"), confirm = present("CONFIRM");
    int patches = present("PATCHES"), updates = present("UPDATES");
    int reboot_ok = present("REBOOT"); /* /NOREBOOT: skip kits that need a restart */
    int discard = present("DISCARD_RECOVERY_DATA");
    int dry = present("DRY_RUN"); /* D28 */
    int family = present("ISSINOHO"), family_sel; /* D32 */
    const char *n_items[MAX_JOBS];
    const char *pre_names[MAX_JOBS][VU_MAXPREREQ];
    const char *const *pre_ptr[MAX_JOBS];
    int npre[MAX_JOBS];
    size_t order[MAX_JOBS], i, k;
    unsigned long total = 0;
    unsigned int st = 0;
    int done = 0, m;

    while (nnames < 16 && value("PRODUCT", names[nnames], sizeof names[nnames]))
        nnames++;
    /* A bare UPGRADE never means "everything" (the CLD used to refuse it with
     * DCL's unhelpful CONFLICT \NOP2\). */
    if (!nnames && !all && !only_sec && !patches && !updates && !family)
        return msg(VU__FAILED, 1, "say what to upgrade: a product name, or /ALL, /PATCHES, "
                                  "/UPDATES, /SECURITY or /ISSINOHO", 0);
    /* /ISSINOHO alone selects the family's updates; with other selectors it only
     * adds the family to what they choose from (/ALL, /UPDATES, names). */
    family_sel = family && !nnames && !all && !only_sec && !patches && !updates;
    if (!value("WORK", work, sizeof work))
        strcpy(work, "VUPDATE$ROOT:[KITS]");
    ctx_options(&c);
    if ((st = ctx_open(&c)) != 0) {
        ctx_close(&c);
        return st;
    }
    jobs = (job_t *)calloc(MAX_JOBS, sizeof *jobs);
    njobs = 0;
    if (!jobs) {
        ctx_close(&c);
        return msg(VU__FAILED, 1, "out of memory", 0);
    }

    /* Select. */
    for (i = 0; i < c.pl.n && !st; i++) {
        const vu_finding *f = &c.pl.f[i];
        int named = 0;
        for (m = 0; m < nnames; m++)
            if (f->entry && name_matches(f->entry->product, names[m]))
                named = 1;
        if (!vu_finding_actionable(f->kind)
            || !(all || named || (only_sec && (c.flags[i] & VU_FL_SECURITY))
                 || (patches && f->kind == VU_F_PATCH) || (updates && f->kind == VU_F_UPDATE)
                 || (family_sel && f->entry && f->entry->type == VU_T_FAMILY)))
            continue;
        /* Excluded (D29): skipped when selected by kind, refused when named. */
        if (f->excluded && named) {
            st = msg(VU__EXCLUDED, 1, f->entry->product, 0);
            break;
        }
        if (f->excluded) {
            printf("  skipped: %s %s (%s on this node)\n", f->entry->product, f->entry->ver,
                   f->excluded == VU_X_HOLD ? "held" : "excluded");
            continue;
        }
        if (f->kind == VU_F_OSUPGRADE) {
            printf("  %s %s: an OpenVMS upgrade, reported only (VUPDATE never installs one)\n",
                   f->entry->product, f->entry->ver);
            continue;
        }
        st = add_job(&c, f->entry, 0);
    }
    for (m = 0; m < nnames && !st; m++) {
        int found = 0;
        for (i = 0; i < njobs; i++)
            if (name_matches(jobs[i].e->product, names[m]))
                found = 1;
        for (i = 0; i < c.pl.n && !found; i++)
            if (c.pl.f[i].kind == VU_F_CURRENT && c.pl.f[i].installed
                && name_matches(c.pl.f[i].installed->name, names[m])) {
                msg(VU__NOTFOUND, 2, names[m], "is up to date");
                found = 1;
            }
        /* A licence bundle (D31): downloaded and unpacked only. */
        for (k = 0; k < c.cat.n && !found; k++) {
            const vu_entry *e = &c.cat.e[k];
            if (e->type != VU_T_LICENCE || !name_matches(e->product, names[m])
                || !vu_entry_applies(e, c.os, c.archbit))
                continue;
            found = 1;
            if (vu_excl_blocks(&c.excl, e))
                st = msg(VU__EXCLUDED, 1, e->product, 0);
            else if (!download_only)
                st = msg(VU__KIT, 2, e->product, "is a licence bundle: give /DOWNLOAD_ONLY, then "
                                                 "register its PAKs with VLMF or LICENSE REGISTER");
            else
                st = add_job(&c, e, 0);
        }
        if (!found) {
            const vu_product *p = vu_inventory_find(&c.inv, names[m]);
            if (p && same_name(p->producer, VU_FAMILY_PRODUCER) && !c.family)
                msg(VU__NOTFOUND, 2, names[m], "an ISSINOHO product: add /ISSINOHO to look on GitHub");
            else if (p && same_name(p->producer, VU_FAMILY_PRODUCER))
                msg(VU__NOTFOUND, 2, names[m], "no newer kit in the ISSINOHO family for this node");
            else
                msg(VU__NOTFOUND, 2, names[m], "no update or patch for this node in the catalogue");
        }
    }
    /* Prerequisites not installed yet, transitively: the portal's list plus the
     * KIT DEPENDENCIES of each kit's release notes (N22). */
    for (i = 0; i < njobs && !st; i++) {
        int p;
        if ((st = notes_prereqs(&c, &jobs[i])) != 0)
            break;
        for (p = 0; p < jobs[i].d.nprereq && !st; p++) {
            const vu_prereq *q = &jobs[i].d.prereq[p];
            if (vu_prereq_installed(&c.inv, q->kitname)
                || (q->package_number && job_index(q->package_number) >= 0)
                || !prereq_applies(&c, q))
                continue;
            for (k = 0; k < c.cat.n; k++)
                if (q->package_number && c.cat.e[k].package_number == q->package_number)
                    break;
            if (k < c.cat.n && vu_excl_blocks(&c.excl, &c.cat.e[k])) {
                printf("  %s needs %s, which is excluded on this node\n", jobs[i].e->kitname,
                       c.cat.e[k].kitname);
                jobs[i].blocked = "needs a kit excluded on this node";
            } else if (k == c.cat.n) {
                /* Not in the catalogue and not installed: release notes also name
                 * alternatives ("L1A_x or L2A_x") and recommended kits (N22), so
                 * this only warns; VSI's kit procedure checks what is required. */
                if (!q->package_number)
                    printf("  note: %s names %s, which is neither installed nor in the "
                           "catalogue\n", jobs[i].e->kitname, q->kitname);
                else
                    jobs[i].blocked = "needs a kit that isn't in the catalogue";
            } else
                st = add_job(&c, &c.cat.e[k], 1);
        }
    }
    if (st)
        goto out;
    /* Drop kits that can't be installed (blocked), with /NOREBOOT those that need
     * a restart, then (repeatedly) kits that need a dropped kit first. */
    if (njobs) {
        int changed = 1;
        size_t w;
        char *drop = (char *)calloc(njobs, 1);
        if (!drop) {
            st = msg(VU__FAILED, 1, "out of memory", 0);
            goto out;
        }
        for (i = 0; i < njobs; i++)
            drop[i] = jobs[i].blocked ? 3 : (!reboot_ok && jobs[i].reboot) ? 1 : 0;
        while (changed) {
            changed = 0;
            for (i = 0; i < njobs; i++) {
                int p;
                if (drop[i])
                    continue;
                for (p = 0; p < jobs[i].d.nprereq; p++) {
                    int x = job_index(jobs[i].d.prereq[p].package_number);
                    if (x >= 0 && drop[x]) {
                        drop[i] = 2;
                        changed = 1;
                        break;
                    }
                }
            }
        }
        for (i = 0, w = 0; i < njobs; i++) {
            if (drop[i]) {
                printf("  skipped: %s (%s)\n", jobs[i].e->kitname,
                       drop[i] == 3   ? jobs[i].blocked
                       : drop[i] == 2 ? "needs a kit that is skipped"
                                      : "needs a reboot; /NOREBOOT");
                continue;
            }
            if (w != i)
                jobs[w] = jobs[i];
            w++;
        }
        njobs = w;
        free(drop);
    }
    if (!njobs) {
        st = msg(VU__NOTHING, 0, 0, 0);
        goto out;
    }

    /* Full kits before patches where prerequisites allow: installing a full kit
     * deletes all patch recovery data, this run's patches' too (D25). Stable. */
    {
        job_t *tmp = (job_t *)malloc(njobs * sizeof *tmp);
        size_t w = 0;
        int pass2;
        if (!tmp) {
            st = msg(VU__FAILED, 1, "out of memory", 0);
            goto out;
        }
        for (pass2 = 0; pass2 < 2; pass2++)
            for (i = 0; i < njobs; i++)
                if ((jobs[i].e->type == VU_T_PATCH) == pass2)
                    tmp[w++] = jobs[i];
        memcpy(jobs, tmp, njobs * sizeof *tmp);
        free(tmp);
    }
    /* Order: prerequisites first (installation_order is per kit; D17). */
    for (i = 0; i < njobs; i++) {
        int p;
        n_items[i] = jobs[i].e->kitname;
        npre[i] = 0;
        for (p = 0; p < jobs[i].d.nprereq; p++)
            pre_names[i][npre[i]++] = jobs[i].d.prereq[p].kitname;
        pre_ptr[i] = pre_names[i];
    }
    if (vu_install_order(njobs, n_items, npre, pre_ptr, order) != 0) {
        st = msg(VU__FAILED, 1, "the prerequisites form a cycle", 0);
        goto out;
    }
    /* VUPDATE's own kit (from the family, D32) goes last: the rest of the run
     * doesn't depend on the image being replaced under it. Nothing needs it first. */
    for (i = 0; i + 1 < njobs; i++)
        if (jobs[order[i]].e->type == VU_T_FAMILY && same_name(jobs[order[i]].e->product, "VUPDATE")) {
            size_t me = order[i];
            memmove(&order[i], &order[i + 1], (njobs - i - 1) * sizeof order[0]);
            order[njobs - 1] = me;
            break;
        }
    printf("%s %lu kit%s, in this order:\n",
           dry ? "Dry run: would install" : download_only ? "Download" : "Install",
           (unsigned long)njobs, njobs == 1 ? "" : "s");
    for (i = 0; i < njobs; i++) {
        const job_t *j = &jobs[order[i]];
        unsigned long b = 0;
        int f;
        for (f = 0; f < j->d.nfiles; f++)
            b += (unsigned long)j->d.files[f].size;
        total += b;
        mb(b, size, sizeof size);
        printf("  %2lu  %-34s %-12s %10s%s%s\n", (unsigned long)(i + 1), j->e->kitname, j->e->ver,
               size, j->prereq_only ? "  prerequisite" : "", j->reboot ? "  reboot" : "");
    }
    mb(total, size, sizeof size);
    printf("Total %s, into %s\n", size, work);
    /* Installing a full kit deletes ALL patch recovery data (PRODUCT UNDO PATCH),
     * including that of patches installed earlier in this run (N26, D25). This
     * is asked even with /NOCONFIRM; without a terminal it needs
     * /DISCARD_RECOVERY_DATA. */
    recovery_ok = patched_this_run = 0;
    if (!download_only || dry) {
        size_t last_full = 0, before = 0;
        int any_full = 0, sets = 0, np = 0, x;
        char rnames[12][48];
        for (i = 0; i < njobs; i++)
            if (jobs[order[i]].e->type != VU_T_PATCH) {
                any_full = 1;
                last_full = i;
            }
        for (i = 0; any_full && i < last_full; i++)
            if (jobs[order[i]].e->type == VU_T_PATCH)
                before++;
        if (any_full)
            sets = recovery_sets(rnames, 12, &np);
        if (any_full && (sets != 0 || before)) {
            printf("\nWARNING: installing a full kit (");
            for (i = 0, x = 0; i < njobs; i++)
                if (jobs[order[i]].e->type != VU_T_PATCH)
                    printf("%s%s", x++ ? ", " : "", jobs[order[i]].e->product);
            printf(") deletes the saved recovery data\nof every patch: PRODUCT UNDO PATCH "
                   "can then no longer take them out.\n");
            if (sets < 0)
                printf("  The recovery data on this system could not be read "
                       "(PRODUCT SHOW RECOVERY_DATA).\n");
            else if (sets > 0) {
                printf("  Recovery data now held for %d patch%s:", np, np == 1 ? "" : "es");
                for (x = 0; x < np && x < 12; x++)
                    printf("%s %s", x ? "," : "", rnames[x]);
                printf("%s\n", np > 12 ? ", ..." : "");
            }
            if (before)
                printf("  This run also installs %lu patch%s before a full kit "
                       "(prerequisites), whose recovery data is lost too.\n",
                       (unsigned long)before, before == 1 ? "" : "es");
            if (dry) {
                printf("  A real run asks before going on; without a terminal it installs\n"
                       "  nothing unless /DISCARD_RECOVERY_DATA is given.\n");
            } else if (discard) {
                printf("  /DISCARD_RECOVERY_DATA given: going ahead.\n");
                recovery_ok = 1;
            } else if (ask("Install the full kits anyway, losing that recovery data? [NO]: ", 1,
                           line, sizeof line)) {
                if (toupper((unsigned char)line[0]) != 'Y') {
                    st = msg(VU__ABORTED, 1, "nothing installed (UPGRADE/PATCHES installs "
                                             "patches only)", 0);
                    goto out;
                }
                recovery_ok = 1;
            } else {
                st = msg(VU__RECOVERY, 0, 0, 0);
                goto out;
            }
        } else if (any_full) {
            recovery_ok = 1; /* nothing to lose: no recovery data, no patches before */
        }
    }
    if (dry) {
        st = dry_run(&c, order, work, download_only);
        goto out;
    }
    if (!download_only && confirm) {
        if (!ask("Install these kits? [NO]: ", 1, line, sizeof line)) {
            st = msg(VU__NOTERM, 1, "UPGRADE without /NOCONFIRM or /DOWNLOAD_ONLY", 0);
            goto out;
        }
        if (toupper((unsigned char)line[0]) != 'Y') {
            st = msg(VU__ABORTED, 1, "nothing installed", 0);
            goto out;
        }
    }
    if (make_dir(work) != 0) {
        st = msg(VU__KIT, 2, work, "cannot create the work directory");
        goto out;
    }

    /* A kit that fails is reported and kept; the run goes on with the kits that
     * don't need it (D21). Failed installs are tried once more at the end: VSI
     * kits check prerequisites the portal and release notes don't always list
     * (MISC needs FILESYS and UTILITY, N23), and PCSI rolls a failure back.
     * Kits needing a reboot don't stop the run: VSI's kits say several may be
     * installed before one reboot; the reboot notice comes at the end. */
    {
        char *state = (char *)calloc(njobs, 1); /* 0 todo, 1 done, 2 failed, 3 fetch failed */
        int pass, nfail = 0, nreboot = 0, progress = 1;
        if (!state) {
            st = msg(VU__FAILED, 1, "out of memory", 0);
            goto out;
        }
        for (pass = 0; pass < 2 && progress; pass++) {
            progress = 0;
            if (pass == 1) {
                int again = 0;
                for (i = 0; i < njobs; i++)
                    if (state[order[i]] == 2)
                        again++;
                if (!again || download_only)
                    break;
                printf("\nTrying the %d failed kit%s again, now that the others are in:\n", again,
                       again == 1 ? "" : "s");
            }
            for (i = 0; i < njobs; i++) {
                size_t ji = order[i];
                job_t *j = &jobs[ji];
                int p, needs_failed = 0;
                if (state[ji] == 1 || state[ji] == 3 || (pass == 1 && state[ji] != 2))
                    continue;
                for (p = 0; p < j->d.nprereq; p++) {
                    int x = j->d.prereq[p].package_number
                                ? job_index(j->d.prereq[p].package_number) : -1;
                    if (x >= 0 && state[x] >= 2)
                        needs_failed = 1;
                }
                printf("\n[%lu/%lu] %s\n", (unsigned long)(i + 1), (unsigned long)njobs,
                       j->e->kitname);
                if (needs_failed && pass == 1) {
                    printf("  skipped: needs a kit that failed\n");
                    continue;
                }
                if (needs_failed) {
                    printf("  skipped for now: needs a kit that failed above\n");
                    state[ji] = 2;
                    continue;
                }
                if (!j->kitfile[0] && fetch_job(&c, j, work) != 0) {
                    state[ji] = 3;
                    continue;
                }
                if (!download_only && install_job(j) != 0) {
                    state[ji] = 2;
                    continue;
                }
                if (!download_only)
                    remove_dir(j->dir);
                state[ji] = 1;
                progress = 1;
                done++;
                if (!download_only && j->reboot)
                    nreboot++;
            }
        }
        for (i = 0; i < njobs; i++)
            if (state[i] != 1)
                nfail++;
        if (nreboot) {
            printf("\nThese kits need a reboot before they take full effect:\n");
            for (i = 0; i < njobs; i++)
                if (state[order[i]] == 1 && jobs[order[i]].reboot)
                    printf("  %s\n", jobs[order[i]].e->kitname);
            msg(VU__REBOOT, 1, nreboot == 1 ? "the kit listed above" : "the kits listed above", 0);
        }
        if (!download_only && done)
            printf("\nSome kits name steps to take after installing (such as\n"
                   "SET SERVER ACME_SERVER/RESTART): see \"Special Installation Instructions\"\n"
                   "in each kit's SYS$HELP:<kit>.RELEASE_NOTES.\n");
        free(state);
        if (nfail)
            st = msg_nn(VU__PARTIAL, (unsigned int)done, (unsigned int)nfail);
        else if (download_only)
            st = msg_ns(VU__DOWNLOADED, (unsigned int)done, work);
        else
            st = msg_n(VU__INSTALLED, (unsigned int)done);
    }
out:
    free(jobs);
    jobs = NULL;
    ctx_close(&c);
    return st;
}

/* ---------- licences (D31): reported, never changed ---------- */

#define MAX_BUNDLE_PAKS 128

typedef struct {
    const char *prefix;
    int n;
    char paths[8][128];
} bundle_unzip;

/* Bundle members go to numbered scratch files in [CACHE], deleted once read. */
static FILE *open_bundle_member(const char *name, const vu_rms_attr *a, void *user)
{
    bundle_unzip *u = (bundle_unzip *)user;
    (void)name;
    (void)a;
    if (u->n >= 8)
        return NULL; /* more members than a bundle has: stop */
    snprintf(u->paths[u->n], sizeof u->paths[0], "%s%d.TMP", u->prefix, u->n);
    return fopen(u->paths[u->n++], "wb");
}

/* Summary of licence bundle e: from [CACHE] (7 days), else downloaded, unpacked,
 * read and deleted, keeping only products and end dates. A bundle that can't be
 * had is remembered as a comment, so the failure is reported once a week, not
 * every run. Returns malloc'd text, or NULL. */
static char *bundle_summary(ctx_t *c, const vu_entry *e)
{
    static vl_pak paks[MAX_BUNDLE_PAKS];
    static vu_detail d;
    char spath[96], zpath[96], prefix[96], err[256], why[300];
    char *sum, *text;
    long age;
    int f, k, np = 0;
    size_t need;
    bundle_unzip u;

    snprintf(spath, sizeof spath, "VUPDATE$ROOT:[CACHE]BUNDLE_%ld.SUM", e->package_number);
    age = age_of(spath);
    if (!c->refresh && age >= 0 && age < BUNDLE_MAX_AGE && (sum = slurp(spath, 1L << 20)) != NULL)
        return sum;
    if (get_detail(c, e->package_number, &d) != 0) {
        snprintf(why, sizeof why, "! %s: no package detail\n", e->kitname);
        goto failed;
    }
    for (f = 0; f < d.nfiles; f++) {
        size_t l = strlen(d.files[f].save_as);
        if (l > 4 && same_name(d.files[f].save_as + l - 4, ".ZIP"))
            break;
    }
    if (f == d.nfiles) {
        snprintf(why, sizeof why, "! %s: no ZIP among its files\n", e->kitname);
        msg(VU__KIT, 2, e->kitname, "a licence bundle without a ZIP file: not read");
        goto failed;
    }
    snprintf(zpath, sizeof zpath, "VUPDATE$ROOT:[CACHE]BUNDLE_%ld.ZIP", e->package_number);
    if (download_file(c, &d.files[f], vu_entry_os_for(d.entry.nminos ? &d.entry : e, c->os),
                      zpath, 1) != 0) {
        snprintf(why, sizeof why, "! %s: download failed\n", e->kitname);
        goto failed;
    }
    memset(&u, 0, sizeof u);
    snprintf(prefix, sizeof prefix, "VUPDATE$ROOT:[CACHE]BUNDLE_%ld_", e->package_number);
    u.prefix = prefix;
    k = vu_unzip(zpath, open_bundle_member, &u, err, sizeof err);
    while (remove(zpath) == 0)
        ;
    for (f = 0; f < u.n; f++) {
        if (k >= 0 && (text = slurp(u.paths[f], 4L << 20)) != NULL) {
            np += vl_pak_import(text, paks + np, MAX_BUNDLE_PAKS - np);
            vu_wipe(text, strlen(text));
            free(text);
        }
        while (remove(u.paths[f]) == 0)
            ;
    }
    if (k < 0) {
        snprintf(why, sizeof why, "! %s: %s\n", e->kitname, err);
        msg(VU__KIT, 2, e->kitname, err);
        goto failed;
    }
    need = vu_bundle_summary(paks, np, NULL, 0);
    sum = (char *)malloc(need + 1);
    if (sum)
        vu_bundle_summary(paks, np, sum, need + 1);
    vu_wipe(paks, sizeof paks);
    if (sum && write_file(spath, sum) == 0)
        purge(spath);
    return sum;
failed:
    if (write_file(spath, why) == 0)
        purge(spath);
    return NULL;
}

/* CHECK's licence sections: registered licences ending within 30 days, and
 * bundles that would extend or add licences. LICENSE LIST needs read access to
 * the licence database; without it the sections are left out with a note. */
static void licence_report(ctx_t *c, FILE *out)
{
    static vu_bpak b[MAX_BUNDLE_PAKS];
    vl_db db;
    char *text, date[16];
    unsigned int status = 0;
    int idx[64], n, i, head = 0;
    size_t k;
    long today;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    today = vl_days(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);
    vl_db_init(&db);
    text = capture("LICENSE LIST/FULL", &status);
    if (!text || !(status & 1) || vl_parse_list(text, &db) < 0 || !db.file[0]) {
        fprintf(out, "\n(Licences not checked: LICENSE LIST/FULL failed, %%X%08X; it needs read\n"
                     "access to the licence database, LMF$LICENSE.)\n", status);
        free(text);
        vl_db_free(&db);
        return;
    }
    free(text);
    n = vu_lic_ending(&db, today, VU_LIC_SOON, idx, 64);
    if (n)
        fprintf(out, "\nLicences ending within %d days\n", VU_LIC_SOON);
    for (i = 0; i < n; i++) {
        const vl_lic *l = &db.l[idx[i]];
        long t = vl_lic_term_days(l);
        vu_lic_date(t, date, sizeof date);
        fprintf(out, "  %-20s %-18s %s %s\n", l->product, l->producer, t < today ? "ended" : "ends",
                date);
    }
    for (k = 0; k < c->cat.n; k++) {
        const vu_entry *e = &c->cat.e[k];
        char *sum;
        int nb, ext, add;
        long latest;
        if (e->type != VU_T_LICENCE || !vu_entry_applies(e, c->os, c->archbit)
            || vu_excl_blocks(&c->excl, e))
            continue;
        if (!(sum = bundle_summary(c, e)))
            continue;
        nb = vu_bundle_parse(sum, b, MAX_BUNDLE_PAKS);
        free(sum);
        if (nb <= 0)
            continue;
        vu_bundle_compare(b, nb, &db, today, &ext, &add, &latest);
        if (!ext && !add)
            continue;
        if (!head)
            fprintf(out, "\nLicence bundles that would extend or add licences "
                         "(UPGRADE name/DOWNLOAD_ONLY, then VLMF)\n");
        head = 1;
        if (latest >= 0)
            vu_lic_date(latest, date, sizeof date);
        fprintf(out, "  %-20s %-18s -> extends %d, adds %d%s%s\n", e->product, e->ver, ext, add,
                latest >= 0 ? ", until " : "", latest >= 0 ? date : "");
    }
    vl_db_free(&db);
}

/* ---------- EXCLUDE and INCLUDE (D29) ---------- */

static unsigned int excl_save(const vu_excl_list *l)
{
    size_t need = vu_excl_format(l, NULL, 0);
    char *t = (char *)malloc(need + 1);
    int rc;
    if (!t)
        return msg(VU__FAILED, 1, "out of memory", 0);
    vu_excl_format(l, t, need + 1);
    rc = write_file(excl_path(), t);
    free(t);
    if (rc != 0)
        return msg(VU__KIT, 2, excl_path(), "cannot be written (privileges?)");
    purge(excl_path());
    return 0;
}

/* VUPDATE EXCLUDE [product[,...] [/HOLD]] and VUPDATE INCLUDE product[,...]. */
static unsigned int do_exclude(int include)
{
    vu_excl_list l;
    char names[16][64], when[16], text[16][120];
    const char *who = getenv("USER");
    int n = 0, m, changed = 0, hold = !include && present("HOLD"); /* INCLUDE has no /HOLD */
    unsigned int st;
    time_t now = time(NULL);
    size_t i;

    while (n < 16 && value("PRODUCT", names[n], sizeof names[n]))
        n++;
    if (hold && n == 0)
        return msg(VU__FAILED, 1, "EXCLUDE/HOLD needs the products to hold", 0);
    for (m = 0; m < n; m++)
        if (!vu_excl_name_ok(names[m]))
            return msg(VU__KIT, 2, names[m], "is not a product name");
    if ((st = excl_load(&l)) != 0)
        return st;
    if (n == 0) {
        if (l.n)
            printf("%-24s %-9s %-12s %s\n", "Product", "", "Since", "By");
        for (i = 0; i < l.n; i++)
            printf("%-24s %-9s %-12s %s\n", l.x[i].name,
                   l.x[i].how == VU_X_HOLD ? "held" : "excluded", l.x[i].when, l.x[i].who);
        st = msg_ns(VU__EXCLUSIONS, (unsigned int)l.n, excl_path());
        vu_excl_free(&l);
        return st;
    }
    strftime(when, sizeof when, "%d-%b-%Y", localtime(&now));
    for (m = 0; m < n && !st; m++) {
        int rc;
        if (include) {
            const vu_excl *x;
            rc = vu_excl_remove(&l, names[m]);
            if (rc)
                printf("  %s: offered again\n", names[m]);
            else if ((x = vu_excl_find(&l, names[m])) != NULL)
                printf("  %s: not on the list itself; %s is (VUPDATE INCLUDE %s)\n", names[m],
                       x->name, x->name);
            else
                printf("  %s: was not excluded\n", names[m]);
        } else {
            rc = vu_excl_set(&l, names[m], hold ? VU_X_HOLD : VU_X_EXCLUDE, when,
                             who && *who ? who : "?");
            if (rc < 0)
                st = msg(VU__FAILED, 1, "out of memory", 0);
            else
                printf("  %s: %s%s\n", names[m], rc == 0 ? "already " : "",
                       hold ? "held at its installed version" : "excluded");
        }
        if (rc > 0)
            snprintf(text[changed++], sizeof text[0], "VUPDATE %s %s%s",
                     include ? "INCLUDE" : "EXCLUDE", names[m], !include && hold ? " /HOLD" : "");
    }
    /* Logged once saved (D30). */
    if (!st && changed && (st = excl_save(&l)) == 0)
        for (m = 0; m < changed; m++)
            log_change(text[m]);
    if (!st)
        st = msg_ns(VU__EXCLUSIONS, (unsigned int)l.n, excl_path());
    vu_excl_free(&l);
    return st;
}

/* ---------- HELP ---------- */

/* The help library VUPDATE$ROOT:[HELP]VUPDATE.HLB (src/plat/vms/vupdate.hlp),
 * shown like DCL HELP: interactive prompting on a terminal. */
static unsigned int do_help(void)
{
    char topic[256], line[300];
    static const char lib[] = "VUPDATE$ROOT:[HELP]VUPDATE.HLB";
    struct dsc$descriptor_s dl, dlib;
    unsigned int flags = isatty(0) ? HLP$M_PROMPT : 0, st;
    value("TOPIC", topic, sizeof topic);
    snprintf(line, sizeof line, "VUPDATE %s", topic);
    rtrim(line);
    dsc(&dl, line, strlen(line));
    dsc(&dlib, lib, strlen(lib));
    st = lbr$output_help(lib$put_output, 0, &dl, &dlib, &flags, lib$get_input);
    return (st & 1) ? SS$_NORMAL : st;
}

/* ---------- main ---------- */

int main(void)
{
    char action[32];
    if (!value("ACTION", action, sizeof action))
        return (int)msg(VU__FAILED, 1, "no action given (LOGIN, LOGOUT, CHECK, SHOW, UPGRADE, EXCLUDE, INCLUDE, HELP, VERSION)", 0);
    if (strncmp(action, "LOGI", 4) == 0)
        return (int)do_login();
    if (strncmp(action, "LOGO", 4) == 0)
        return (int)do_logout();
    if (strncmp(action, "CHEC", 4) == 0)
        return (int)do_check();
    if (strncmp(action, "SHOW", 4) == 0)
        return (int)do_show();
    if (strncmp(action, "UPGR", 4) == 0)
        return (int)do_upgrade();
    if (strncmp(action, "EXCL", 4) == 0)
        return (int)do_exclude(0);
    if (strncmp(action, "INCL", 4) == 0)
        return (int)do_exclude(1);
    if (strncmp(action, "HELP", 4) == 0)
        return (int)do_help();
    if (strncmp(action, "VERS", 4) == 0) {
        printf("vupdate %s\n", VU_VERSION);
        return SS$_NORMAL;
    }
    return (int)msg(VU__FAILED, 1, "unknown action", 0);
}
