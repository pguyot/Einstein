# Einstein Release Process

Einstein uses a rolling **preview → promote** release model backed by a single
changelog file (`ReleaseNotes.md`). Binaries are built once during the preview
workflow and promoted as-is to a full release so that the exact tested artifacts
are shipped.

## Overview

1. **Ongoing development (`master`):**
   - Add user-facing and developer-facing changes under the `Binary Release
     (Upcoming)` section at the top of `ReleaseNotes.md`.
2. **Preview pre-releases (`.github/workflows/prerelease.yml`):**
   - Runs regularly on a daily schedule (or manually via `workflow_dispatch`)
     and builds all platforms using `VERSION="$(date -u +%Y.%m.%d)"` passed via
     `-DEINSTEIN_VERSION=$VERSION`.
   - Publishes all platform archives and `SHA256SUMS.txt` under the rolling
     `preview` pre-release tag titled `Einstein Preview (YYYY.MM.DD)`.
   - Automatically stamps a temporary copy of `Binary Release (Upcoming)` from
     `ReleaseNotes.md` with `Binary Release vYYYY.MM.DD` as the preview release
     body (falling back to a short banner if no upcoming notes exist yet),
     followed by GitHub's `--generate-notes`.
3. **Promoting a preview to a full release (`.github/workflows/release.yml`):**
   - Triggered automatically when a `vYYYY.MM.DD` tag is pushed.
   - Shares the `preview-prerelease` concurrency group with `prerelease.yml` so
     preview publication and promotion never overlap.
   - Validates the repo state and the `preview` release, then promotes the
     `preview` release **in place** (by its pinned numeric release ID) to
     `vYYYY.MM.DD` with the matching section extracted from `ReleaseNotes.md`,
     and removes the now-unused `preview` git tag until the next preview run.

## How to Promote a Preview Release

Suppose the current `preview` release on GitHub is `Einstein Preview
(2026.12.06)` and you are ready to promote it:

1. **Make a release-prep commit on `master`:**
   - Update `EINSTEIN_VERSION` in `CMakeLists.txt` to match the preview's
     version (`2026.12.06`):
     ```cmake
     set( EINSTEIN_VERSION "2026.12.06" CACHE STRING "Einstein version (YYYY.MM.DD)" )
     ```
   - In `ReleaseNotes.md`, rename the top header from `# Binary Release
     (Upcoming)` to `# Binary Release v2026.12.06`. You may optionally add a
     fresh `# Binary Release (Upcoming)` section above it in a later commit when
     new work starts.
   - Do **not** include code changes after the `preview` commit—otherwise the
     promotion workflow will fail and ask for a new preview build first. The
     idea is that code being released is first going through a pre-release step.
2. **Offline-sign `preview` assets (recommended before tagging):**
   - See [Offline Signing (macOS & Android)](#offline-signing-macos--android)
     below to sign the macOS `.zip` archives and Android `.apk` on `preview`
     before promotion.
3. **Dry-run (recommended):**
   - Locally:
     ```bash
     .github/scripts/promote-release.sh --tag v2026.12.06 --dry-run
     ```
   - Or in GitHub Actions: run **Promote Preview to Release** (`release.yml`)
     via **Run workflow** with `tag: v2026.12.06` (manual `workflow_dispatch`
     runs are always dry-run only).
4. **Tag and push:**
   ```bash
   git tag v2026.12.06
   git push origin master v2026.12.06
   ```
Pushing the `v2026.12.06` tag triggers `.github/workflows/release.yml`, which
validates everything and publishes the full GitHub Release.

## Offline Signing (macOS & Android)

No signing certificates or keystores are stored in GitHub Actions. Instead,
maintainers sign the `preview` release assets locally and re-upload them (along
with an updated `SHA256SUMS.txt`) before pushing the `vYYYY.MM.DD` tag so
`release.yml` promotes the signed artifacts in place.

- **macOS (`.github/scripts/sign-macos-release.sh`):**
  - Requires macOS with a `Developer ID Application` certificate in Keychain and
    either a `notarytool` keychain profile (`--profile`) or App Store Connect
    API key (`--key` / `--key-id`).
  - Downloads `Einstein_macOS_*.zip`, signs nested binaries and `.app` bundles
    with hardened runtime, notarizes, staples, updates `SHA256SUMS.txt`, and
    re-uploads with `gh release upload --clobber`:
    ```bash
    .github/scripts/sign-macos-release.sh preview
    ```
- **Android (`.github/scripts/sign-android-release.sh`):**
  - Requires Android SDK `build-tools` (`apksigner`) and a local `.p12`/`.jks`
    release keystore. (`android.yml` builds `assembleRelease` for preview/release
    builds, and `apksigner` re-signs it with the persistent release key so users
    can upgrade in place across releases.)
  - Prompts interactively for the keystore password, verifies the signature,
    updates `SHA256SUMS.txt`, and re-uploads with `gh release upload --clobber`:
    ```bash
    .github/scripts/sign-android-release.sh -k /path/to/einstein.p12 preview
    ```
  - Pass `-n` / `--dry-run` to either script to sign and verify locally without
    uploading, or pass `vYYYY.MM.DD` instead of `preview` to sign an already
    promoted release.

## Automated Validation Checks

`.github/scripts/promote-release.sh` (invoked by `release.yml`) enforces all of
the following before creating a release:

1. **Tag format:** Tag must match `vYYYY.MM.DD`.
2. **`CMakeLists.txt` version match:** `EINSTEIN_VERSION` in `CMakeLists.txt`
   must equal `YYYY.MM.DD`.
3. **`ReleaseNotes.md` entry:** A non-empty `# Binary Release vYYYY.MM.DD`
   section must exist in `ReleaseNotes.md`.
4. **No duplicate release & tag alignment:** A GitHub Release for `vYYYY.MM.DD`
   must not already exist, and if the `vYYYY.MM.DD` git tag exists on GitHub it
   must point to the target commit.
5. **`preview` baseline & assets:** The `preview` release must exist (fetched
   once and pinned by numeric release ID), its title `Einstein Preview
   (YYYY.MM.DD)` must match the tag's `YYYY.MM.DD`, and it must have assets
   including `SHA256SUMS.txt`.
6. **Strict post-preview diff guard:** The `preview` tag's commit must be an
   ancestor of the tagged commit, and `git diff --name-only <preview-sha>
   <target-sha>` may only touch:
   - `CMakeLists.txt` (**only** the `set( EINSTEIN_VERSION "..." ... )` line)
   - `ReleaseNotes.md`
   - `Documentation/*`
   If any other file—or any other line in `CMakeLists.txt`—changed after the
   preview was built, the workflow fails so you never ship binaries that are
   missing post-preview code or build changes.

## `ReleaseNotes.md` Format

`.github/scripts/extract-release-notes.sh` expects new release sections to use
ATX (`#`) headings, for example:

```markdown
# Binary Release (Upcoming)

## User Release Notes
 - ...

## Developer Release Notes
 - ...
```

When promoting, rename the top heading to:

```markdown
# Binary Release vYYYY.MM.DD
```

At least one non-heading content line (prose, bullet, etc.) is required for a
section to be considered non-empty.
