# VUPDATE plan

A winget-style updater for VSI kits: compare the PCSI inventory with the VSI Service Platform
catalogue, then offer to download and install newer kits, OS patches and security fixes.
Started 2026-11-21.

Working name VUPDATE, repo `issinoho/vms-vupdate`, kit `ISSINOHO <arch>VMS VUPDATE`.
Decisions (user, 2026-11-21): C + libcurl; own credential store; v1 extras: nightly batch
check, opt-in field-test kits, a not-in-catalogue report. v1 targets **x86-64 and Alpha**;
IA64 is out of scope (user, 2026-11-21). Code must build with VSI C 7.4 on Alpha V8.4-2L2 as well as
VSI C 7.7 on x86: ANSI C, 32-bit pointers, no x86-only RTL.

Background: docs/NOTES.md (portal API, auth, catalogue fields, PCSI output). Decisions: docs/DECISIONS.md.

## Commands (DCL CLD verb)
| Command | Does |
|---|---|
| `VUPDATE LOGIN` | prompts for email and password, tests them against Keycloak, saves to the store |
| `VUPDATE LOGOUT` | deletes the stored credential |
| `VUPDATE CHECK [/SECURITY] [/FIELD_TEST] [/ALL] [/OUTPUT=f]` | inventory vs catalogue: updates, OS patches, OS upgrades; `/ALL` adds the not-in-catalogue list |
| `VUPDATE UPGRADE <product> \| /ALL \| /SECURITY [/NOCONFIRM] [/FIELD_TEST] [/DOWNLOAD_ONLY] [/WORK=dir]` | resolve prerequisites, download, verify MD5, unzip, `PRODUCT INSTALL` in order |
| `VUPDATE SHOW <product>` | portal detail: description, files, prereqs, restart flag, minos |

Exit status: success = nothing to do; informational code = updates available (for batch use).

## Modules
1. **http.c**: libcurl easy handle. CA bundle shipped with the kit. Proxy via logical
   VUPDATE$PROXY. Token cache in memory, refreshed every 180 s (use refresh_token if Keycloak returns one).
2. **auth.c / store.c**: Keycloak password grant (client_id=sp). Store at
   `VUPDATE$ROOT:[DATA]CREDENTIALS.DAT`, owner SYSTEM, protection (S:RWED,O:RWED,G,W).
   Scrambled with a per-node key derived from SCSSYSTEMID + hardware ID, so a copied file doesn't
   work elsewhere. Document honestly that this is obfuscation, not encryption: anyone with
   SYSPRV/BYPASS can recover it.
3. **inventory.c**: PCSI product list. Preferred route: the PCSI callable interface, if
   documented on VSI kits. Fallback: spawn `PRODUCT SHOW PRODUCT */FULL` to a file and parse it.
   Also `PRODUCT SHOW HISTORY` for patches already installed. OS version from SYI$_VERSION, arch
   from SYI$_ARCH_NAME.
4. **catalog.c**: PUT /vsp/pkgman/packages {"sysarch":[arch]}, then filter on minos ∋ current OS.
   Detail via GET .../package (X-Pkg-Id), fetched only for candidates. Cache the catalogue for
   1 h in VUPDATE$ROOT:[CACHE].
5. **match (src/core, done in phase 0)**: vu_ver (version compare, kit-name decoding), vu_pcsi
   (PRODUCT SHOW PRODUCT parser incl. the MAINTENANCE column), vu_cat (catalogue/detail JSON),
   vu_plan (updates, patches, OS upgrades, not-in-catalogue, install order). See D4-D9.
6. **patch.c**: type E kits for this OS version not yet installed. Topological order from
   prereq.installation_order. Flags: SECURITY when the description matches CVE-/security/
   vulnerability/exploit; REBOOT when restart_required=1. Type V newer than running = "OS upgrade
   available" (report only, never installed).
