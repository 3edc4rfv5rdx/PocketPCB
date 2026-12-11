#!/usr/bin/env bash
#
# Create the GitHub release for the newest tag and upload the build to it.
#
# The build is OUT/<project>-<version>-x86_64.AppImage when there is one. Until
# the AppImage step exists it is the bare program 00-Make.sh leaves in OUT/,
# uploaded as <project>-<version>-x86_64; that one needs Qt 6 on the system.
#
# Beside an AppImage goes latest.json, which the program reads from the newest
# release to offer itself an update (src/core/updatecheck.h): its version,
# file name, size and SHA-256. A bare program gets none: it has nothing to
# replace itself with.
#
# The release notes are the changelog section of that tag, its lines sorted by
# their letter under a heading for each (Errors, Fine-tuning, New, Refactoring,
# Infrastructure), the letters dropped; CHANGELOG.md itself is not changed.
#
set -e
cd "$(dirname "$0")" || exit 1
. ./98-common

NOTES_FILE=$(mktemp "/tmp/${PROJECT}-release-notes.XXXXXX.md")
MANIFEST_DIR=$(mktemp -d "/tmp/${PROJECT}-manifest.XXXXXX")
trap 'rm -f "$NOTES_FILE" "${NOTES_FILE}.tmp"; rm -rf "$MANIFEST_DIR"' EXIT

DRY_RUN=false
# ------------------------------------------------------------
# Dry-run mode: show what would happen without touching GitHub
# ------------------------------------------------------------
#DRY_RUN=true

# ------------------------------------------------------------
# Upload protection
# ------------------------------------------------------------
UPLOAD_TIMEOUT=180     # seconds per attempt
UPLOAD_RETRY=2         # number of attempts

