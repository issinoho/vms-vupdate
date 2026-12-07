# Decisions

D1 (user, 2026-11-21). **C + libcurl**, shipped as an ISSINOHO PCSI kit like the rest of the
vms-* family. Rejected: Python (VSI Python is x86-only), DCL around curl (JSON and version
comparison too fragile).

D2 (user, 2026-11-21). **Own credential store** with its own LOGIN, independent of VSI VSP.
Rejected: reusing VSP's `VSP$ROOT:<user>.CFG` (undocumented scrambled format, and VSP doesn't
exist on Alpha); prompting every run (rules out the nightly check). The store is obfuscation,
not encryption, and the docs must say so.

D2a (user, 2026-11-21). **Targets: x86-64 and Alpha. Not IA64.** v1 extras: nightly batch check
(never installs), opt-in field-test kits, a not-in-catalogue report.

D3 (2026-11-21, phase 0). **libcurl: vms-curl's static CURLLIB.OLB** (curl 8.22, OpenSSL via
VSI SSL3 shareables, zlib and zstd from vms-zlib/vms-zstd). The first choice was the VSI CURL
kit's `SYS$COMMON:[CURL.LIB]LIBCURL.OLB`, but on x86 (8.13.0) that library needs nghttp2,
libssh2 and LDAP, which the kit doesn't ship (284 undefined symbols), and on Alpha it is 8.0.1
from 2023. vms-curl builds the same way on both targets and is ours to update. Build locations come
from logicals (tools/env-<node>.com, git-ignored). Open: vms-curl's kit ships no library yet.

D4 (2026-11-21). **Versions come from the kit name, not the portal's version field**, when the
name holds one (`-[VAXTEB]MMmm` or `-[VAXTEB]N.N`). The field is inconsistent:
`A10.1-3250403` for kit `...-A1001-3_250403-1` (PCSI says A10.1-3_250403), `V1.10-14A-1` for
`...-V0110-14A-1` (PCSI V1.10-14A). The final all-digit group after another group is the kit
revision and is dropped. Names with letters after MMmm (`V0909A-2`) fall back to the field.

