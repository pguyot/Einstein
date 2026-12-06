#!/usr/bin/env bash
# Offline-sign, notarize, staple, and re-upload Einstein macOS release archives.
#
# Intended for maintainer use on macOS with a local Developer ID Application
# certificate in Keychain and either a notarytool keychain profile or an App
# Store Connect API key (.p8). No signing secrets are stored in GitHub Actions.
#
# Recommended workflow (in-place preview promotion):
#   1. Wait for prerelease.yml to publish the 'preview' pre-release.
#   2. Run: .github/scripts/sign-macos-release.sh preview
#   3. Push the vYYYY.MM.DD tag so release.yml promotes the signed assets.
#
# Post-promotion fallback:
#   .github/scripts/sign-macos-release.sh vYYYY.MM.DD
#
# Usage:
#   sign-macos-release.sh [options] [TAG]
#
# Arguments:
#   TAG                         GitHub release tag to sign (default: preview).
#
# Options:
#   -R, --repo OWNER/REPO       GitHub repository (default: pguyot/Einstein).
#   -i, --identity NAME         Developer ID Application signing identity
#                               (default: $MACOS_SIGNING_IDENTITY or first
#                               Developer ID Application in Keychain).
#   -p, --profile NAME          xcrun notarytool keychain profile
#                               (default: $NOTARY_PROFILE or 'notary-profile').
#   --key PATH                  App Store Connect AuthKey_*.p8 path (alternative
#                               to --profile).
#   --key-id ID                 App Store Connect Key ID (used with --key).
#   --issuer ID                 App Store Connect Issuer ID (optional with --key).
#   -a, --assets REGEX          Case-insensitive ERE matching macOS zip assets
#                               (default: '^Einstein_macOS_.*\.zip$').
#   -n, --dry-run               Sign, notarize, staple, and verify locally
#                               without uploading to GitHub.
#   -h, --help                  Show this help message and exit.

set -euo pipefail

usage() {
  sed -n '2,37p' "$0" | sed 's/^# \{0,1\}//'
}

die() {
  echo "Error: $*" >&2
  exit 1
}

TAG="preview"
REPO="${GITHUB_REPOSITORY:-pguyot/Einstein}"
IDENTITY="${MACOS_SIGNING_IDENTITY:-}"
PROFILE="${NOTARY_PROFILE:-}"
NOTARY_KEY=""
NOTARY_KEY_ID=""
NOTARY_ISSUER=""
ASSET_REGEX='^Einstein_macOS_.*\.zip$'
DRY_RUN=0

while [ "$#" -gt 0 ]; do
  case "$1" in
    -R|--repo)
      REPO="${2:-}"
      shift 2
      ;;
    -i|--identity)
      IDENTITY="${2:-}"
      shift 2
      ;;
    -p|--profile)
      PROFILE="${2:-}"
      shift 2
      ;;
    --key)
      NOTARY_KEY="${2:-}"
      shift 2
      ;;
    --key-id)
      NOTARY_KEY_ID="${2:-}"
      shift 2
      ;;
    --issuer)
      NOTARY_ISSUER="${2:-}"
      shift 2
      ;;
    -a|--assets)
      ASSET_REGEX="${2:-}"
      shift 2
      ;;
    -n|--dry-run)
      DRY_RUN=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    -*)
      die "Unknown option: $1"
      ;;
    *)
      TAG="$1"
      shift
      ;;
  esac
done

[ "$(uname -s)" = "Darwin" ] || die "This script must be run on macOS."

for tool in gh codesign xcrun ditto shasum spctl xattr python3 file; do
  command -v "$tool" >/dev/null 2>&1 || die "Missing required tool: $tool"
done

if [ -z "$IDENTITY" ]; then
  IDENTITIES="$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application: [^"]*\)".*/\1/p')"
  ID_COUNT="$(printf '%s\n' "$IDENTITIES" | sed '/^$/d' | wc -l | tr -d ' ')"
  if [ "$ID_COUNT" -eq 0 ]; then
    die "No 'Developer ID Application' identity found in Keychain. Pass --identity explicitly."
  elif [ "$ID_COUNT" -gt 1 ]; then
    echo "Multiple 'Developer ID Application' identities found:" >&2
    printf '  %s\n' "$IDENTITIES" >&2
    die "Pass --identity to select one."
  fi
  IDENTITY="$IDENTITIES"
fi

NOTARY_AUTH=()
if [ -n "$NOTARY_KEY" ]; then
  [ -f "$NOTARY_KEY" ] || die "Notary key file not found: $NOTARY_KEY"
  [ -n "$NOTARY_KEY_ID" ] || die "--key-id is required when using --key."
  NOTARY_AUTH=(--key "$NOTARY_KEY" --key-id "$NOTARY_KEY_ID")
  if [ -n "$NOTARY_ISSUER" ]; then
    NOTARY_AUTH+=(--issuer "$NOTARY_ISSUER")
  fi
else
  PROFILE="${PROFILE:-notary-profile}"
  NOTARY_AUTH=(--keychain-profile "$PROFILE")
fi

GH_REPO_ARGS=()
if [ -n "$REPO" ]; then
  GH_REPO_ARGS=(-R "$REPO")
fi

WORK="$(mktemp -d -t einstein-macos-sign.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/in" "$WORK/stage" "$WORK/out"

echo "Release:  $TAG${REPO:+ ($REPO)}"
echo "Identity: $IDENTITY"
if [ -n "$NOTARY_KEY" ]; then
  echo "Notary:   API key ($NOTARY_KEY_ID)"
else
  echo "Notary:   keychain profile '$PROFILE'"
fi

ALL_ASSETS="$(gh release view "$TAG" "${GH_REPO_ARGS[@]}" --json assets --jq '.assets[].name')"

