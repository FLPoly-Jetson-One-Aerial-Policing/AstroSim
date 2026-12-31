#!/usr/bin/env bash
# Fetches a pinned Godot release for Linux x86_64. It is the only place that says where Godot
# comes from and what it must hash to, so every job that needs Godot runs the same verified files.
#
#   tools/ci/godot.sh <version> <dest-dir>              the editor, as <dest-dir>/godot
#   tools/ci/godot.sh <version> <dest-dir> --templates  only the export templates
#
# The versions are 4.5 (editor only) and 4.7.2 (editor and export templates).
#
# --templates unpacks version.txt and the Linux and Windows x86_64 templates straight into
# <dest-dir>, which for Godot to find them is
# ~/.local/share/godot/export_templates/<version>.stable. It does not fetch the editor.
#
# Reads this environment variable:
#
#   ASTROSIM_GODOT_DOWNLOADS  optional; a directory of release archives already downloaded. An
#                             archive found there is used instead of downloading it. It is still
#                             verified, and it is never deleted.
#
# Nothing is unpacked until the SHA-512 matches. The values are those in the release's
# SHA512-SUMS.txt.
set -euo pipefail

die() {
    echo "godot.sh: $*" >&2
    exit 1
}

usage="usage: godot.sh <version> <dest-dir> [--templates]"
[ "$#" -ge 2 ] && [ "$#" -le 3 ] || die "$usage"
version="$1" dest="$2" option="${3:-}"
[ -n "$dest" ] || die "$usage"
case "$option" in
    "" | --templates) ;;
    *) die "unknown option '$option'; $usage" ;;
esac

editor_sha512="" templates_sha512=""
case "$version" in
    4.5)
        editor_sha512=b5bd5d8a4dd3f44de1d123361beabaafa4825dd05b5e20fd2bfa540f32594f81d82e7c4e86fae420f4faee77d9def573b570f8b156e9c84a4dc2d5123d09e852
        ;;
    4.7.2)
        editor_sha512=9aa00f7a605200940bce3027a567b782f49bd8e940dd06ae9e987bd65aee1b1467edd56ed84fcdcbdd44354bf613bdbb4e5d2913e925850368e150c59ed54c65
        templates_sha512=ca4d71c4d7b81dfc15d1a98baa07534aa95b03fdda78a0075b06672e1648d2e5f40980c9adc28d23e1b92e732ee7bf3461997aa804af74ec2fcd7a93ccb84079
        ;;
    *) die "no pin for Godot '$version' (pinned: 4.5, 4.7.2)" ;;
esac

editor="Godot_v${version}-stable_linux.x86_64"
if [ "$option" = --templates ]; then
    [ -n "$templates_sha512" ] || die "no export template pin for Godot $version"
    name="Godot_v${version}-stable_export_templates.tpz"
    sha512="$templates_sha512"
else
    name="${editor}.zip"
    sha512="$editor_sha512"
fi

# Holds only what this run downloads, so removing it never touches a pre-downloaded archive.
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT

archive="${ASTROSIM_GODOT_DOWNLOADS:+$ASTROSIM_GODOT_DOWNLOADS/$name}"
if [ ! -f "$archive" ]; then
    archive="$scratch/$name"
    url="https://github.com/godotengine/godot/releases/download/${version}-stable/$name"
    curl --fail --silent --show-error --location --retry 3 --output "$archive" "$url" ||
        die "cannot download $url"
fi
echo "$sha512  $archive" | sha512sum -c --status - ||
    die "SHA-512 of $archive does not match the pin for $name; nothing was unpacked"

mkdir -p "$dest"
if [ "$option" = --templates ]; then
    # -j drops the archive's "templates/" folder, which Godot does not expect in <dest-dir>.
    unzip -q -o -j "$archive" -d "$dest" \
        templates/version.txt \
        templates/linux_debug.x86_64 \
        templates/linux_release.x86_64 \
        templates/windows_debug_x86_64.exe \
        templates/windows_debug_x86_64_console.exe \
        templates/windows_release_x86_64.exe \
        templates/windows_release_x86_64_console.exe
else
    unzip -q -o "$archive" "$editor" -d "$dest"
    # A fixed name, so callers do not repeat the version in every path.
    mv -f "$dest/$editor" "$dest/godot"
    chmod +x "$dest/godot"
fi