D5 (2026-11-21). **Version comparison**: stage letter ignored; numbers numeric; letter runs as
strings; separators ignored; trailing zeros dropped (V9.2 == V9.2-0); letters older than a
number in the same place. Consequence: LUA V5.3-5H is current (the prototype's "V5.3-5H-1
update" was the kit revision).

D6 (2026-11-21). **Release vs field test**: only V (or no letter) is a release. A/B/E/T/X kits are
offered only with /FIELD_TEST, or when the installed version is itself non-release.

D7 (2026-11-21). **Applicability**: patches (type E) need the running version in minos, or a
family code that names it (VMS923X_ = V9.2-3, VMS842L2A_ = V8.4-2L2). Catalogue rows carry only the
*first* minos (DCL V4.0: row V9.2-2, detail [V9.2-2, V9.2-3]), so vu_patch_needs_detail picks
kits whose detail must be fetched and merged. Products: running version >= the lowest minos.
OS kits: always (they are reported, never installed).

D8 (2026-11-21). **Installed patches come from PCSI's MAINTENANCE column** of PRODUCT SHOW
PRODUCT /FULL. Only the newest applicable kit of each patch family is offered (V5.0 supersedes
V4.0). ECOs for layered products (e.g. PERFMGMT ECO1) only when the product is installed.

D9 (2026-11-21). **Producers matched**: VSI, HP, HPE, DEC, CPQ, COMPAQ. Other producers'
products (ISSINOHO, VMSPORTS, SCI, MIMER...) are never matched by name.

D10 (2026-11-21). **"Critical" = security text**: eco_rating was "1" on every patch seen, so it
can't rank. A patch counts as a security fix when its description contains CVE-, security,
vulnerab or exploit. restart_required marks reboot kits.

D11 (2026-11-21). **Committed fixtures are synthetic or our own output**: PRODUCT SHOW PRODUCT
listings from the nodes, and catalogue subsets with VSI's descriptions replaced. Real portal
replies stay in git-ignored tests/data/real/ and add checks when present.

D12 (2026-11-21). **JSON: cJSON 1.7.18**, vendored unmodified in src/third/cjson (MIT), compiled
without our warning rules.

D13 (2026-11-21, phase 1). **Credential store: AES-256-GCM** (OpenSSL libcrypto, already linked
for curl) under SHA-256 of a label, the node key (SCSNODE | SCSSYSTEMID | HW_NAME) and a random
salt; text file (magic line + hex). Rejected: plain XOR scrambling as VSP does (no tamper check,
and it reads as security it isn't). Still obfuscation (D2): the key comes from values any process
can read, so file protection (owner only) is the real barrier; the sealing keeps plaintext out of
backups, makes a copied file useless on another node, and detects edits. Changing SCSNODE means
VUPDATE LOGIN again.

D14 (2026-11-21, phase 1). **Messages and exit status**: a MESSAGE file (facility VUPDATE, 1903)
linked into the image. CHECK exits with VU__CURRENT (success) when there is nothing to do and
VU__UPDATES (informational) when there is, so batch jobs can test $STATUS. The C code computes the
condition values itself (VU_MSG in vupdate.c), checked against MESSAGE/LIST (N13).

D15 (2026-11-21, phase 1). **CHECK signs in only when it has to fetch**: the catalogue is cached for
1 h and package details for 24 h in VUPDATE$ROOT:[CACHE] (/REFRESH skips the cache). A CHECK answered
from the cache needs neither credentials nor the network. Patch details are fetched for the
D7 minos merge and for the flags (security text, restart_required) of the patches reported.

D16 (2026-11-21, phase 2). **VUPDATE extracts kit ZIPs itself** (src/app/vu_kit.c, zlib inflate, CRC
checked, ZIP64 and encryption refused, member names flattened and checked). The Alpha has no unzip
and x86 only an unsupported one. PCSI kit files are written as fixed 512-byte records (VSI's
instruction for transferred kits); manifests and other files as Stream_LF. Self-extracting .ZIPEXE
kits (offsets not adjusted) are handled by working out the prefix from the end-of-directory record.

D17 (2026-11-21, phase 2). **Prerequisites**: from each kit's detail, transitively; those already
installed (product at that version or newer) or made for another OpenVMS version (L1 variants listed
on L2 kits, N19) are skipped. Order: vu_install_order (prerequisites first, else plan order).
installation_order is per kit and ignored across kits. OS upgrades are never installed.

D18 (2026-11-21, phase 2). **Install command**: `PRODUCT INSTALL <product> /PRODUCER /BASE_SYSTEM
/SOURCE=<kit dir> [/SAVE_RECOVERY_DATA for patches] /OPTIONS=(SIGNED_KIT,NOCONFIRM)` in a subprocess
on the user's terminal. SIGNED_KIT makes PCSI refuse a kit that fails VSI signature validation. UPGRADE
asks before installing (needs a terminal) unless /NOCONFIRM; stops after a kit that needs a reboot.
The kit directory is deleted after a successful install, kept on failure and with /DOWNLOAD_ONLY.

D19 (2026-11-21, phase 3). **UPGRADE selectors and /NOREBOOT**: /PATCHES and /UPDATES select all
findings of that kind (beside names, /ALL, /SECURITY). /NOREBOOT drops kits with restart_required and,
transitively, kits needing a dropped kit. VUPDATE asks once for the whole list, so PCSI's own
selection question is always skipped (NOCONFIRM); kit-specific questions still come. The OS product
VMS ("Oper System") is no longer reported: OPENVMS stands for the OS.

D20 (2026-11-21, phase 3). **Help**: a DCL help library built from src/plat/vms/vupdate.hlp into
VUPDATE$ROOT:[HELP]VUPDATE.HLB, shown by `VUPDATE HELP [topic...]` (LBR$OUTPUT_HELP, prompting on a
terminal). Inserting it into SYS$HELP:HELPLIB.HLB, for plain `HELP VUPDATE`, is a kit-install
question (system-wide: ask the user, phase 4).

D21 (2026-11-21, phase 3). **Release-note dependencies and failures.** UPGRADE fetches each kit's
release notes (cached in [CACHE]NOTES_<file>.TXT) and adds the KIT DEPENDENCIES to its prerequisites,
resolved to the newest applicable catalogue kit at that version or later. Ones made for another
OpenVMS version are skipped as before; ones neither installed nor in the catalogue only warn (VSI's
kit procedure enforces what's really required). When an archive holds several kits, the one for the
product is installed, preceded by any the notes name for this version that aren't installed (each
its own PRODUCT INSTALL, as the notes ask). A kit that fails is kept and reported; the run carries on
with kits that don't need it, and ends with VU__PARTIAL (error).

D22 (2026-11-21, phase 3). **One reboot, and a second try.** UPGRADE no longer stops after a kit
that needs a reboot (VSI's kit dialogue: several ECO kits may be installed before one reboot); it lists
them at the end with VU__REBOOT. Install failures are retried once after all other kits, because VSI
kits enforce prerequisites the portal and notes don't list (N23) and PCSI rolls a failure back.
Replaces the stop-after-reboot rule of D18.

D23 (2026-11-21, phase 4). **Kit**: ISSINOHO <arch>VMS VUPDATE, 0.1.0 = T0.1-0 (vu_version.h; MAKE_KIT
checks VUPDATE VERSION). Installs [VUPDATE.SYSEXE] image, [COM] CLD, setup and nightly procedures,
[HELP] help library, [DATA] CA bundle (curl.se's Mozilla bundle, MPL 2.0), [CACHE], [KITS], and
SYS$STARTUP:VUPDATE$STARTUP.COM, which defines VUPDATE$ROOT and makes [DATA], [CACHE] and [KITS]
owner-only. Depends on VSI SSL3; libcurl, zlib and zstd are static, so vms-curl needs no release for
it (D3's open item closed). The kit changes no DCLTABLES, HELPLIB, SYSTARTUP or SYLOGIN: the verb is
per process (VUPDATE$SETUP.COM in a system manager's LOGIN.COM), as in the other vms-* kits.
PRODUCT REMOVE deletes the saved credentials, cache and kept kits and stops the remover's nightly job.

D24 (2026-11-21, phase 4). **Nightly check**: VUPDATE_NIGHTLY.COM START/STOP/NOW; the job requeues
itself first, then runs CHECK as the submitting user (whose LOGIN it uses), and compares the findings
(report minus its date lines) by checksum with the last run. On change: REQUEST to the operator and,
with VUPDATE$NOTIFY_MAIL, mail. Never installs.

D25 (user, 2026-11-21, after N26). **Guard patch recovery data.** Installing a full kit deletes all
patch recovery data. UPGRADE puts full kits before patches where prerequisites allow; before
installing, if it would install a full kit while recovery data exists (PRODUCT SHOW RECOVERY_DATA) or
after a patch of the same run, it lists the patches affected and asks, even with /NOCONFIRM.
Without a terminal it installs nothing then, unless /DISCARD_RECOVERY_DATA is given (VU__RECOVERY).
install_kit checks again before each full kit. VUPDATE$TEST_RECOVERY_FILE (tests only) feeds a
saved listing. Verified on AXPBOX: refusal in batch, the question (answered NO) on a terminal, and no
question with no recovery data.

D26 (2026-11-24, after N27). **0.1.0 test fixes.** (a) The kit requires SSL3 V3.0-22 (`version
minimum`). (b) A patch whose family code names a release earlier than the node's never applies,
whatever minos the portal lists: the name is the kit's own claim. Those kits' details are no longer
fetched (20 fewer on AXPBOX). (c) Downloads name the version the kit lists (vu_entry_os_for: the
node's when listed, else the newest listed below it), not the node's own. (d) Plain .PCSI kits are
written as fixed 8192 (D16 stays for .PCSI$COMPRESSED). (e) The shown version is the portal's when it
equals the name's and has as many '-' fields (V5.40-2, but V5.0 for a patch the portal calls V5.0-0).
Verified on the x86 node (E9.2-4, 2026-11-24): UPGRADE X86ASM /DOWNLOAD_ONLY (minos V9.2-2, V9.2-3)
downloaded, MD5 matched and unpacked (fixed 512 .PCSI$COMPRESSED); the same run with the node's
version sent gave "HTTP 409: OS version conflict". (b) and (e) by unit tests and vucheck on the saved
catalogues (plans unchanged); (a) and (d) not yet run (no new kit built; no plain .PCSI kit offered).

D27 (user, 2026-12-01, after N29). **The nightly job runs a job file no upgrade replaces.** START writes
[DATA]VUPDATE_NIGHTLY_JOB.COM once (never rewritten, not in the kit) and submits that; it calls
VUPDATE_NIGHTLY RUN by name. Rejected: requeueing from the postinstall, as the job must run as its
submitter (SUBMIT/USER, CMKRNL). A job from 0.1.1 or earlier still cannot be saved: the post-install
text says to START again. A failed check's messages all go to the batch log and NIGHTLY_FAILURE.LIS,
kept until the next failure, which the operator message names and the mail sends (it sent the last
good report). PRODUCT REMOVE runs STOP ALL, every user's job. Verified 2026-12-01 on x86 and AXPBOX
with a copy under another job name and a stand-in for VUPDATE CHECK: with the procedure replaced by a
new ;1 while queued, the job ran and requeued itself, and an old-style job beside it failed with File
not found; both message lines kept through later good runs; STOP ALL removed the job. Both kits
installed over 0.1.1 the same day (x86 interactive, AXPBOX in batch): the sign-in kept, CHECK working,
the post-install warning shown, START's job on the job file. Not yet run: its first real 02:00 run, an
upgrade from 0.1.2, STOP ALL against another user's job, the mail.

D28 (user, 2026-12-04, phase 5). **Dry run: UPGRADE /DRY_RUN.** Selects, resolves prerequisites
(release notes are fetched to [CACHE] as in a real run) and orders as usual, shows what a real run
would skip and the recovery-data warning (D25) without asking, then prints each kit's `PRODUCT
INSTALL` command and installs nothing: no terminal needed, no kit downloaded, exit VU__DRYRUN
(informational). Without a download, PRODUCT INSTALL's product, producer and base system can only be
expected from the portal kit name (producer prefix, else the installed product's, else VSI; base from
the architecture), so those lines say "expected". With /DOWNLOAD_ONLY the kits are downloaded and
unpacked into [KITS] as usual and the commands printed are the exact ones, from the .PCSI file names,
including any other kits of an archive installed first (D21). Rejected: always downloading (slow, fills
the work directory).

D29 (user, 2026-12-04, phase 5). **Exclusions: VUPDATE EXCLUDE and INCLUDE.** `VUPDATE EXCLUDE
product[,...]` never offers the product; `/HOLD` holds it at its installed version (no update, but
its ECO kits, such as PERFMGMT V3.1-1ECO1, are still offered; a held OpenVMS patch family gets no newer
kit); `VUPDATE INCLUDE product[,...]` takes the entry away; `VUPDATE
EXCLUDE` alone lists them. Stored per node in VUPDATE$ROOT:[DATA]EXCLUSIONS.DAT (owner-only like the
rest of [DATA]), one `NAME EXCLUDE|HOLD date user` line each, written only by these commands; a line
VUPDATE can't read is an error naming the line, never skipped. Names match as UPGRADE's do: the PCSI
name, or the part of an OpenVMS patch family after its code (SYS excludes VMS842L2A_SYS and its
successors). CHECK lists excluded findings last, in their own section, not counted in the exit status;
the nightly job stops reading at that heading, so they don't count as changes. UPGRADE skips them under
/ALL, /PATCHES, /UPDATES and /SECURITY, saying so; a named one is refused ("VUPDATE INCLUDE it first"):
no override qualifier, so an exclusion can't be bypassed by a routine command. A kit whose
prerequisite is excluded (or a held product's update) is skipped as blocked. The matching is in
src/core (vu_excl_*). Rejected: a hand-edited file (typos found late).

D30 (2026-12-04, phase 5). **Change log.** Each PRODUCT INSTALL (command, status) and each EXCLUDE or
INCLUDE is appended to VUPDATE$ROOT:[DATA]VUPDATE.LOG (VUPDATE$LOG overrides) with the time, node and
user, as vms-vlmf's D5. A dry run and CHECK change nothing and log nothing. Failing to write the log
warns and goes on: the install itself has its PCSI history.

D31 (user, 2026-12-04, phase 6, after N31). **Licences: report, never change; no coverage check.**
No VSI PAK seen limits versions and the portal doesn't say which PAK a kit needs (N31), so there is no
check before installing. Instead, read-only: (1) CHECK and the nightly job list registered licences
(`LICENSE LIST/FULL`, active ones) ending within 30 days; (2) for each licence bundle (type D) in the
catalogue for this node, VUPDATE downloads it (a few KB), unpacks it in [CACHE], reads its PAKs and
deletes the files, keeping only a summary (product, producer, termination; never authorization or
checksum) in [CACHE]BUNDLE_<n>.SUM for 7 days, and lists the bundle when it would extend a registered
licence or add one. A licence database VUPDATE can't read (LICENSE LIST fails: privileges) leaves the
licence sections out with a note; it is not an error. Licence lines don't change CHECK's exit status
(that counts kits) but are findings for the nightly job. (3) `UPGRADE <bundle> /DOWNLOAD_ONLY` downloads
and unpacks a bundle into [KITS], with no PRODUCT INSTALL, and says to register its PAKs with vms-vlmf
(GOLD A reads the LICENSE REGISTER procedure as it is) or LICENSE REGISTER; without /DOWNLOAD_ONLY a
bundle is refused. LMF parsing and PAK reading are vms-vlmf's vl_lic.c, vl_util.c and vl_types.h,
copied unmodified into src/third/vlmf (from vms-vlmf 8f8f212, then 62c097b), as cJSON (D12); a shared family library
waits for a third user. Rejected: a pre-install check (needs a hand-kept kit-to-PAK table, and nothing
to compare against).

D32 (user, 2026-12-04, phase 7). **/ISSINOHO: the ISSINOHO family from GitHub.** CHECK and UPGRADE
take /ISSINOHO, which adds the installed products of producer ISSINOHO (D9 still keeps them away from
the VSI catalogue). Source: the family site's feed, https://openvms.issinoho.com/releases.json
(VUPDATE$FAMILY_URL overrides), which vms-grep's Pages job rebuilds every six hours and on a
release-published dispatch; cached 1 h in [CACHE]FAMILY.JSON, /REFRESH as for the catalogue. Every
release in it with an asset `ISSINOHO-<base>-<product>-<version>.PCSI` for this node's base system,
downloaded from `https://github.com/issinoho/<repo>/releases/download/`, is a candidate; the newest
by version wins, with D6's field-test rule (a release's newest kit may be for another architecture
only: vms-grep's vms4 is Alpha-only, x86 stays on vms3). The feed's shape is checked; anything
else is an error naming where, never guessed at. Installed products only (user): products not in the
feed are left out, and no family product is offered fresh. **Invisible otherwise (user):** without
/ISSINOHO nothing changes, and with it on a system with no ISSINOHO product nothing is fetched and the
report is unchanged. A feed that can't be read is a warning plus a report line; the VSI results still
come. Without VSI credentials (no store, no fresh catalogue cache) CHECK/ISSINOHO reports the family
alone. Install: the release's SHA256SUMS is fetched and must list the kit; the .PCSI is downloaded to
the kit directory as a stream file, its SHA-256 compared, then set to fixed 8192 (as the family's
READMEs do); PRODUCT INSTALL without SIGNED_KIT (the kits are unsigned, PCSI-I-NOTSIGNED, N34),
logged as other installs. Family kits are full kits, so D25's recovery-data guard applies. VUPDATE's
own kit goes last in a run. CHECK lists family updates in their own section after VSI's, counted in
the exit status; /ALL adds "ISSINOHO family, up to date". UPGRADE/ISSINOHO alone selects the family's
updates; with names, /ALL or /UPDATES it only widens what they choose from. Exclusions (D29) apply by
name. Nightly: `VUPDATE_NIGHTLY START [time] ISSINOHO` writes [DATA]NIGHTLY_OPTIONS.DAT, which RUN
reads for CHECK's qualifiers (the job file is never rewritten, D27); START without it deletes the
file. Rejected: the GitHub API directly (about 45 calls a refresh against 60 an hour without a token),
always on (a cost and a report change for people who don't use the family).

D33 (2026-12-07, after N35). **Kits keep the record attributes their ZIP records.** ZIPs made on
OpenVMS carry each file's RMS attributes (PKWARE VMS extra field 0x000c, the FAT), and PCSI's
signature check covers them: VSI's CXX V10.1-4 kit is fixed 512 with RAT=CR and fails validation
as RAT=NONE. vu_unzip reads the field and passes it to the member opener; a PCSI kit recorded as
fixed (or plain Stream_LF) is written in that format with RAT=NONE, and any recorded RAT (CR, FTN,
PRN, BLK) is set afterwards with SET FILE/ATTRIBUTE: written directly with RAT=CR the C RTL lost the
last 512-byte record. Without the field, or for another format, D16 and D26 stand. Other members
are written as before.

