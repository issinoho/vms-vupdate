# Notes: platform and portal behaviour, and how it was observed

N1. VSI VSP E1.0-3 (x86) is a ~54 MB static image (curl + OpenSSL + json-c). Strings and its
hidden `SET DEBUG` command (curl verbose) showed the API below. Observed 2026-11-21.

N2. **Auth**: Keycloak password grant, public client, no secret:
`POST https://kc.teracloud.com/realms/vmssoftware/protocol/openid-connect/token`,
body `client_id=sp&grant_type=password&username=<email>&password=<pw>`. The access token is a JWT
valid for 180 s, sent as `Authorization: Bearer`. Not yet called by us (needs the password).

N3. **API** (https://sp.vmssoftware.com, nginx, `x-app-version: 3.1-1`), all JSON, verified with curl:
- `GET /vsp/whoami`: user, org, permission flags (package_read ...).
- `PUT /vsp/pkgman/packages` with `{"sysarch":["X86"|"I64"|"AXP"], "name"?, "version"?,
  "minos"?:[...], "latestver"?:0|1}`. sysarch is required. On a bad body the server returns its
  JSON schema in `reason`. latestver made no difference. Rows: name, version, package_number,
  type, sysarch, minos (a *string*: the first value only), release_date, verified, description.
- `GET /vsp/pkgman/packages/package` with header `X-Pkg-Id: <package_number>`: one-element
  array: files[] (filename, save_as, download_size, md5, package_file_number), prereq[]
  (name, package_number, installation_order, minos, has_access), required_for[], minos (an
  *array*), restart_required "0"/"1", eco_rating, contracts.
- `GET /vsp/pkgman/packages/package/download` with `X-Pkg-Id: <package_file_number>` and
  `X-Os-Version`: `{"success":true,"urls":[{"order":1,"url":"<uuid>"}]}`, then
  `GET /vsp/pkgman/packages/package/download/<uuid>` returns the ZIP.
- Errors: `{"success":false,"reason":"..."}`; 401 without a token.

N4. Types: E patch/ECO, L layered product, O open source, V OpenVMS, D licence bundle, W Windows.
Counts on 2026-11-21: X86 181, I64 247, AXP 161 rows. The Alpha catalogue is served although VSP
doesn't run on Alpha.

N5. **VSP and curl hang over non-interactive ssh** (`ssh host cmd`) on the x86 node; they work in a
pty session or with /OUTPUT (tools/vms.sh). Same for PRODUCT SHOW PRODUCT without /OUTPUT.

N6. **PRODUCT SHOW PRODUCT * /FULL** columns: PRODUCT, KIT TYPE, STATE, MAINTENANCE, REFERENCED BY,
with a dash line under the header giving column widths. Applied patches are listed in
MAINTENANCE of the product they patch (Alpha: `VSI AXPVMS VMS842L2A_RTL V10.0` under VMS),
one per line, continuing on lines with a blank PRODUCT column. `/KIT_TYPE` is not a qualifier
of SHOW PRODUCT on V8.4-2L2.

N7. The VSI CURL kit's LIBCURL.OLB on x86 (8.13.0) can't be linked standalone: nghttp2 (165),
libssh2 (119), LDAP (37+2) and zlib symbols undefined. Alpha's is 8.0.1. See D3.

N8. VSI C resolves `#include <curl/curl.h>` as `CURL:CURL.H`: define the logical CURL as the
directory holding curl.h; /INCLUDE doesn't do it.

N9. Linking vms-curl's CURLLIB.OLB gives `%LINK-W-WRNERS` on Alpha and `%ILINK-W-COMPWARN` on x86
(compile warnings recorded in curl's modules: vtls, sha256, openssl ...), as in vms-curl's own build. build_vms.com accepts that
warning only, and fails on UDFSYM/USEUNDEF/-E-/-F-.

N10. Probes 2026-11-21, x86 E9.2-4 and Alpha V8.4-2L2 alike: libcurl 8.22.0 + OpenSSL 3.0.22; sp.vmssoftware.com 401 (no token),
kc.teracloud.com realm document 200, using curl.se's cacert-2026-09-25.pem.

N11. The Alpha node (V8.4-2L2) has NOTARY V2.0, DPML V2.0 and RTL V10.0 installed and is missing 38 L2
patches (SYS V5.0, DCL V4.0, RMS V6.2 ...): the L1 patches were removed by the L1 -> L2 upgrade
on 2026-11-08 (PRODUCT SHOW HISTORY). The x86 node (E9.2-4) has no applicable patches on the portal yet.

N12. A concealed rooted logical (ZLIB$ROOT) can't be defined on top of another rooted logical
(USER$ROOT:): ILINK-F-OPENIN / RMS-F-DEV. Resolve with F$PARSE(...,"NO_CONCEAL") first, as
vms-curl's build.sh does (tools/env.com.example).

N13. MESSAGE sets the facility-specific bit (%X8000) as well as the customer bit (bit 27): VUPDATE
CURRENT is %X0F6F8009, not %X0F6F0009. MESSAGE/LIST shows each value. Observed x86, 2026-11-21.

N14. In DCL an unquoted `@` in a qualifier value starts an indirect command file:
`VUPDATE LOGIN/USERNAME=a@b.c` fails with DCL-E-OPENIN for `b.c`. Quote it: `/USERNAME="a@b.c"`.

N15. Keycloak answers a password grant for an unknown user with HTTP 401 and
`{"error":"invalid_grant","error_description":"Invalid user credentials"}` (made-up account
vupdate-test@example.invalid; x86 and Alpha, 2026-11-21). libcurl takes the CA bundle as a VMS file
spec (VUPDATE$ROOT:[DATA]CACERT.PEM) on both.

N16. Spawned `PRODUCT SHOW PRODUCT * /FULL` (LIB$SPAWN, output to a SYS$SCRATCH file) works in
CHECK, and a 120-block single-line JSON cache file (Stream_LF) reads back with fread on x86.

N17. Phase 1 on the real account, 2026-11-21 (user typed LOGIN on both nodes). X86VMS E9.2-4: 9 updates
(APACHEWS COBOL CXX LIBPQ PYTHON PYTHWHLS SQLRELAY VMSSPI X86ASM), no patches; 20 details fetched; output
identical to build/vucheck on the same PRODUCT listing and catalogue. AXPBOX V8.4-2L2: 38 VMS842L2A
patches (14 flagged reboot, DCL V4.0 flagged security) + CURL, KERBEROS, OPENSSH updates. Repeat CHECK
answered from the cache without signing in. /SECURITY lists DCL V4.0 only. The x86 store copied to the
Alpha is refused (VU__STORE). Store file protection (S:RWD,O:RWD,G,W). PRODUCT SHOW PRODUCT has no /OUTPUT.

N18. **Download is three steps** (corrects N3, which assumed two). (1) `GET .../package/download` with
X-Pkg-Id: <package_file_number> and X-Os-Version returns `urls[]` of ids for the requested file *and
the files of its prerequisites* (FILESYS .TXT: 4 ids, three of them NOTARY's .ZIPEXE, .ZIPEXE_VNC and
.TXT; "order" is the install order). (2) `GET .../download/<id>` returns
`{"md5","save_as","url"}`, url being a pre-signed DigitalOcean Spaces (S3) link with a short expiry.
(3) GET that link, without the bearer token. VUPDATE asks step 2 for each id and fetches only the one
whose save_as is the file wanted. Alpha, 2026-11-21.

N19. Patch details list prerequisites for every OpenVMS version a kit family covers: L2 kits name
VMS842L1A_NOTARY *and* VMS842L2A_NOTARY (RMS V6.2 also both FILESYS variants). Kits come as 1-3 files
(.ZIP, plus .TXT release notes; NOTARY is a self-extracting .ZIPEXE). A ZIP holds one
.PCSI$COMPRESSED and its signature manifest .PCSI$COMPRESSED_VNC. Extracted as fixed-512 + Stream_LF,
`PRODUCT LIST` validates them (%PCSI-I-VSIVALPASSED): TIMEZONE, FILESYS, F11X, PTHREAD, SORT on AXPBOX.

N20. PRODUCT INSTALL has no /CONFIRM qualifier; NOCONFIRM is an /OPTIONS keyword, as are
SIGNED_KIT and NOVALIDATE_KIT (V8.4-2L2 HELP).

N21. **First real install** (2026-11-21, user at the AXPBOX terminal): `VUPDATE UPGRADE
VMS842L2A_TIMEZONE` installed the patch; PRODUCT SHOW HISTORY: `VSI AXPVMS VMS842L2A_TIMEZONE V1.0
Patch Install Val`, kit directory removed afterwards. PCSI records V1.0, while the portal kit name
`VMS842L2A_TIMEZONE-V0100-4` (and its version field V1.0-4) read as V1.0-4, so CHECK still offered it.
The `-4` is the PCSI kit type (the kit file is `...-V0100--4`). The decoder now drops a lone digit
after the version of an OpenVMS patch-family name; only the TIMEZONE kits have one (x86, Alpha).

N22. **The portal's prerequisite lists are incomplete; the release notes are not.** Phase 3 run
(2026-11-21, user at AXPBOX): 13 patches installed, then VMS842L2A_LCKMGRSTB V2.0 failed in VSI's kit
procedure: `%VSIKIT-F-NOPREREQ ... only valid if the VMS842L2A_LCKMGR-V0100 kit has been applied`
(PCSI recovery pass ran, nothing left half-installed). The portal lists only NOTARY for it. Every
patch's .TXT release notes have a "4  KIT DEPENDENCIES:" section, which also names e.g. SYS V3.0
for FILESYS. Its entries can be alternatives ("L1A_x or L2A_x"), recommended rather than required
(PWDMGMT: PCSI V1.0), spelt with "_V0200" for "-V0200", or shipped inside the kit's own container:
VMS842L2A_PWDMGMT-V0200.ZIPEXE (a real self-extracting archive) holds PWDMGMT plus the L1A and L2A
PCSI V1.0 kits, and VMS842L2A_PCSI is not in the portal catalogue.

N23. Second /PATCHES/NOREBOOT run (2026-11-21, user at AXPBOX): 9 of 11 kits installed (LDAP, LMF, MIME,
PRTSMB, PTHREAD, PCSI V1.0 then PWDMGMT from one archive, SHUTDOWN, SORT, TIMEZONE). MISC failed in VSI's
kit procedure (needs FILESYS V1.0 and UTILITY V2.0; MISC's notes are a PDF, so unseen) and RMSDEF
declined (`%VSIKIT-I-NOTNEEDED`: only with FILESYS), both rolled back. TIMEZONE's own dialogue says
"This ECO kit requires a system reboot" while the portal's restart_required is 0: the portal flag
is not authoritative. Post-install steps named by kits: SET SERVER ACME_SERVER/RESTART (LDAP, PWDMGMT),
UCM RESTART (MISC), restart images using PTHREAD$RTL, @SYS$MANAGER:UTC$TIME_SETUP in the affected
Canadian zones (TIMEZONE). PCSI-I-RETAIN: PWDMGMT kept the newer SYS$STARLET_C.TLB already there.

N24. Reboot-kit run (2026-11-21, user at AXPBOX, UPGRADE/PATCHES): all 16 installed in one run. MISC and
RMSDEF failed in pass 1 (FILESYS/UTILITY not yet in), and installed in the retry pass (D22). Afterwards
CHECK lists no patches: all 38 L2 patches plus VMS842L2A_PCSI V1.0 went in on 2026-11-21 (39 items in
PRODUCT SHOW HISTORY). Several kits retained newer files already on the system (PCSI-I-RETAIN). The node
needs the reboot the kits ask for.

N25. LIB$SPAWN copies the caller's process logical names, user-mode ones included: with
`DEFINE/USER SYS$OUTPUT x` before VUPDATE, the spawned PRODUCT SHOW PRODUCT wrote into x, not into the
spawn's output file, and CHECK failed with VUPDATE-E-PCSI (found by the nightly job, AXPBOX 2026-11-21).
The inventory spawn now uses CLI$M_NOLOGNAM.

N26. **Installing a full kit deletes all patch recovery data.** Kit install test on AXPBOX
(2026-11-21, batch, /OPTIONS=NOCONFIRM): PCSI listed the 40 recovery data sets (the patches installed
that day) and deleted them (PCSI$UNDO_001..040); PRODUCT SHOW RECOVERY_DATA now says NORDSET, so
PRODUCT UNDO PATCH can't take those patches out. The patches stay installed and the node runs. VSI's
patch dialogue warns of this ("saved recovery data is deleted when any new or updated full product
kit is installed"). The test otherwise passed: install, VUPDATE$ROOT, protections ([DATA] [CACHE]
[KITS] owner-only), VERSION, CHECK/REFRESH, SHOW, HELP, nightly NOW/START/STOP, REMOVE (files,
logical, credentials and cache gone). ISSINOHO kits are unsigned (PCSI-I-NOTSIGNED, as the family).

N27. **Outside test of 0.1.0** (a tester with an Ambassador account, released x86 kit, 2026-11-24;
three nodes: two E9.2-4 on KVM and ESXi, one V9.2-3 on ESXi). On V9.2-3: CHECK matched PRODUCT
SHOW, MD5s passed, CMS V4.8-14 and VMS923X_SORT V2.2 installed with recovery data, the D25 guard
stopped a full kit (PERL540) with and without /NOCONFIRM, the nightly check sent its REQUEST on each
change. Found: (1) on SSL3 V3.0-21 the kit installs and the first command fails with SHRIDMISMAT
(built against V3.0-22, on both our nodes); (2) on E9.2-4 every download is refused, "HTTP 409: OS
version conflict": VUPDATE sent X-Os-Version E9.2-4 for V9.2-3 kits, which download on V9.2-3 (our
downloads had all been on Alpha, N18-N24); (3) on V9.2-3 the portal lists VMS922X_UPDATE V1.0 for
V9.2-3, where the kit's PCSI description and release notes say V9.2-2 only; (4) plain .PCSI kits
were written as fixed 512 and PCSI changed them to 8192; (5) PERL540 showed as V5.40-02 (from the
name) where the portal and PCSI say V5.40-2 (COBOL's portal version is V3.5-02: the padding can't
come from the name). In the saved catalogues no VMS<earlier>_ kit lists a later release correctly:
L2A kits list L1 and L2, L1A kits only L1, VMS923X kits list V9.2-2 first.

N28. **Upgrade in place keeps the sign-in and the nightly job** (wrong about the job: it stays
queued but cannot run, N29). 0.1.0 -> 0.1.1 by PRODUCT INSTALL
/VERSION=T0.1-1 /OPTIONS=NOCONFIRM on both nodes (2026-11-24; x86 interactive, AXPBOX in batch; no
patch recovery data on either): PCSI removed T0.1-0 and installed T0.1-1 but did not run the old
kit's remove action (VUPDATE$STARTUP REMOVE), so CREDENTIALS.DAT, [DATA] logs and the queued
VUPDATE_NIGHTLY job stayed; the postinstall step ran and redefined VUPDATE$ROOT. Afterwards the
installed VUPDATE VERSION said 0.1.1 and CHECK signed in with the saved credential (x86 fetched a
fresh catalogue). The credential file was backed up first in case; not needed.

N29. **A queued job holds its procedure by file ID, so an upgrade ends it.** Outside test of 0.1.1
(same tester, released x86 kit, 25-29 Nov 2026; the same three nodes and a fourth on V9.2-3). After
0.1.0 -> 0.1.1 in place on E9.2-4/KVM, the job named VUPDATE_NIGHTLY.COM;1 by file ID (26335,3,0)
where PCSI had written a new ;1, (28211,105,0). At 02:00: `Error opening primary input file
SYS$INPUT`, `File not found`; nothing requeued it, no operator message. Ours the same, seen
2026-12-01: x86 and AXPBOX both have that log of 25-NOV 02:00 and no job. START again restores it.
The test also found: a failed night's reason is lost (only the first message line kept, in a file the
next run purges); PRODUCT REMOVE left other users' nightly jobs (from the code). With a newer SSL3
kit in the source directory PCSI installs it, system-wide and unasked, instead of refusing ours.
Passed: the E9.2-4 download, the SSL3 refusal on V3.0-21, a plain .PCSI kit (fixed 8192),
VMS922X_UPDATE not offered, PERL540 as V5.40-2, the D25 guard in batch both ways, four patches in one
run with the reboot list right, PRODUCT REMOVE leaving nothing. VMS923X_TIMEZONE V1.0 needs a reboot
though the portal says it doesn't. `F$MESSAGE($STATUS)` after VUPDATE gives NOMSG (not looked into).
PRODUCT REMOVE VUPDATE, where patch recovery data exists, gets PCSI's own recovery-data question.

N30. **Phase 5 on both nodes** (2026-12-04, dev tree, test exclusion file and log via
VUPDATE$EXCLUSIONS and VUPDATE$LOG). Unit tests: Linux 258 checks, x86 and AXPBOX 255 (the
real-portal ones are Linux only). x86 (E9.2-4): EXCLUDE OPENSSH,PHP and CXX/HOLD listed with date
and user; CHECK put them under "Excluded on this node" and counted 8 of 11 updates; CHECK/SECURITY
with only PHP's security fix excluded gave VU__CURRENT; UPGRADE OPENSSH/DRY_RUN refused
(VU__EXCLUDED); UPGRADE/UPDATES/DRY_RUN skipped the three and printed eight expected commands
(VU__DRYRUN), also with SYS$COMMAND on NL:; INCLUDE PHP,NOSUCH; a hand-added "BROKEN PIN" line
gave VU__BADEXCL naming line 6; the log had one line per change and nothing for dry runs.
UPGRADE X86ASM/DRY_RUN/DOWNLOAD_ONLY downloaded (MD5 matched) and printed the command read from
VSI-X86VMS-X86ASM-V1001-4-1.PCSI$COMPRESSED, the same as the expected one; the kit was deleted.
First run found INCLUDE asking the CLI for /HOLD, which its syntax lacks (CLI-F-SYNTAX): fixed.
AXPBOX (V8.4-2L2, batch): EXCLUDE CURL, SYS/HOLD, CHECK and UPGRADE/ALL/DRY_RUN the same; with
VUPDATE$TEST_RECOVERY_FILE the dry run printed the D25 warning (RMSDEF, MISC) and asked nothing.
Not run: a real install with the log (installs are the user's), the nightly job reading up to
the Excluded heading, a prerequisite blocked by an exclusion (no such case in either catalogue).
0.2.0 kits (2026-12-04) installed over 0.1.2 on both nodes, no recovery data (x86 interactive,
AXPBOX in batch): VUPDATE VERSION 0.2.0, the sign-in kept, CHECK, EXCLUDE (empty list) and
UPGRADE/ALL/DRY_RUN working from the installed kit; each node's VUPDATE_NIGHTLY job stayed queued
on [DATA]VUPDATE_NIGHTLY_JOB.COM, the first upgrade from 0.1.2 (D27). Its next 02:00 run not yet seen.

N31. **Phase 6 probes: licences** (2026-12-04, read-only; PAK text never printed or copied off
the nodes). (a) Version coverage: every PAK seen has Version 0.0 (or none) and Release Date
(none), so none limits product versions: all of x86's (per product: BASIC, C, COBOL, FORTRAN,
OPENVMS-X86-BOE and -HAOE, VMSCLUSTER ...), AXPBOX's two (ALPHA-LP and ALPHA-SYSTEM, group
licences for all layered products and the OS), and all 49 in the AMBASSADOR_27_X86 bundle. LMF's
comparison could not be tried: that needs a PAK with a version, and a PAK can't be made without its
checksum. $GRANT_LICENSE (LMFDEF items LMF$_PROD_VERSION, LMF$_PROD_DATE) is the service a product
calls; no $LOOKUP_LICENSE in SYS$STARLET_C on x86. The portal gives no link from a kit's product to
its PAK name: kit CXX, PAK CXX-V; on Alpha every layered product is ALPHA-LP; open-source kits need
none. (b) A licence bundle (`bundle_probe`, package 1697, signed in with the stored credentials) is a
5 KB ZIP named for its expiry (..._20270430.zip, MD5 as the portal's) holding a DCL procedure (.txt,
942 lines, 49 `$ LICENSE REGISTER` commands with continuation lines) and a CSV of the same 49 PAKs.
vms-vlmf's vl_pak_import reads all 49 from the .txt (none from the CSV): products, producer and
issuer VSI, termination 30-APR-2027, checksum present, no hardware ID, options X86_64 (PCL for some).
(c) vl_parse_list and vl_parse_show read AXPBOX's `LICENSE LIST/FULL/SELECTION_WEIGHT` and `SHOW
LICENSE` (Linux harness on the saved text): both records, every field, loaded marks; only
vl_lic.avail (32 bytes) cuts "H (Alpha & IA64 Layered Products)" short, cosmetic.

N32. **Phase 6 on both nodes** (2026-12-04, dev tree). Unit tests: Linux 280, x86 and AXPBOX 277
(vms-vlmf's code builds warning-free under VSI C 7.4 on Alpha too). CHECK ran LICENSE LIST/FULL and
read all four x86 bundles and both Alpha ones (detail, download, MD5, unzip in [CACHE], vl_pak_import,
files deleted): only BUNDLE_<n>.SUM files remain, product, producer and end date per line. First run
listed AMBASSADOR_26_X86 as "adds 6, until 30-APR-2026": a bundle that had ended; ended bundle
licences now count for nothing (unit test). After that both nodes report no licence lines, rightly:
every registered licence has no end date (x86 per product; Alpha ALPHA-LP and ALPHA-SYSTEM), and the
bundles' licences either ended or match registered ones. CHECK/SECURITY leaves the licence sections
out; EXCLUDE AMBASSADOR_26_X86 dropped it. UPGRADE AMBASSADOR_27_X86 without /DOWNLOAD_ONLY refused;
with it, downloaded (MD5 matched) and unpacked the .txt and .csv with the VLMF advice, no PCSI kit
asked for; the files were deleted after the test. Not run on the nodes (no such data): a licence
ending within 30 days and a bundle that extends one (unit tests cover both); the nightly job's
separate licence count.
0.3.0 kits (2026-12-04, with vms-vlmf 62c097b's wider Availability field) installed over 0.2.0 on
both nodes, no recovery data (x86 interactive, AXPBOX batch): VERSION 0.3.0, CHECK with the licence
sections read from the installed kit (no "not checked" note, nothing to report), EXCLUDE and
UPGRADE/ALL/DRY_RUN; each nightly job still queued on its job file.

N33. **Stale command definition after an upgrade; clearer refusals** (2026-12-04). The user, in a
session logged in before the 0.2.0 install, got `%DCL-W-IVQUAL ... \DRY_RUN\` from 0.3.0 although
VERSION said 0.3.0: SET COMMAND is per process, so the session kept 0.1.2's CLD. The install tests
missed it, each running VUPDATE$SETUP in a fresh process. Now said in the post-install text, the
kit's text template, README.VMS and the help. A bare `UPGRADE` (or `UPGRADE/DRY_RUN`) gave DCL's
`CONFLICT ... \NOP2\` from the CLD's disallow; the check moved into vupdate.c, as did EXCLUDE/HOLD
without products. Dev tree, x86 and AXPBOX (batch): both now give %VUPDATE-E-FAILED with what to
give; UPGRADE/PATCHES/DRY_RUN unchanged.
0.3.1 kits (2026-12-04) installed over 0.3.0 on both nodes, no recovery data (x86 interactive,
AXPBOX batch): the post-install text shows the re-run-setup note; from the installed kit, VERSION
0.3.1, the bare UPGRADE message, CHECK, EXCLUDE and UPGRADE/ALL/DRY_RUN; nightly jobs still queued.

N34. **/ISSINOHO on both nodes** (2026-12-04, dev tree). The feed (115 KB, 42 repos, generated every
six hours) lacked 0.3.1 an hour after its release, the lag D32 accepts. Every .PCSI asset in it is a
multiple of 8192 bytes. Release downloads redirect to objects.githubusercontent.com: vu_http_download
follows. x86 (E9.2-4): CHECK/ISSINOHO listed 99 family rows for X86 and 4 updates (GAWK, VTOP field
test, ZLIB, ZSTD) beside VSI's 6, exit VU__UPDATES 10; /ALL listed 35 up to date; plain CHECK's
report unchanged (no family lines). UPGRADE/ISSINOHO/DRY_RUN listed the 4 with PRODUCT INSTALL
.../OPTIONS=(NOCONFIRM). UPGRADE GREP without /ISSINOHO: "an ISSINOHO product: add /ISSINOHO".
VUPDATE$FAMILY_URL at a missing page: %VUPDATE-W-FAMILY ... HTTP 404 and the report line, VSI results
intact. With VUPDATE$CREDENTIALS at a missing file and /REFRESH: "VSI catalogue: not checked", the
family's 4 updates. UPGRADE VTOP/ISSINOHO/DRY_RUN/DOWNLOAD_ONLY: SHA256SUMS fetched, kit downloaded
from GitHub, SHA-256 matched, file fixed 8192 records (368 blocks); PRODUCT LIST read it
(PCSI-I-NOTSIGNED: the family's kits are unsigned, so SIGNED_KIT would refuse them); files deleted.
AXPBOX (batch): TEST-OK, image built, CHECK/ISSINOHO/ALL: 44 rows for AXP, its 8 family products all
current, VSI results as before. Not run: a real PRODUCT INSTALL of a family kit, the nightly job
with START ISSINOHO, a node with no ISSINOHO product (the check is one line, vu_family_installed,
unit-tested).
A real install (2026-12-05, x86, dev tree, user's go-ahead): UPGRADE VTOP/ISSINOHO/NOCONFIRM
downloaded and checked the kit and PCSI installed ISSINOHO X86VMS VTOP T0.1-1 over T0.1-0 (status 1,
the kit's own post-install text shown); the change log has the command and its status, the kit
directory was deleted, CHECK/ISSINOHO no longer lists VTOP.
0.4.0 kits (2026-12-05) installed over 0.3.1 on both nodes, no recovery data (x86 interactive,
AXPBOX batch): VERSION 0.4.0, CHECK, EXCLUDE, the bare UPGRADE message (now naming /ISSINOHO),
UPGRADE/ALL/DRY_RUN; from the installed kit, CHECK/ISSINOHO (x86: GAWK, ZLIB, ZSTD; AXPBOX: all
current), UPGRADE/ISSINOHO/DRY_RUN (x86: the 3 without SIGNED_KIT; AXPBOX: nothing to upgrade) and
HELP CHECK /ISSINOHO; nightly jobs still queued on their job files.
With the installed 0.4.0 (2026-12-05, x86): UPGRADE/ISSINOHO/NOCONFIRM installed GAWK V5.4-2E1, ZLIB
V1.4-0E1 and ZSTD V1.6-0E1 from GitHub (each SHA-256 matched, VUPDATE-S-INSTALLED 3 kits); the change
log has each command and status 1, no family kit directory was left, CHECK/ISSINOHO lists no family
update.

N35. **Why CXX and OpenSSH failed to install on x86** (2026-12-07; the user's run of 4-Dec, change log
status %X1652800A for both). Read-only, with the kept kits and a fresh download (bundle_probe, package
1773). **CXX V10.1-4:** PRODUCT LIST: PCSI-E-VALFAILED, "rsa routines::bad signature", so SIGNED_KIT
refused it before installing. The kept kit and a fresh one were byte-identical (MD5) and the ZIP's MD5
matched the portal's; the fresh member, left as the Stream_LF file the probe wrote, validated; set to
fixed 512 RAT=NONE (what VUPDATE wrote, D16) it failed; fixed 512 RAT=CR passed. The ZIP was made on
OpenVMS (create_system 2) and records, in a PKWARE VMS extra field, fixed 512 RAT=CR for the kit and
Stream_LF RAT=CR for its _VNC manifest. Writing the kit straight away with RAT=CR through the C RTL
gave 174709 blocks instead of 174710 (one record lost) and PRODUCT LIST then failed with ACCVIO: hence
D33's RAT=NONE then SET FILE/ATTRIBUTE. With D33, UPGRADE CXX,OPENSSH/DRY_RUN/DOWNLOAD_ONLY in the dev
tree wrote CXX 174710 blocks, fixed 512 RAT=CR, validated (VSIVALPASSED), and OpenSSH (recorded RAT
none) as before, validated. **OpenSSH V9.9-2D:** the kit validates; its preconfigure procedure
(SSH$PRE_INSTALL_TASKS.COM, read from the kit) aborts the install (SSH$PCSI_ABORT, NOT_PRECOND_MET)
when any process of SSH$SSH or SSH$SSHD runs: the SSH server process carrying the session is one. An
SSH session can't install OpenSSH: it needs the console or a TELNET/DECterm session after
@SYS$STARTUP:SSH$SHUTDOWN. The procedure also refuses without the listed privileges or with a
non-default /DESTINATION. Nothing for VUPDATE to change; the help could say so.
Released as 0.4.1 (2026-12-07): both kits installed over 0.4.0 (AXPBOX in batch), nightly jobs kept;
from the installed kit CHECK, CHECK/ISSINOHO, EXCLUDE, UPGRADE/ALL/DRY_RUN and the help. With the
user's go-ahead, on x86 the leftover kits in VUPDATE$ROOT:[KITS] were deleted and the installed 0.4.1
ran UPGRADE CXX/NOCONFIRM: download, MD5, VSIVALPASSED, CXX V10.1-3U1 -> V10.1-4, IVP passed, kit
directory removed. OpenSSH V9.9-2D is still to be installed from the console.
Released as 0.4.2 (2026-12-08), CHECK/ISSINOHO's header with products and kits: both kits installed
over 0.4.1 (AXPBOX in batch), nightly jobs kept; from the installed kit CHECK, EXCLUDE,
UPGRADE/ALL/DRY_RUN, CHECK/ISSINOHO ("42 products, 108 kits for X86", "24 products, 51 kits for AXP",
matching releases.json) and the help.

N36. **PRODUCT REMOVE showed nothing of the nightly jobs it removed** (2026-12-09; issue #1, Edwin
Thornber's third round). On node2 (E9.2-4) PRODUCT REMOVE VUPDATE removed SYSTEM's nightly job and a
second account's, and left a control job of another name held, as designed, but PCSI showed
nothing from `VUPDATE_NIGHTLY STOP ALL`. A probe on x86 with two throwaway products, each whose
removal procedure wrote a line to SYS$OUTPUT and one to SYS$ERROR: with `execute install
"CONTINUE" remove "@..." ;`, as the kit had it, neither line appeared; with `interactive` added to
that statement, both did, in a batch job with /OPTIONS=NOCONFIRM too. PCSI has no `execute remove`
statement (`%PCSI-E-PDFUDK, undefined keyword \remove\`). Changed: the kit's removal statement is
`interactive`, and STOP names each job it removes: `VUPDATE_NIGHTLY: removed entry 708, queued by
IAIN on SYS$BATCH`, then the count. That line was run on x86 with a copy of the procedure looking
for a dummy held job of another name (so the real nightly job, which was left as it was, was not at
risk); a second STOP removed nothing. The same probe on the Alpha (AXPVMS, V8.4-2L2) gave the same:
nothing without `interactive`, both lines with it. Not run: a real PRODUCT REMOVE of VUPDATE (it
would delete the node's saved portal sign-in).
Released as 0.4.3 (2026-12-09): both kits built (324 unit checks, TEST-OK, IMAGE-OK) and installed
over 0.4.2 in batch, nightly jobs kept (x86 entry 562, AXPBOX 505); from the installed kit VERSION
(`vupdate 0.4.3`) and CHECK/ISSINOHO ("42 products, 110 kits for X86", "24 products, 53 kits for
AXP").

N37. **The field test of 0.1.2 → 0.4.0 → 0.4.2 on node2** (8-9 Dec 2026; issue #3, Edwin Thornber's
third round; E9.2-4, no patches, SSL3 V3.0-22, KVM). As seen there, all passed: 0.1.2 installed
fresh, LOGIN, CHECK (183 kits, 10 updates), START 12:15; its job ran and requeued holding the job
file in [DATA] by the same file ID. 0.4.0 over it with the job queued: VUPDATE_NIGHTLY.COM replaced
(new file ID), the job still queued on the unchanged job file, CREDENTIALS.DAT the same file; the
job's next natural run (9 Dec 12:15) used 0.4.0's procedure, ended without error and queued itself
for 10 Dec from the same job file. 0.4.2 over 0.4.0 the same, the run brought forward with `SET
ENTRY 6/AFTER=17:15` (the job and its file kept; README.VMS now gives this). PRODUCT REMOVE with
SYSTEM's job, a second privileged account's (its own START, which left SYSTEM's alone) and a held
control job of another name: both VUPDATE_NIGHTLY jobs gone, the control job kept, [VUPDATE...]
and VUPDATE$STARTUP.COM gone, VUPDATE$ROOT deassigned; nothing shown about the jobs (N36, fixed in
0.4.3). START with ISSINOHO: `ISSINOHO family: 42 products, 109 kits for X86 (fetched now)`. The
licence count: `; 1 licence finding(s)`. The control run's operator message reached OPERATOR.LOG,
though a search two minutes after it did not find it yet (OPCOM, not VUPDATE). A first LOGIN failed
with `Could not resolve: kc.teracloud.com`: the node's own resolver was off. Not tested there: the
failure mail.

N38. **PCSI's progress text overwrote the removal's last line** (2026-12-10; issues #4 and #5, Edwin
Thornber's fourth round, node2, E9.2-4). The real PRODUCT REMOVE VUPDATE that N36 did not run
passed there with 0.4.3 (#4): with SYSTEM's and EDWIN's nightly jobs queued and a held control job
of another name, it printed `removed entry 12, queued by EDWIN on SYS$BATCH` and `removed entry 10,
queued by SYSTEM on SYS$BATCH`, removed both, left the control job, and left no product,
VUPDATE$ROOT, [VUPDATE...] or startup file; the upgrade 0.4.2 → 0.4.3 before it kept the job, its
job file and the sign-in, and a reinstall, sign-in and START 20:00 ISSINOHO after it worked. But
the count line, `VUPDATE_NIGHTLY: 2 queued job(s) removed`, was overwritten on the terminal, which
was left with `...100%ved` (#5). The cause, from a probe on x86 with two throwaway products whose
interactive removal procedure printed the same three lines, removed from a terminal session
(`tools/ptydrive.py`) and the raw bytes kept: VMS ends each record written to a terminal with a
carriage return, not a line feed, and PCSI writes its progress text straight after, so
`...removed\r...70%...80%...100%` lands on the last line printed. With a blank line written after
the count, the bytes were `...removed\r\n\r...70%...`: PCSI overwrote the empty line and the count
stayed. The install text already ended with a blank line, which is why only the removal showed it.
Changed: VUPDATE$STARTUP.COM REMOVE writes a blank line after VUPDATE_NIGHTLY STOP (not STOP
itself, so STOP run by hand prints nothing more). Not run: a real PRODUCT REMOVE of 0.4.4 (it would
delete the node's saved portal sign-in); the probe shows the bytes it changes.
Released as 0.4.4 (2026-12-10): both kits built (324 unit checks on VMS, 327 on Linux, TEST-OK,
IMAGE-OK) and installed over 0.4.3 in batch, nightly jobs kept (x86 entry 766, AXPBOX 609); from the
installed kit VERSION (`vupdate 0.4.4`), the blank line found in SYS$STARTUP:VUPDATE$STARTUP.COM,
and CHECK/ISSINOHO ("42 products, 112 kits for X86", "24 products, 55 kits for AXP").
