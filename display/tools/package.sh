#!/usr/bin/env bash
# Packs the exported display apps into the archives users download.
#
#   display/tools/package.sh <label> <export-dir> <out-dir>
#
#   label       the name part of the archives, e.g. 0.1.0, nightly or dev-1a2b3c4
#   export-dir  holds the output of the two Godot exports (display/app/export_presets.cfg):
#                 linux/    astrosim-display.x86_64, its .pck and the add-on library
#                 windows/  astrosim-display.exe, its console wrapper, its .pck and the add-on library
#   out-dir     receives (created if missing):
#                 astrosim-display-<label>-linux-amd64.tar.gz
#                 astrosim-display-<label>-windows-amd64.zip
#
# Each archive has one top folder, astrosim-display-<label>/, holding every exported file and
# README.md, LICENSE and THIRD_PARTY_LICENSES.md. No SHA256SUMS is written here: CI makes one over
# everything it publishes.
#
# The archives are reproducible: entries are sorted, owned by root, and stamped with
# the time of the current commit (or SOURCE_DATE_EPOCH when that is set), so packing
# the same files twice gives byte-identical archives.
#
# Needs bash, tar, gzip, zip and, unless SOURCE_DATE_EPOCH is set, git.
set -euo pipefail

die() {
    echo "package.sh: $*" >&2
    exit 1
}

[ "$#" -eq 3 ] || die "usage: $0 <label> <export-dir> <out-dir>"
label="$1"
export_dir="$2"
out_dir="$3"

# The label ends up in file names and in the archive's top directory.
case "$label" in
    "" | *[!0-9A-Za-z._-]*) die "label '$label' must be non-empty and use only letters, digits, '.', '_' and '-'" ;;
esac

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
docs=("$root/display/app/README.md" "$root/LICENSE" "$root/display/app/THIRD_PARTY_LICENSES.md")

# An export can succeed while leaving a file out, for example when the add-on library was not
# built, and the app would then not start. So every file it needs is named here.
linux_files=(astrosim-display.x86_64 astrosim-display.pck libastrosim.linux.template_release.x86_64.so)
windows_files=(astrosim-display.exe astrosim-display.console.exe astrosim-display.pck
    astrosim.windows.template_release.x86_64.dll)
for f in "${linux_files[@]/#/$export_dir/linux/}" "${windows_files[@]/#/$export_dir/windows/}" "${docs[@]}"; do
    [ -f "$f" ] || die "missing input file $f"
done
for tool in tar gzip zip; do
    command -v "$tool" >/dev/null || die "'$tool' is required but not installed"
done

epoch="${SOURCE_DATE_EPOCH:-}"
if [ -z "$epoch" ]; then
    epoch="$(git -C "$root" log -1 --format=%ct 2>/dev/null)" ||
        die "cannot read the commit time; set SOURCE_DATE_EPOCH"
fi
case "$epoch" in
    "" | *[!0-9]*) die "commit time '$epoch' is not a number of seconds" ;;
esac

mkdir -p "$out_dir"
out_dir="$(cd "$out_dir" && pwd)"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT

top="astrosim-display-$label"
tar_name="astrosim-display-$label-linux-amd64.tar.gz"
zip_name="astrosim-display-$label-windows-amd64.zip"

# stage_dir <export-output> <dir>: lay out one archive's directory with explicit
# modes and times, so the umask and the export do not leak in.
stage_dir() {
    local src="$1" dir="$2" f mode
    mkdir -p "$dir"
    for f in "$src"/*; do
        # Godot writes a flat folder for these presets. A sub-folder would be left out silently.
        [ -f "$f" ] || die "unexpected non-file $f in the export"
        case "$f" in
            *.x86_64 | *.so | *.exe) mode=0755 ;;
            *) mode=0644 ;;
        esac
        install -m "$mode" "$f" "$dir/${f##*/}"
    done
    for f in "${docs[@]}"; do
        install -m 0644 "$f" "$dir/${f##*/}"
    done
    chmod 0755 "$dir"
    touch -d "@$epoch" "$dir" "$dir"/*
}

# Linux: tar.gz. "gzip -n" leaves the file name and time out of the header.
stage_dir "$export_dir/linux" "$stage/tar/$top"
rm -f "$out_dir/$tar_name"
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$epoch" \
    -C "$stage/tar" -cf - "$top" | gzip -n -9 >"$out_dir/$tar_name"

# Windows: zip. -X drops extra attributes; the names are given in sorted order.
stage_dir "$export_dir/windows" "$stage/zip/$top"
rm -f "$out_dir/$zip_name"
(
    cd "$stage/zip"
    export TZ=UTC LC_ALL=C
    zip -X -q -9 "$out_dir/$zip_name" "$top" "$top"/*
)

echo "Packed into $out_dir:"
ls -l "$out_dir/$tar_name" "$out_dir/$zip_name"