7. **install.c**: GET download → uuid → GET download/<uuid> to VUPDATE$ROOT:[KITS], then MD5
   check (skipped with a warning when the portal has none), unzip, find exactly one .PCSI or
   .PCSI$COMPRESSED, and `PRODUCT INSTALL <name>/SOURCE=dir/KIT_TYPE=.../SAVE_RECOVERY_DATA`
   (patches) interactively, or /NOCONFIRM. Stop the run after a REBOOT kit.
8. **JSON**: bundle cJSON (MIT; one .c file, ANSI C).

## Batch check
`VUPDATE$ROOT:[COM]VUPDATE_NIGHTLY.COM` resubmits itself daily on SYS$BATCH and runs `VUPDATE CHECK`.
On change it reports via OPCOM; VMSNOTIFY and MAIL are optional, set by logical. It never installs.
Like SSHLOGS in vms-dcl-tools.

## Phases
0. **Done 2026-11-21.** Repo scaffold, CLD draft, build_vms.com for x86 and Alpha, core library
   + unit tests (Linux, x86, Alpha), libcurl link probe on both (vms-curl CURLLIB.OLB + SSL3:
   libcurl 8.22.0, OpenSSL 3.0.22, both portal hosts reached).
1. LOGIN/LOGOUT/CHECK on the x86 node, then the Alpha. Check the output against tests/unit/vucheck on
   saved replies. **Done 2026-11-21** (N17).
2. SHOW + UPGRADE with /DOWNLOAD_ONLY, then a real install of a low-risk kit (ask first; LUA
   turned out to be current, see D5) with SAVE_RECOVERY_DATA. **Done 2026-11-21** (N18-N21):
   downloads verified on AXPBOX; VMS842L2A_TIMEZONE installed by the user with VUPDATE UPGRADE.
3. **Done 2026-11-21** (N22-N24): all 38 L2 patches on AXPBOX installed through VUPDATE in three runs.
   Patch path: prereq ordering + security flag, tested on the Alpha (V8.4-2L2 has SYS-V0500 etc.). The x86 node
   (E9.2-4) has no patches yet.