MATCHED=()
while IFS= read -r name; do
  [ -n "$name" ] && MATCHED+=("$name")
done < <(printf '%s\n' "$ALL_ASSETS" | grep -Ei "$ASSET_REGEX" || true)

[ "${#MATCHED[@]}" -gt 0 ] || die "No release assets matched /$ASSET_REGEX/i on tag '$TAG'."

echo "Matched assets:"
printf '  - %s\n' "${MATCHED[@]}"

sign_app_bundle() {
  local app="$1"

  # Strip extended attributes / resource forks that break codesign.
  xattr -cr "$app"

  # Sign nested Mach-O binaries (dylibs, frameworks, helpers) inside-out first.
  local main_exec=""
  if [ -f "$app/Contents/Info.plist" ]; then
    local exec_name
    exec_name="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$app/Contents/Info.plist" 2>/dev/null || true)"
    if [ -n "$exec_name" ]; then
      main_exec="$app/Contents/MacOS/$exec_name"
    fi
  fi

  while IFS= read -r -d '' bin; do
    [ "$bin" = "$main_exec" ] && continue
    if file -b "$bin" | grep -q 'Mach-O'; then
      codesign --force --options runtime --timestamp --sign "$IDENTITY" "$bin"
    fi
  done < <(find "$app/Contents" -type f -print0)

  # Sign nested .framework / .app / .xpc bundles if any exist.
  while IFS= read -r -d '' nested; do
    codesign --force --options runtime --timestamp --sign "$IDENTITY" "$nested"
  done < <(find "$app/Contents" -depth \( -name '*.framework' -o -name '*.app' -o -name '*.xpc' \) -print0)

  # Sign the outer Einstein.app bundle.
  codesign --force --options runtime --timestamp --sign "$IDENTITY" "$app"
  codesign --verify --deep --strict --verbose=2 "$app"
}

notarize_and_staple() {
  local app="$1"
  local notary_zip="$2"

  rm -f "$notary_zip"
  ditto -c -k --norsrc --keepParent "$app" "$notary_zip"

  local submit_json status notary_status submission_id
  set +e
  submit_json="$(xcrun notarytool submit "$notary_zip" "${NOTARY_AUTH[@]}" --wait --output-format json)"
  status=$?
  set -e

  echo "$submit_json"
  notary_status="$(printf '%s' "$submit_json" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("status",""))' 2>/dev/null || true)"
  submission_id="$(printf '%s' "$submit_json" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("id",""))' 2>/dev/null || true)"

  if [ "$status" -ne 0 ] || [ "$notary_status" != "Accepted" ]; then
    if [ -n "$submission_id" ]; then
      echo "--- Notarization log ($submission_id) ---" >&2
      xcrun notarytool log "$submission_id" "${NOTARY_AUTH[@]}" >&2 || true
    fi
    die "Notarization failed for $app (exit=$status, status=${notary_status:-unknown})."
  fi

  xcrun stapler staple "$app"
  xcrun stapler validate "$app"
  spctl --assess --type execute --verbose=2 "$app"
}

UPLOAD_FILES=()

for asset in "${MATCHED[@]}"; do
  echo ""
  echo "=== Processing $asset ==="
  gh release download "$TAG" "${GH_REPO_ARGS[@]}" -p "$asset" -D "$WORK/in"

  stage_dir="$WORK/stage/$asset"
  mkdir -p "$stage_dir"
  ditto -x -k "$WORK/in/$asset" "$stage_dir"

  app="$(find "$stage_dir" -maxdepth 3 -name '*.app' -type d | head -n 1)"
  [ -n "$app" ] || die "No .app bundle found inside $asset."

  sign_app_bundle "$app"
  notarize_and_staple "$app" "$WORK/notary-$asset"

  out_zip="$WORK/out/$asset"
  ditto -c -k --norsrc --keepParent "$app" "$out_zip"
  UPLOAD_FILES+=("$out_zip")
done

# Update SHA256SUMS.txt if present on the release.
if printf '%s\n' "$ALL_ASSETS" | grep -qx 'SHA256SUMS.txt'; then
  echo ""
  echo "=== Updating SHA256SUMS.txt ==="
  gh release download "$TAG" "${GH_REPO_ARGS[@]}" -p 'SHA256SUMS.txt' -D "$WORK/out"
  sums_file="$WORK/out/SHA256SUMS.txt"

  for f in "${UPLOAD_FILES[@]}"; do
    base="$(basename "$f")"
    new_hash="$(shasum -a 256 "$f" | awk '{print $1}')"
    python3 - "$sums_file" "$base" "$new_hash" <<'PY'
import sys
path, name, digest = sys.argv[1:4]
with open(path, "r", encoding="utf-8") as fh:
    lines = fh.readlines()
replaced = False
out = []
for line in lines:
    parts = line.rstrip("\n").split(None, 1)
    if len(parts) == 2 and parts[1].lstrip("*") == name:
        out.append(f"{digest}  {name}\n")
        replaced = True
    else:
        out.append(line)
if not replaced:
    out.append(f"{digest}  {name}\n")
with open(path, "w", encoding="utf-8") as fh:
    fh.writelines(out)
PY
  done

  cat "$sums_file"
  UPLOAD_FILES+=("$sums_file")
fi

echo ""
if [ "$DRY_RUN" -eq 1 ]; then
  echo "Dry run complete. Signed, notarized, stapled, and verified locally."
  echo "Would upload to '$TAG' with --clobber:"
  printf '  - %s\n' "${UPLOAD_FILES[@]}"
  exit 0
fi

echo "=== Uploading signed assets to '$TAG' ==="
gh release upload "$TAG" "${GH_REPO_ARGS[@]}" --clobber "${UPLOAD_FILES[@]}"
echo "Done."