echo "=== Detecting latest tag ==="
mapfile -t TAGS < <(git tag --list 'v*' | sort -V)
(( ${#TAGS[@]} > 0 )) || die "No tags found. Run ./20-MakeTag.sh first."

TAG="${TAGS[-1]}"
PREV_TAG=""
(( ${#TAGS[@]} > 1 )) && PREV_TAG="${TAGS[-2]}"

echo "Tag: $TAG"
echo "Prev: ${PREV_TAG:-(none)}"

# ------------------------------------------------------------
# Parse tag: v0.4.190  ->  VERSION=0.4.190
# Matched whole rather than trusted: a tag from either older spelling — the
# +build one or the <date>-<build> one — stops here instead of parsing into
# artifact names that were never built.
# ------------------------------------------------------------
CLEAN_TAG="${TAG#v}"
if [[ "$CLEAN_TAG" =~ ^([0-9]+\.[0-9]+\.[0-9]+)$ ]]; then
    VERSION="${BASH_REMATCH[1]}"
else
    die "Failed to parse tag: $TAG (expected v<major>.<minor>.<build>)"
fi

echo "Version: $VERSION"

# ------------------------------------------------------------
# Release notes out of CHANGELOG.md
# Everything under the section of this tag, stopping at the previous tag's
# section — or, when there is no previous tag, at the next heading.
# ------------------------------------------------------------
echo "=== Building release notes from $CHANGELOG_FILE ==="

grep -qE "^## ${TAG}( |$)" "$CHANGELOG_FILE" || die "$CHANGELOG_FILE has no section for $TAG."

awk -v cur="## ${TAG}" -v stop="${PREV_TAG:+## ${PREV_TAG}}" '
    $0 == cur || index($0, cur " ") == 1 { capture=1; next }
    capture && stop != "" && ($0 == stop || index($0, stop " ") == 1) { exit }
    capture && stop == "" && /^## / { exit }
    capture { print }
' "$CHANGELOG_FILE" > "$NOTES_FILE"

[ -s "$NOTES_FILE" ] || die "No notes found between $TAG and ${PREV_TAG:-end of file}."

# Sorted by type, in the order below, each under its heading and in the order
# of the file within it (newest on top); "- E: text" goes out as "- text". An
# indented line goes with the entry above it. A letter not in the list, or a
# line that is no entry, goes last under Other as it is.
awk '
    BEGIN {
        split("E F N R I", order, " ")
        name["E"] = "Errors"; name["F"] = "Fine-tuning"; name["N"] = "New"
        name["R"] = "Refactoring"; name["I"] = "Infrastructure"
    }
    /^- [A-Z]: / {
        type = substr($0, 3, 1)
        if (type in name) { notes[type] = notes[type] "- " substr($0, 6) "\n" }
        else { type = "?"; notes[type] = notes[type] $0 "\n" }
        next
    }
    /^[ \t]/ && type != "" { notes[type] = notes[type] $0 "\n"; next }
    NF { type = "?"; notes[type] = notes[type] $0 "\n" }
    END {
        first = 1
        for (i = 1; i <= 5; i++) {
            t = order[i]
            if (!(t in notes)) continue
            if (!first) print ""
            printf "### %s\n\n%s", name[t], notes[t]
            first = 0
        }
        if ("?" in notes) {
            if (!first) print ""
            printf "### Other\n\n%s", notes["?"]
        }
    }
' "$NOTES_FILE" > "${NOTES_FILE}.tmp"
mv "${NOTES_FILE}.tmp" "$NOTES_FILE"
[ -s "$NOTES_FILE" ] || die "No notes found between $TAG and ${PREV_TAG:-end of file}."

echo "Generated notes:"
echo "--------------------------------------------------"
cat "$NOTES_FILE"
echo "--------------------------------------------------"

# ------------------------------------------------------------
# The build of this tag
# ------------------------------------------------------------
echo "=== Checking the build ==="

APPIMAGE="$OUT_DIR/${PROJECT}-${VERSION}-x86_64.AppImage"
BINARY="$OUT_DIR/$PROJECT"
FILES=()
if [[ -f "$APPIMAGE" ]]; then
    FILES+=("$APPIMAGE#$(basename "$APPIMAGE")")
    # The manifest of the update, read out of the file itself.
    MANIFEST="$MANIFEST_DIR/latest.json"
    printf '{"app": "%s", "version": "%s", "url": "%s", "size": %s, "sha256": "%s"}\n' \
        "$PROJECT" "$VERSION" "$(basename "$APPIMAGE")" "$(stat -c%s "$APPIMAGE")" \
        "$(sha256sum "$APPIMAGE" | cut -d' ' -f1)" > "$MANIFEST"
    FILES+=("$MANIFEST#latest.json")
elif [[ -f "$BINARY" ]]; then
    # OUT/ keeps the last tested build, which need not be the tagged one. The
    # version is compiled into the program as a string of its own, so it is
    # looked for there whole: a substring test would take 0.1.130 for 0.1.13.
    # Not a pipe: grep -q stops at the first match, strings then dies of a
    # broken pipe, and under pipefail (98-common) the found version reads as
    # not found.
    grep -qxF "$VERSION" <(strings "$BINARY") ||
        die "$BINARY is not build $VERSION. Build $TAG with ./00-Make.sh first."
    echo "No AppImage for $TAG; uploading the bare program, which needs Qt 6."
    FILES+=("$BINARY#${PROJECT}-${VERSION}-x86_64")
else
    die "Nothing to upload for $TAG: neither $APPIMAGE nor $BINARY."
fi
echo "OK: ${FILES[0]%%#*}"

# ------------------------------------------------------------
# Create release if not exists
# ------------------------------------------------------------
echo "=== Checking if GitHub Release exists ==="

if $DRY_RUN; then
    echo "[DRY RUN] Would create release: $TAG"
    echo "[DRY RUN] Title: Release $TAG"
    echo "[DRY RUN] Notes file: $NOTES_FILE"
elif gh release view "$TAG" >/dev/null 2>&1; then
    # The Windows build (.github/workflows/windows.yml) may have made it
    # first, without these notes.
    echo "Release already exists; setting its title and notes."
    gh release edit "$TAG" --title "Release $TAG" --notes-file "$NOTES_FILE"
else
    echo "Creating GitHub Release..."
    gh release create "$TAG" --title "Release $TAG" --notes-file "$NOTES_FILE"
fi

# ------------------------------------------------------------
# Upload helper with retry + timeout + cleanup
# ------------------------------------------------------------
upload_asset() { # upload_asset <tag> <src> <dst>
    local tag="$1" src="$2" dst="$3" i

    echo "--------------------------------------------------"
    echo "Uploading: $(basename "$src") -> $dst"

    if $DRY_RUN; then
        echo "[DRY RUN] Would upload: $(basename "$src") -> $dst"
        return 0
    fi

    for ((i = 1; i <= UPLOAD_RETRY; i++)); do
        echo "Attempt $i/$UPLOAD_RETRY..."

        # Remove a broken asset from a previous attempt (ignore errors).
        gh release delete-asset "$tag" "$dst" -y 2>/dev/null || true

        if timeout "$UPLOAD_TIMEOUT" gh release upload "$tag" "${src}#${dst}" --clobber; then
            echo "Upload OK: $dst"
            return 0
        fi

        echo "Upload failed or timed out, retrying in 5s..."
        sleep 5
    done

    echo "ERROR: Upload failed after $UPLOAD_RETRY attempts: $dst"
    return 1
}

echo "=== Uploading files to Release ==="
for pair in "${FILES[@]}"; do
    upload_asset "$TAG" "${pair%%#*}" "${pair##*#}"
done

echo "=== Release upload completed successfully ==="

# The temp notes file is removed by the EXIT trap.
pause
