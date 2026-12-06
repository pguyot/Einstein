#!/usr/bin/env bash
# Extract a release section from ReleaseNotes.md.
#
# Usage:
#   extract-release-notes.sh --upcoming [--stamp vYYYY.MM.DD] [ReleaseNotes.md]
#   extract-release-notes.sh --version YYYY.MM.DD [ReleaseNotes.md]
#
# Options:
#   --upcoming              Extract the '# Binary Release (Upcoming)' section.
#   --version YYYY.MM.DD    Extract the '# Binary Release vYYYY.MM.DD' section
#                           (leading 'v' is optional).
#   --stamp vYYYY.MM.DD     With --upcoming, rewrite the extracted heading to
#                           '# Binary Release vYYYY.MM.DD' (leading 'v' optional).
#   -h, --help              Show this help message and exit.
#
# Arguments:
#   ReleaseNotes.md         Path to the release notes file (default: ReleaseNotes.md).

set -euo pipefail

mode=""
version=""
stamp=""
file="ReleaseNotes.md"

while [ "$#" -gt 0 ]; do
  case "$1" in
    --upcoming)
      mode="upcoming"
      shift
      ;;
    --version)
      mode="version"
      version="${2:-}"
      shift 2
      ;;
    --stamp)
      stamp="${2:-}"
      shift 2
      ;;
    -h|--help)
      awk 'NR>1 { if (/^#/) print; else exit }' "$0"
      exit 0
      ;;
    -*)
      echo "Unknown option: $1" >&2
      exit 2
      ;;
    *)
      file="$1"
      shift
      ;;
  esac
done

if [ -z "$mode" ]; then
  echo "Error: specify --upcoming or --version YYYY.MM.DD" >&2
  exit 2
fi

if [ ! -f "$file" ]; then
  echo "Error: release notes file not found: $file" >&2
  exit 1
fi

if [ "$mode" = "upcoming" ]; then
  target_header="# Binary Release (Upcoming)"
else
  version="${version#v}"
  if ! [[ "$version" =~ ^[0-9]{4}\.[0-9]{2}\.[0-9]{2}$ ]]; then
    echo "Error: invalid version '$version' (expected YYYY.MM.DD)" >&2
    exit 2
  fi
  target_header="# Binary Release v${version}"
fi

section="$(awk -v hdr="$target_header" '
  $0 == hdr { found = 1; in_sec = 1 }
  in_sec {
    if (NR > 1 && $0 ~ /^(# )?Binary Release / && $0 != hdr) {
      in_sec = 0
      next
    }
    lines[++n] = $0
  }
  END {
    if (!found) exit 3
    while (n > 0 && lines[n] ~ /^[[:space:]]*$/) n--
    for (i = 1; i <= n; i++) print lines[i]
  }
' "$file")" || {
  rc=$?
  if [ "$rc" -eq 3 ]; then
    echo "Error: section '$target_header' not found in $file" >&2
  fi
  exit "$rc"
}

if ! printf '%s\n' "$section" | tail -n +2 | grep -Eq '^[[:space:]]*[^[:space:]#]'; then
  echo "Error: section '$target_header' in $file has no release note content" >&2
  exit 4
fi

if [ "$mode" = "upcoming" ] && [ -n "$stamp" ]; then
  stamp="${stamp#v}"
  printf '%s\n' "$section" | awk -v hdr="# Binary Release v${stamp}" '
    NR == 1 { print hdr; next }
    { print }
  '
else
  printf '%s\n' "$section"
fi
