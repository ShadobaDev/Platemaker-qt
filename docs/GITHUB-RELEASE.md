# Cutting a GUI release through GitHub Actions

How to release the **Platemaker GUI** via the CI [`Release`](../.github/workflows/release.yml) workflow,
instead of creating a Release from the GitHub form.

**The model:** the workflow triggers on a **pushed tag** (`*.*.*`, a bare version like `1.4.0`). You push
the tag from git, and three jobs run:

- **`installer`** (Windows) builds `Platemaker-<version>-Setup.exe` and the portable ZIP;
- **`linux`** (Ubuntu 24.04) builds, tests and packages the `.deb`, the AppImage and the `.tar.gz`, and checks the
  first two as a user has them;
- **`publish`**, on a tag and only when both have succeeded, **creates the GitHub Release with this version's
  changelog section as its notes, uploads the files, and scans the installer on VirusTotal**.

Each file gets a **build-provenance attestation**, and each package its `SHA256SUMS.txt`. Do **not** touch the
GitHub Release form; pushing the tag is the whole trigger.

A manual **"Run workflow"** (`workflow_dispatch`) builds + attests but **does not** publish a Release (the
`publish` job runs for `refs/tags/*` alone), so it's a safe dry run — and it still uploads the files as run
artifacts you can download.

---

## 0. Pre-flight

- **Version:** [`CMakeLists.txt`](../CMakeLists.txt) `project(Platemaker VERSION x.y.z …)` **matches the
  tag** you're about to push (the installer filename comes from it).
- **Lib dependency (the GUI-specific gotcha):** the pinned `LIBPLATEMAKER_VERSION` in `CMakeLists.txt`
  must have a **published lib Release** exposing `platemaker-dev-<that version>-windows-msvc-release.zip` and
  `platemaker-dev-<that version>-linux-x86_64-release.tar.gz`
  on [PlateMaker/releases](https://github.com/ShadobaDev/PlateMaker/releases) — CMake downloads it at
  configure time, so a missing/mismatched asset makes the build **404**. Release the lib **first**.
  *(1.4.2 pins lib 0.5.0 — release the lib first; the GUI's `run()` call needs 0.5.0's API.)*
- **Changelog:** `docs/CHANGELOG.md` has a `## [x.y.z] — dd.mm.yyyy` section for this version, dated: it becomes
  the release notes, from that heading to the next `## [` one. Preview them with
  `python scripts/release_notes.py x.y.z`, which prints what the Release will say, the wrapped lines joined.
  A tag with no section fails the job before the build, and nothing is published.
- Everything committed and pushed to `main`.
- One-time: the **`VT_API_KEY`** repo secret is set on **this** repo (separate from the lib), or the
  VirusTotal step self-skips.

## 1. Dry run — validate the build without releasing (recommended)

1. GitHub → **Actions** → **Release** → **Run workflow** → branch `main` → **Run workflow**.
2. Wait for the **`installer`** and **`linux`** jobs to go green. **`publish`** is skipped — it's not a tag. That's
   expected.
3. Optional: download the run's **`installer`** and **`linux`** artifacts and check that they run / install.
4. Red? Fix, `git push`, re-run. No tags to clean up (none pushed yet).

Why bother if a failed tag build won't release anyway: a dry run avoids leaving a **tag pointing at a
broken commit** that you'd then have to delete and re-push. (Especially useful here, where the Qt install
and the lib download are the usual failure points — see Troubleshooting.)

## 2. Publish — push the tag

Once the dry run is green (or you're confident):

```bash
git checkout main
git pull
git tag 1.4.0                 # bare version, no "v" — matches *.*.*
git push origin 1.4.0
```

This runs all three jobs: the Windows and the Linux files are built and attested → **Release `1.4.0` is created**
with the changelog's `[1.4.0]` section as its notes and the files below → VirusTotal scans the installer and
appends the report link to the release body.

## 3. Verify

- **Actions** → the run is green.
- **Releases** → `1.4.0` exists with:
  - `Platemaker-1.4.0-Setup.exe`
  - `Platemaker-1.4.0-portable.zip`
  - `platemaker_1.4.0_amd64.deb`, `Platemaker-1.4.0-x86_64.AppImage`, `Platemaker-1.4.0-linux-x86_64.tar.gz`
  - `Platemaker-1.4.0-SHA256SUMS.txt`, `…-portable-SHA256SUMS.txt`, `…-linux-SHA256SUMS.txt`
  - the body: the changelog section, then the VirusTotal link.
- Provenance check: `gh attestation verify Platemaker-1.4.0-Setup.exe --repo ShadobaDev/Platemaker-qt`.
- Optional: add a one-line provenance/verify pointer to the body (see the README's *Installing & verifying
  your download*), a nice touch for non-technical users.

## 4. Post-release housekeeping

- Update the README's **Latest verified build** block (`README.md`) with this release's filename, its
  **SHA-256** (from `SHA256SUMS.txt`), and the VirusTotal link — those are per-release facts.
- **If the VirusTotal scan shows a Microsoft `Wacatac.*!ml` verdict**, file a Defender false-positive
  report for this release's hashes — the installer (and the bare `Platemaker.exe` if it also flags).
  Per-hash and temporary, so it must be redone every release. Procedure + paste-ready justification:
  [`WDSI-FP-SUBMISSION.md`](WDSI-FP-SUBMISSION.md).
- (Optional) list it on itch.io / announce it.

## Rollback — if you pushed a tag on a bad build

```bash
git tag -d 1.4.0                      # delete locally
git push origin :refs/tags/1.4.0      # delete on the remote
# fix, commit, push, then re-tag and push again
```

If a Release was already created for that tag, delete it on the Releases page too before re-pushing.

## Troubleshooting

- **`ArchiveChecksumError` while installing Qt** — a mirror handed out a broken file. Re-run the failed job.

- **Jobs hang on "waiting for a runner to come online" for many minutes** — almost always a GitHub-side
  runner-queue delay or an Actions incident, not the workflow. Check
  [githubstatus.com](https://www.githubstatus.com/); if Actions is degraded, **wait** (retrying doesn't
  summon runners) and hold off on the real tag until it's green. Public repos have free, unlimited Actions
  minutes, so it's not a quota issue.
- **Configure fails downloading the lib (`platemaker-dev-…zip` 404 / FATAL_ERROR)** — the pinned
  `LIBPLATEMAKER_VERSION` has no matching **published** lib Release asset. Publish the lib release first,
  or fix the pin (see Pre-flight).
- **Qt install fails / `aqt` errors** — the workflow drives **aqtinstall from git master** because the
  repo layout of Qt 6.11 and later isn't handled by aqt's latest release (issue #1007); if it breaks, check
  that and the Qt MinGW tool id (`tools_mingw1510` for Qt 6.12 — `aqt list-tool windows desktop
  tools_mingw`). Revert to `install-qt-action` once a fixed aqt (> 3.3.0) ships.
- **Config-package guard FATAL_ERRORs on the lib** — an ABI mismatch between the Qt-MinGW toolchain and
  the downloaded lib archive (both should be MinGW/GCC; this is what works locally). Confirm the lib asset
  is the **MinGW** dev zip.
