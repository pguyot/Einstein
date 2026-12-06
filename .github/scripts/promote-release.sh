#!/usr/bin/env bash
# Validate a release tag against CMakeLists.txt, ReleaseNotes.md, and the
# current 'preview' pre-release, then promote the preview release in place to a
# full GitHub Release (or print a dry-run summary).
#
# Usage:
#   promote-release.sh --tag vYYYY.MM.DD [--repo owner/repo] [--target-sha SHA] [--dry-run]
#
# Options:
#   --tag vYYYY.MM.DD       Release tag to validate and publish (required).
#   --repo owner/repo       GitHub repository (default: $GITHUB_REPOSITORY or
#                           current gh repo).
#   --target-sha SHA        Commit SHA being tagged/promoted (default: HEAD).
#   --dry-run               Run all validation checks and print the extracted
#                           notes and asset list without modifying GitHub.
#   -h, --help              Show this help message and exit.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TAG=""
REPO="${GITHUB_REPOSITORY:-}"
TARGET_SHA=""
DRY_RUN=false

while [ "$#" -gt 0 ]; do
  case "$1" in
    --tag)
      TAG="${2:-}"
      shift 2
      ;;
    --repo)
      REPO="${2:-}"
      shift 2
      ;;
    --target-sha)
      TARGET_SHA="${2:-}"
      shift 2
      ;;
    --dry-run)
      DRY_RUN=true
      shift
      ;;
    -h|--help)
      awk 'NR>1 { if (/^#/) print; else exit }' "$0"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 2
      ;;
  esac
done

if [ -z "$TAG" ]; then
  echo "Error: --tag vYYYY.MM.DD is required" >&2
  exit 2
fi

if ! [[ "$TAG" =~ ^v[0-9]{4}\.[0-9]{2}\.[0-9]{2}$ ]]; then
  echo "Error: tag '$TAG' must match vYYYY.MM.DD" >&2
  exit 1
fi
VERSION="${TAG#v}"

if [ -z "$REPO" ]; then
  REPO="$(gh repo view --json nameWithOwner -q .nameWithOwner)"
fi

if [ -z "$TARGET_SHA" ]; then
  TARGET_SHA="$(git rev-parse HEAD)"
fi

resolve_tag_sha() {
  local ref_json obj_type obj_sha
  if ! ref_json="$(gh api "repos/$REPO/git/ref/tags/$1" 2>/dev/null)"; then
    return 1
  fi
  obj_type="$(printf '%s\n' "$ref_json" | jq -r '.object.type')"
  obj_sha="$(printf '%s\n' "$ref_json" | jq -r '.object.sha')"
  if [ "$obj_type" = "tag" ]; then
    gh api "repos/$REPO/git/tags/$obj_sha" --jq '.object.sha'
  else
    printf '%s\n' "$obj_sha"
  fi
}

echo "=== Einstein Release Promotion ==="
echo "Tag:        $TAG (version $VERSION)"
echo "Repository: $REPO"
echo "Target SHA: $TARGET_SHA"
echo "Dry run:    $DRY_RUN"
echo

