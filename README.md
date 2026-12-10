<p align="center">
  <img src="docs/images/banner.svg" alt="VUPDATE for OpenVMS: a DECterm window where VUPDATE CHECK lists two OpenVMS patches, one a security fix and one needing a reboot, and an OpenSSH update, then UPGRADE/PATCHES/NOREBOOT is typed, beside a kit-with-an-up-arrow mark" width="100%">
</p>

# VUPDATE for OpenVMS

![OpenVMS](https://img.shields.io/badge/OpenVMS-x86--64%20%7C%20Alpha-blue)
[![License](https://img.shields.io/github/license/issinoho/vms-vupdate)](LICENSE)

A winget-style updater for OpenVMS: it compares the installed PCSI products with the VSI
Service Platform catalogue and lists newer kits, OpenVMS patches and security fixes, then
downloads, verifies and installs the ones you choose with `PRODUCT INSTALL`. For OpenVMS x86-64
and Alpha.

```
$ VUPDATE LOGIN                         ! once per node: your VSI portal account
$ VUPDATE CHECK                         ! what is new (/SECURITY, /ALL, /OUTPUT=file)
$ VUPDATE SHOW OPENSSH                  ! a kit's files, prerequisites and notes
$ VUPDATE UPGRADE/PATCHES/NOREBOOT      ! every patch that needs no reboot
$ VUPDATE UPGRADE OPENSSH               ! one product
$ VUPDATE UPGRADE/ALL/DRY_RUN           ! what it would do, with the PCSI commands
$ VUPDATE EXCLUDE OPENSSH               ! never offer it here (/HOLD: no updates)
$ VUPDATE CHECK/ISSINOHO                ! also the ISSINOHO ports, from GitHub
$ VUPDATE UPGRADE/ISSINOHO              ! install their updates
$ @VUPDATE$ROOT:[COM]VUPDATE_NIGHTLY START   ! a nightly check (never installs)
$ VUPDATE HELP
```

**Status: early test (0.4.4).** On AXPBOX (Alpha V8.4-2L2) it installed all 38 OpenVMS L2 patches
the portal offers, in three runs, with their hidden prerequisites. See [docs/PLAN.md](docs/PLAN.md)
and [kit/readme.vms](kit/readme.vms) for what UPGRADE does and its limits.

Field-tested by [Edwin Thornber](https://www.edwinthornber.com) on x86-64 nodes under KVM and
VMware ESXi (V9.2-3 and E9.2-4). On node2 (E9.2-4, KVM), 8-9 Dec 2026: upgrades 0.1.2 → 0.4.0 →
0.4.2 with the nightly job queued (the job kept its job file, then ran the new procedure and
queued itself again), the sign-in kept throughout, PRODUCT REMOVE with another account's job
queued (both nightly jobs removed, a job of another name left alone), START with ISSINOHO, and
the licence count in the nightly message ([#3](https://github.com/issinoho/vms-vupdate/issues/3);
docs/NOTES.md N37). On 10 Dec 2026: 0.4.2 → 0.4.3 with the job queued, then a real PRODUCT REMOVE
with SYSTEM's and another account's jobs queued, which named both jobs it removed and left a job of
another name alone, and a reinstall with sign-in and START
([#4](https://github.com/issinoho/vms-vupdate/issues/4); N38).

Needs a VSI Service Platform account (sp.vmssoftware.com). VUPDATE is not a VSI product and is
not supported by VSI; the portal's interface is undocumented and may change.

## How it works

- Signs in with your portal account (Keycloak password grant); the password is kept sealed to the
  node (AES-256-GCM, owner-only file). Obfuscation, not secrecy from privileged users.
- Reads `PRODUCT SHOW PRODUCT */FULL`, including applied patches, and the portal catalogue.
- Adds prerequisites from the portal *and* from each kit's release notes (the portal's lists are
  incomplete), skipping those for other OpenVMS versions; orders them; downloads; checks MD5;
  unpacks ZIP and self-extracting kits itself; installs with `/OPTIONS=SIGNED_KIT` and recovery data.
- `UPGRADE/DRY_RUN` prints the `PRODUCT INSTALL` commands without running them; `VUPDATE EXCLUDE`
  keeps products (or, with `/HOLD`, their updates) away from routine runs; installs and exclusion
  changes are appended to a change log, `VUPDATE$ROOT:[DATA]VUPDATE.LOG`.
- Licences, read-only: `CHECK` lists registered licences ending within 30 days and portal licence
  bundles that would extend or add licences; `UPGRADE <bundle>/DOWNLOAD_ONLY` fetches one for
  [VLMF](https://github.com/issinoho/vms-vlmf) to register. LMF and PAK parsing is VLMF's code.
- `/ISSINOHO` (CHECK and UPGRADE) adds the installed products of the ISSINOHO family of OpenVMS
  ports, this one included: their GitHub releases, as [openvms.issinoho.com](https://openvms.issinoho.com)
  lists them. Each kit is checked against its release's `SHA256SUMS` and installed without
  `SIGNED_KIT` (the family's kits carry no VSI signature). No VSI account is needed for these. On a
  system with no ISSINOHO product, or without the qualifier, nothing changes.
  `VUPDATE_NIGHTLY START [time] ISSINOHO` makes the nightly check include them.
- A failed kit is kept and retried once at the end; reboot kits are installed together and listed
  for one reboot. OpenVMS upgrades are reported, never installed.

## Build

```sh
make                      # Linux: unit tests (core, store, kit) and build/vucheck
tools/image.sh <node>     # node: unit tests, image, dev verb (@dev_setup)
tools/kit.sh <node>       # node: clean build and PCSI kit, fetched to out/kits/
```

libcurl comes from [vms-curl](https://github.com/issinoho/vms-curl)'s static library and is linked
into the image, with zlib and zstd; OpenSSL is VSI SSL3. docs/ has the plan, decisions and notes.

## Artwork

`docs/images/banner.svg` and `docs/images/icon.svg` were made for this project in the style of
classic DECwindows and VT terminals, like those of its sibling ports. The terminal output in the
banner is illustrative: its node, catalogue size and versions are made up.

## Licence

MIT (see LICENSE). Includes cJSON 1.7.18 (MIT) in src/third/cjson, vms-vlmf's licence code (MIT) in
src/third/vlmf, and statically libcurl (curl
licence), zlib and zstd (BSD). The kit's CA bundle is the curl project's Mozilla CA bundle (MPL 2.0).
