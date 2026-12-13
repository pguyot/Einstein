#!/usr/bin/env bash
# Offline-sign, verify, and re-upload Einstein Android release APKs.
#
# Intended for maintainer use with a local Android keystore (.p12 / .jks) and
# Android SDK build-tools (apksigner). No signing secrets are stored in GitHub
# Actions.
#
# Recommended workflow (in-place preview promotion):
#   1. Wait for prerelease.yml to publish the 'preview' pre-release.
#   2. Run: .github/scripts/sign-android-release.sh -k /path/to/einstein.p12 preview
#   3. Push the vYYYY.MM.DD tag so release.yml promotes the signed assets.
#
# Post-promotion fallback:
#   .github/scripts/sign-android-release.sh -k /path/to/einstein.p12 vYYYY.MM.DD
#
# Usage:
#   sign-android-release.sh -k PATH [options] [TAG]
#
# Arguments:
#   TAG                         GitHub release tag to sign (default: preview).
#
# Options:
#   -k, --keystore PATH         Path to Android keystore (.p12 / .jks)
#                               (or set $ANDROID_KEYSTORE).
#   --alias NAME                Key alias in the keystore (default: $ANDROID_KEY_ALIAS;
#                               optional if the keystore contains a single key).
#   -R, --repo OWNER/REPO       GitHub repository (default: pguyot/Einstein).
#   -a, --assets REGEX          Case-insensitive ERE matching Android APK assets
#                               (default: '^Einstein_android_.*\.apk$').
#   -n, --dry-run               Sign and verify locally without uploading to GitHub.
#   -h, --help                  Show this help message and exit.

set -euo pipefail

usage() {
  sed -n '2,31p' "$0" | sed 's/^# \{0,1\}//'
}

die() {
  echo "Error: $*" >&2
  exit 1
}

TAG="preview"
REPO="${GITHUB_REPOSITORY:-pguyot/Einstein}"
KEYSTORE="${ANDROID_KEYSTORE:-}"
KEY_ALIAS="${ANDROID_KEY_ALIAS:-}"
ASSET_REGEX='^Einstein_android_.*\.apk$'
DRY_RUN=0

while [ "$#" -gt 0 ]; do
  case "$1" in
    -k|--keystore)
      KEYSTORE="${2:-}"
      shift 2
      ;;
    --alias)
      KEY_ALIAS="${2:-}"
      shift 2
      ;;
    -R|--repo)
      REPO="${2:-}"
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

[ -n "$KEYSTORE" ] || die "Keystore path is required. Pass -k/--keystore PATH or set ANDROID_KEYSTORE."
[ -f "$KEYSTORE" ] || die "Keystore file not found: $KEYSTORE"

for tool in gh shasum python3; do
  command -v "$tool" >/dev/null 2>&1 || die "Missing required tool: $tool"
done

find_apksigner() {
  if command -v apksigner >/dev/null 2>&1; then
    command -v apksigner
    return 0
  fi

  local sdk_root candidate
  for sdk_root in "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}" "$HOME/Library/Android/sdk" "$HOME/Android/Sdk"; do
    [ -n "$sdk_root" ] && [ -d "$sdk_root/build-tools" ] || continue
    candidate="$(find "$sdk_root/build-tools" -maxdepth 2 -name apksigner -type f 2>/dev/null | sort -V | tail -n 1)"
    if [ -n "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

APKSIGNER="$(find_apksigner || true)"
[ -n "$APKSIGNER" ] || die "apksigner not found. Add Android SDK build-tools to PATH or set ANDROID_HOME."

GH_REPO_ARGS=()
if [ -n "$REPO" ]; then
  GH_REPO_ARGS=(-R "$REPO")
fi

WORK="$(mktemp -d -t einstein-android-sign.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/in" "$WORK/out"

echo "Release:   $TAG${REPO:+ ($REPO)}"
echo "Keystore:  $KEYSTORE"
[ -n "$KEY_ALIAS" ] && echo "Alias:     $KEY_ALIAS"
echo "apksigner: $APKSIGNER"

ALL_ASSETS="$(gh release view "$TAG" "${GH_REPO_ARGS[@]}" --json assets --jq '.assets[].name')"

MATCHED=()
while IFS= read -r name; do
  [ -n "$name" ] && MATCHED+=("$name")
done < <(printf '%s\n' "$ALL_ASSETS" | grep -Ei "$ASSET_REGEX" || true)

[ "${#MATCHED[@]}" -gt 0 ] || die "No release assets matched /$ASSET_REGEX/i on tag '$TAG'."

echo "Matched assets:"
printf '  - %s\n' "${MATCHED[@]}"

SIGN_ARGS=(sign --ks "$KEYSTORE")
if [ -n "$KEY_ALIAS" ]; then
  SIGN_ARGS+=(--ks-key-alias "$KEY_ALIAS")
fi

UPLOAD_FILES=()

for asset in "${MATCHED[@]}"; do
  echo ""
  echo "=== Processing $asset ==="
  gh release download "$TAG" "${GH_REPO_ARGS[@]}" -p "$asset" -D "$WORK/in"

  in_apk="$WORK/in/$asset"
  out_apk="$WORK/out/$asset"

  "$APKSIGNER" "${SIGN_ARGS[@]}" --out "$out_apk" "$in_apk"
  "$APKSIGNER" verify --verbose --print-certs "$out_apk"
  UPLOAD_FILES+=("$out_apk")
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
  echo "Dry run complete. Signed and verified locally."
  echo "Would upload to '$TAG' with --clobber:"
  printf '  - %s\n' "${UPLOAD_FILES[@]}"
  exit 0
fi

echo "=== Uploading signed assets to '$TAG' ==="
gh release upload "$TAG" "${GH_REPO_ARGS[@]}" --clobber "${UPLOAD_FILES[@]}"
echo "Done."