# 1. Verify CMakeLists.txt EINSTEIN_VERSION matches tag
CMAKE_VERSION="$(sed -n 's/.*set([[:space:]]*EINSTEIN_VERSION[[:space:]]*"\([^"]*\)".*/\1/p' CMakeLists.txt | head -n 1)"
if [ -z "$CMAKE_VERSION" ]; then
  echo "Error: could not read EINSTEIN_VERSION from CMakeLists.txt" >&2
  exit 1
fi
if [ "$CMAKE_VERSION" != "$VERSION" ]; then
  echo "Error: CMakeLists.txt EINSTEIN_VERSION is '$CMAKE_VERSION', expected '$VERSION'" >&2
  exit 1
fi
echo "[OK] CMakeLists.txt EINSTEIN_VERSION matches $VERSION"

# 2. Extract and validate ReleaseNotes.md section
WORKDIR="$(mktemp -d)"
trap 'rm -rf "$WORKDIR"' EXIT
NOTES_FILE="$WORKDIR/release-notes.md"

"$SCRIPT_DIR/extract-release-notes.sh" --version "$VERSION" ReleaseNotes.md > "$NOTES_FILE"
echo "[OK] Extracted '# Binary Release v$VERSION' from ReleaseNotes.md"

# 3. Ensure target release does not already exist, and if tag exists on GitHub it matches TARGET_SHA
if gh release view "$TAG" -R "$REPO" >/dev/null 2>&1; then
  echo "Error: GitHub release '$TAG' already exists in $REPO" >&2
  exit 1
fi
if EXISTING_TAG_SHA="$(resolve_tag_sha "$TAG")"; then
  if [ "$EXISTING_TAG_SHA" != "$TARGET_SHA" ]; then
    echo "Error: git tag '$TAG' already exists at $EXISTING_TAG_SHA, expected $TARGET_SHA" >&2
    exit 1
  fi
elif [ "$DRY_RUN" = "false" ]; then
  echo "Error: git tag '$TAG' does not exist on $REPO; push the tag first" >&2
  exit 1
fi
echo "[OK] Release '$TAG' does not exist yet"

# 4. Fetch preview release metadata once (pinned by numeric release ID)
PREVIEW_JSON="$(gh api "repos/$REPO/releases/tags/preview")" || {
  echo "Error: could not find 'preview' release in $REPO" >&2
  exit 1
}
RELEASE_ID="$(printf '%s\n' "$PREVIEW_JSON" | jq -r '.id')"
PREVIEW_TITLE="$(printf '%s\n' "$PREVIEW_JSON" | jq -r '.name')"
ASSET_NAMES="$(printf '%s\n' "$PREVIEW_JSON" | jq -r '.assets[].name')"

if [[ "$PREVIEW_TITLE" =~ \(([0-9]{4}\.[0-9]{2}\.[0-9]{2})\) ]]; then
  PREVIEW_VERSION="${BASH_REMATCH[1]}"
else
  echo "Error: could not parse YYYY.MM.DD version from preview release title: '$PREVIEW_TITLE'" >&2
  exit 1
fi
if [ "$PREVIEW_VERSION" != "$VERSION" ]; then
  echo "Error: preview release version is '$PREVIEW_VERSION' ('$PREVIEW_TITLE'), expected '$VERSION'" >&2
  exit 1
fi
if [ -z "$ASSET_NAMES" ]; then
  echo "Error: preview release #$RELEASE_ID has no attached assets" >&2
  exit 1
fi
if ! printf '%s\n' "$ASSET_NAMES" | grep -qx 'SHA256SUMS.txt'; then
  echo "Error: SHA256SUMS.txt missing from preview release #$RELEASE_ID assets" >&2
  exit 1
fi
echo "[OK] Preview release #$RELEASE_ID version matches $VERSION ('$PREVIEW_TITLE')"

# 5. Verify no code/build changes landed between preview tag and target commit
PREVIEW_SHA="$(resolve_tag_sha preview)" || {
  echo "Error: could not resolve git tag 'preview' in $REPO" >&2
  exit 1
}

if ! git cat-file -e "${PREVIEW_SHA}^{commit}" 2>/dev/null; then
  git fetch --no-tags origin "$PREVIEW_SHA"
fi

if ! git merge-base --is-ancestor "$PREVIEW_SHA" "$TARGET_SHA"; then
  echo "Error: preview commit $PREVIEW_SHA is not an ancestor of target commit $TARGET_SHA" >&2
  exit 1
fi

CHANGED_FILES="$(git diff --name-only "$PREVIEW_SHA" "$TARGET_SHA")"
DISALLOWED=""
while IFS= read -r path; do
  [ -z "$path" ] && continue
  case "$path" in
    ReleaseNotes.md|Documentation/*)
      ;;
    CMakeLists.txt)
      BAD_CMAKE_LINES="$(git diff -U0 "$PREVIEW_SHA" "$TARGET_SHA" -- CMakeLists.txt \
        | grep -E '^[+-]' \
        | grep -Ev '^(\+\+\+|---)' \
        | grep -Ev '^[+-][[:space:]]*set\([[:space:]]*EINSTEIN_VERSION[[:space:]]*"[^"]*"' || true)"
      if [ -n "$BAD_CMAKE_LINES" ]; then
        echo "Error: CMakeLists.txt has changes outside EINSTEIN_VERSION between preview ($PREVIEW_SHA) and target ($TARGET_SHA):" >&2
        printf '%s\n' "$BAD_CMAKE_LINES" | sed 's/^/  /' >&2
        echo "Trigger a new preview build before promoting." >&2
        exit 1
      fi
      ;;
    *)
      DISALLOWED="${DISALLOWED}${path}"$'\n'
      ;;
  esac
done <<< "$CHANGED_FILES"

if [ -n "$DISALLOWED" ]; then
  echo "Error: non-release files changed between preview ($PREVIEW_SHA) and target ($TARGET_SHA):" >&2
  printf '%s' "$DISALLOWED" | sed 's/^/  - /' >&2
  echo "Trigger a new preview build before promoting." >&2
  exit 1
fi
echo "[OK] Diff between preview ($PREVIEW_SHA) and target ($TARGET_SHA) contains only allowed release/doc changes"

if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
  {
    echo "## Release Promotion ($TAG)"
    echo "- **Dry run:** $DRY_RUN"
    echo "- **Preview release ID:** $RELEASE_ID"
    echo "- **Preview commit:** \`$PREVIEW_SHA\`"
    echo "- **Target commit:** \`$TARGET_SHA\`"
    echo "- **Assets:**"
    while IFS= read -r asset; do
      [ -n "$asset" ] && echo "  - \`$asset\`"
    done <<< "$ASSET_NAMES"
    echo
    echo "### Extracted Release Notes"
    echo '```markdown'
    cat "$NOTES_FILE"
    echo '```'
  } >> "$GITHUB_STEP_SUMMARY"
fi

if [ "$DRY_RUN" = "true" ]; then
  echo
  echo "=== Dry run complete (no release modified) ==="
  echo "Preview release #$RELEASE_ID assets:"
  printf '%s\n' "$ASSET_NAMES" | sed 's/^/  - /'
  echo
  echo "Extracted release notes:"
  echo "----------------------------------------"
  cat "$NOTES_FILE"
  echo "----------------------------------------"
  exit 0
fi

# 6. Promote the pinned preview release in place to the full release
gh api -X PATCH "repos/$REPO/releases/$RELEASE_ID" \
  -f tag_name="$TAG" \
  -f name="Einstein $TAG" \
  -F body=@"$NOTES_FILE" \
  -F prerelease=false \
  -f make_latest=true >/dev/null

# 7. Remove the now-unused rolling 'preview' git tag
gh api -X DELETE "repos/$REPO/git/refs/tags/preview" >/dev/null 2>&1 || true

echo "[OK] Promoted preview release #$RELEASE_ID in place to GitHub Release $TAG"