4. Nightly batch, x86 + Alpha kits, release per the vms-* family process. **In progress 2026-11-21**:
   nightly verified in the dev tree on AXPBOX (D24, N25); kits built on both (D23). Waiting: kit
   install test (system-wide, user's go-ahead), GitHub repo and release, family site.
5. **Built 2026-12-04, not released** (from forum feedback on 0.1.2): for production systems, show
   what a run would do without doing it, and keep routine runs away from chosen products. Decisions
   D28 (dry run), D29 (exclusions), D30 (change log); verified in N30. The design notes below are
   kept as written; where they differ, the decisions rule (no override qualifier, for one).
   - **Dry run**: `UPGRADE ... /DRY_RUN` (name to settle) resolves the selection and prerequisites as
     usual, then prints the ordered kit list and the exact `PRODUCT INSTALL` command for each kit
     (qualifiers included, /SOURCE as it would be) and installs nothing. It also shows the decisions a real run
     would make: kits dropped by /NOREBOOT, the recovery-data question (D25), and archives holding
     several kits (D21). Open: whether it downloads. The command for an archive's kits, and a
     kit's /BASE_SYSTEM, are only known after unpacking. Either print placeholders without
     downloading, or download and unpack (as /DOWNLOAD_ONLY does) to print them exactly.
   - **Exclusion list**: a per-node list, kept in `VUPDATE$ROOT:[DATA]` (format and name to settle), of
     products never offered, or held at a version: newer kits of a held product are left out, but
     patches for its current version are still offered. CHECK lists excluded findings in a
     separate section so they stay visible; the nightly checksum (D24) ignores them. UPGRADE skips
     them under /ALL, /PATCHES, /UPDATES and /SECURITY, refuses them when named unless a qualifier
     overrides that, and warns when a needed prerequisite is excluded instead of installing it. A
     VUPDATE command to add and remove entries, or an edited text file: to decide. The matching
     belongs in src/core (the plan takes the list as strings).
   - **Command log**: as in vms-vlmf (its D5), each `PRODUCT INSTALL` and its outcome is appended
     to a log file, so a run can be reviewed afterwards.
6. **Built 2026-12-04, not released (D31, N32).** Probes done (N31); design settled in D31: no
   pre-install check; expiry and bundle reports and the VLMF hand-off as below. Earlier notes: The findings change the
   plan: no VSI PAK seen limits versions, and nothing maps a kit to its PAK name, so the pre-install
   coverage check has little to act on and would need a hand-kept alias table; expiry and newer
   bundles need neither. As first planned: licence checks, all read-only, using vms-vlmf's LMF parsing
   (`src/core/vl_lic.c`: `vl_parse_list`, `vl_parse_show`, `vl_lic_term_days`, `vl_pak_import`).
   VUPDATE never registers, modifies or loads a licence: changes stay in VLMF.
   - Probes first: (a) how LMF compares a PAK's Version and Release date with a product's version
     and release date, on a scratch database, so the coverage check reflects what LMF actually does;
     (b) what a portal licence bundle (type D, e.g. AMBASSADOR_27_X86) holds once downloaded:
     PCSI kit, a ZIP of PAK files, or something else; (c) VLMF's parser on Alpha's
     `LICENSE LIST/FULL` (VLMF targets x86 and IA64).
   - **Pre-install licence check**: before UPGRADE installs a layered product, warn when its PAK
     is missing, disabled, expiring within 30 days or, per probe (a), doesn't cover the new
     version. A warning, not a refusal; listed with the kits before the confirmation question.
   - **Licence status in CHECK and the nightly job**: licences expiring within 30 days, and portal
     licence bundles newer than those registered (AMBASSADOR_27 when 26 is loaded).
   - **Licence bundles handed to VLMF**: `UPGRADE <bundle> /DOWNLOAD_ONLY` fetches and unpacks it
     and says to register its PAKs with VLMF (GOLD A reads PAKs from a file); per probe (b).
   - Open: copy `vl_lic.c` into VUPDATE with its origin noted (as cJSON, D12), or start a shared
     family core library. Copying is simpler; the copies would drift.
7. **Released 2026-12-05 as 0.4.0 (D32, N34): `/ISSINOHO`.** The user asked for a switch that adds
   the whole ISSINOHO family on GitHub to the update process. Settled with the user: the list comes
   from the family site's feed (one fetch, no GitHub rate limit), downloads from the GitHub release
   assets checked against SHA256SUMS; installed products only; the nightly job opt-in at START; and
   (user, mid-way) someone who uses no ISSINOHO product must see no difference at all.
   A real install (VTOP on x86) went through UPGRADE/ISSINOHO. Not yet run: START ISSINOHO's job.
   **0.4.1 (2026-12-07, D33, N35):** unpacked kits keep the record attributes their ZIP records;
   VSI's CXX V10.1-4 failed its signature check without them.
   **0.4.2 (2026-12-08):** CHECK/ISSINOHO's header gives products and kits ("42 products, 108 kits
   for X86"): the kit count has every release of each repo and read like a product count.
   **0.4.3 (2026-12-09, N36, issue #1):** PRODUCT REMOVE names each nightly job it removes (entry,
   owner, queue): the kit's removal step is interactive, so PCSI shows what it prints.
   **0.4.4 (2026-12-10, N38, issue #5):** the count of jobs removed stays on screen: the removal
   step ends with a blank line, which PCSI's progress text overwrites instead.
Not planned: IA64.

## Open questions / risks
- The portal API is undocumented and VSP-internal: x-app-version 3.1-1 today, and it may change.
  Detect schema errors and say so plainly.
- Keycloak may require MFA for some accounts later. The password grant then fails, so give a clear error.
- Whether the portal's terms allow third-party clients: worth asking VSI (ambassador channel).
- Kits with several PCSI files or VMSINSTAL kits: report and skip (VSP has the same limit).
- Products whose portal name differs from the PCSI name: keep a small alias table in the kit.
- libcurl: linked statically from vms-curl's build tree (D3); the kit needs nothing of it at run
  time (D23). Building VUPDATE elsewhere needs that tree; a VMSCURL_DEV kit would make it easier.
