#!/bin/bash
# Build the assets of a draft release of LICHOMAT Emu and the LICHOMAT plugin (VST3 and AU) from a
# clean checkout of one commit of main, the way emu-0.7-vst3-0.2.0 was built (d0534b1, tracker
# E9.8, docs/superpowers/plans/2026-11-06-plugin-buses-parameters.md, "The draft release"):
# Release builds in build/release-emu and build/release-plugin of the checkout, the build's own ad
# hoc signatures (renewed here on a clean copy, in the build's order: the nested binary first, then
# the bundle), codesign --verify --deep --strict, R4_bundle, the VST 3 SDK's validator, zips made
# with ditto -c -k --norsrc --keepParent (without --norsrc the VST3's moduleinfo.json brings an
# AppleDouble ._ file that unzip turns into a file that breaks the bundle's seal), checked after
# ditto -x -k and after unzip, and SHA256SUMS.
#
#   build_release.sh [COMMIT]     COMMIT: a commit on main (default: main in $REPO)
#   build_release.sh --help
#
# Environment, all optional:
#   REPO           the repository to clone from (default: the main checkout of this script's repository);
#                  only its .git is read
#   RELEASE_DIR    where everything goes (default: build/release-assets of REPO, git-ignored)
#                    out/   the release assets and nothing else: three zips and SHA256SUMS
#                    logs/  build logs, validator.txt, release-info.txt, the bundles' file lists
#                    work/  the clean checkout and its builds, the signed copies, the unpacked zips,
#                           the scratch homes
#   JOBS           ninja's parallel jobs (default 4)
#   TAG            the tag the release will have (default emu-<emu version>-plugin-<plugin version>)
#   EXPECT_EMU_VERSION, EXPECT_PLUGIN_VERSION   stop unless the checkout has these versions
#   ALLOW_RELEASED_PLUGIN_VERSION=1   build although the plugin is still 0.2.0, the version that
#                  emu-0.7-vst3-0.2.0 released (for a dry run; never for the real release: it then
#                  prints no tag or upload commands)
#   CLEAN=1        remove out/, logs/ and work/ of an earlier run first (else the script stops)
#
# It installs nothing and writes nothing under ~/Library: it compares the plug-in folders and the
# LICHOMAT entries of ~/Library/Application Support before and after the run. It never runs auval
# or the app's window. Everything it runs gets LICHOMAT_EMU_HOME, LICHOMAT_PLUGIN_HOME and TMPDIR
# inside work/. If notes.md lies next to RELEASE_DIR's out/, it writes notes-<TAG>.md with <TAG>,
# <COMMIT> and <PLUGIN_VERSION> filled in and its one-line HTML comments left out. It tags, pushes
# and uploads nothing: the commands for that are printed at the end, for a person to run.
#
# Copyright (C) 2026 Tomasz Krzywicki
# SPDX-License-Identifier: GPL-3.0-only
#
# Licensed under the GNU General Public License version 3, with the additional
# permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
# the repository.
set -Eeuo pipefail
trap 'rc=$?; echo "build_release: FAILED (exit $rc) at line $LINENO: $BASH_COMMAND" >&2' ERR

say() { printf '\n== %s\n' "$*"; }
die() { echo "build_release: FAILED: $*" >&2; exit 1; }
warn() { echo "build_release: WARNING: $*" >&2; }

case "${1:-}" in
  -h|--help) sed -n '2,/^# Copyright/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; exit 0 ;;
  -*) die "unknown option $1 (--help)" ;;
esac
[ $# -le 1 ] || die "one argument at most, the commit (--help)"

# physical paths (pwd -P): /tmp is a link to /private/tmp, and the check for local paths in the
# binaries below must look for the path the compiler saw
SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO="${REPO:-$(git -C "$SELF_DIR" rev-parse --path-format=absolute --git-common-dir | sed 's|/\.git$||')}"
RELEASE_DIR="${RELEASE_DIR:-$REPO/build/release-assets}"
check_release_dir() {
  case "$1/" in
    "$HOME/Library/"*) die "RELEASE_DIR $1 is under ~/Library" ;;
    */build/dlc/*) die "RELEASE_DIR $1 is in build/dlc" ;;
  esac
}
check_release_dir "$RELEASE_DIR"	# before mkdir, and again on the physical path
mkdir -p "$RELEASE_DIR"
RELEASE_DIR="$(cd "$RELEASE_DIR" && pwd -P)"
check_release_dir "$RELEASE_DIR"
COMMIT_ARG="${1:-main}"
JOBS="${JOBS:-4}"
OUT="$RELEASE_DIR/out"
LOGS="$RELEASE_DIR/logs"
WORK="$RELEASE_DIR/work"
SRC="$WORK/src"
EB="$SRC/build/release-emu"
PB="$SRC/build/release-plugin"
STAGE="$WORK/stage"
VERIFY="$WORK/verify"
HOMES="$WORK/home"

case "$JOBS" in ''|*[!0-9]*|0) die "JOBS must be a number above 0, not '$JOBS'" ;; esac

# --- tools -------------------------------------------------------------------------------------
for t in git codesign ditto unzip zipinfo shasum lipo otool nm xattr cmp diff pgrep sw_vers xcrun xcode-select; do
  command -v "$t" >/dev/null || die "no $t on PATH"
done
[ -x /usr/libexec/PlistBuddy ] || die "no /usr/libexec/PlistBuddy"
xcode-select -p >/dev/null 2>&1 || die "no Command Line Tools (xcode-select --install)"
[ "$(uname -s)-$(uname -m)" = Darwin-arm64 ] || die "the release is built on macOS on Apple silicon"
[ -d "$REPO/.git" ] || [ -f "$REPO/.git" ] || die "$REPO is not a git repository"
[ -d "$REPO/.toolchain" ] || die "no $REPO/.toolchain (tools/setup-toolchain.sh)"

# --- fresh folders -----------------------------------------------------------------------------
for d in "$OUT" "$LOGS" "$WORK"; do
  if [ -e "$d" ]; then
    [ "${CLEAN:-0}" = 1 ] || die "$d exists from an earlier run: remove it, or run with CLEAN=1"
    rm -rf -- "$d"
  fi
done
mkdir -p "$OUT" "$LOGS" "$WORK/tmp" "$HOMES"

# Nothing that runs here may use the owner's folders; the build takes no compiler or toolchain
# file from the calling shell
export LICHOMAT_EMU_HOME="$HOMES/emu" LICHOMAT_PLUGIN_HOME="$HOMES/plugin" TMPDIR="$WORK/tmp"
unset CC CXX OBJC OBJCXX CPPFLAGS CFLAGS CXXFLAGS OBJCFLAGS OBJCXXFLAGS LDFLAGS \
  CMAKE_TOOLCHAIN_FILE CMAKE_GENERATOR CMAKE_BUILD_TYPE MACOSX_DEPLOYMENT_TARGET SDKROOT DITTONORSRC \
  LICHOMAT_PLUGIN_MARGIN

# What the run must leave alone, read only: the two plug-in folders (their entries, and every file
# of a LICHOMAT bundle there), the names of the LICHOMAT entries of Application Support, and every
# file of the plugin's folder there. LICHOMAT Emu's folder is only named, never read: the owner's
# app may write it during the run, which is no change of this run's
library_state() {
  local d
  for d in "$HOME/Library/Audio/Plug-Ins/VST3" "$HOME/Library/Audio/Plug-Ins/Components"; do
    echo "## $d"
    ls -lA "$d" 2>&1 || true
    { find "$d" -maxdepth 1 -iname 'lichomat*' 2>/dev/null | while IFS= read -r b; do
        find "$b" -exec stat -f '%m %z %N' {} + 2>&1
      done; } | sort -k 3 || true
  done
  echo "## ~/Library/Application Support, the LICHOMAT entries"
  ls -1A "$HOME/Library/Application Support" 2>/dev/null | grep -i lichomat || true
  d="$HOME/Library/Application Support/LICHOMAT Plugin"
  echo "## $d"
  if [ -d "$d" ]; then find "$d" -exec stat -f '%m %z %N' {} + 2>&1 | sort -k 3 || true; fi
}
library_state > "$LOGS/library-before.txt"

# --- the commit and a clean checkout of it -----------------------------------------------------
say "the commit"
SHA="$(git -C "$REPO" rev-parse --verify --quiet "${COMMIT_ARG}^{commit}")" || die "$COMMIT_ARG is not a commit in $REPO"
git -C "$REPO" merge-base --is-ancestor "$SHA" refs/heads/main || die "$SHA is not on main in $REPO"
PUSHED=yes
if ! git -C "$REPO" merge-base --is-ancestor "$SHA" refs/remotes/origin/main 2>/dev/null; then
  PUSHED=no
  warn "$SHA is not on origin/main as of the last fetch: push main before the tag; the release's source must be on GitHub"
fi
echo "$COMMIT_ARG = $SHA ($(git -C "$REPO" log -1 --format='%ad %s' --date=short "$SHA"))"

say "a clean checkout in $SRC"
git clone --quiet --no-checkout --no-hardlinks --config core.autocrlf=false "$REPO" "$SRC" > "$LOGS/clone.log" 2>&1 \
  || { cat "$LOGS/clone.log" >&2; die "git clone $REPO"; }
git -C "$SRC" -c advice.detachedHead=false checkout --quiet --detach "$SHA"
[ "$(git -C "$SRC" rev-parse HEAD)" = "$SHA" ] || die "the checkout is not at $SHA"
# the abbreviations as the build makes them (emu/cmake/RenderBuild.cmake: rev-parse --short=12 HEAD in the checkout)
SHA7="$(git -C "$SRC" rev-parse --short=7 HEAD)"
SHA12="$(git -C "$SRC" rev-parse --short=12 HEAD)"
# untracked (the rule /.toolchain/ matches a folder, not a link), as in the worktrees: the status
# checks below leave untracked files out
ln -s "$REPO/.toolchain" "$SRC/.toolchain"
[ -z "$(git -C "$SRC" status --porcelain --untracked-files=no)" ] || die "the checkout of $SHA is not clean"

# --- versions ----------------------------------------------------------------------------------
say "versions"
EMU_VERSION="$(sed -n '/^project(LXR_V2_STM32F765/,/)/s/^[[:space:]]*VERSION[[:space:]][[:space:]]*\([0-9][0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt" | sed -n 1p)"
PLUGIN_VERSION="$(sed -n 's/^project(lichomat_plugin VERSION \([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\) .*/\1/p' "$SRC/plugin/CMakeLists.txt")"
NOTICES_VERSION="$(tr -d '\r' < "$SRC/plugin/common/plug_notices.h" | sed -n 's/^#define PLUG_VERSION "\([^"]*\)".*/\1/p')"
[ -n "$EMU_VERSION" ] || die "no firmware version in CMakeLists.txt"
[ -n "$PLUGIN_VERSION" ] || die "no version in plugin/CMakeLists.txt"
[ "$PLUGIN_VERSION" = "$NOTICES_VERSION" ] \
  || die "plugin/CMakeLists.txt says $PLUGIN_VERSION, plugin/common/plug_notices.h says '$NOTICES_VERSION'"
grep -q -F "lichomat-engine $PLUGIN_VERSION, the engine of the LICHOMAT plugin" "$SRC/plugin/tests/plugin_test.py" \
  || die "plugin/tests/plugin_test.py (P6_engine_version) does not expect $PLUGIN_VERSION"
if [ -n "${EXPECT_EMU_VERSION:-}" ] && [ "$EMU_VERSION" != "$EXPECT_EMU_VERSION" ]; then
  die "the firmware is $EMU_VERSION, not EXPECT_EMU_VERSION $EXPECT_EMU_VERSION"
fi
if [ -n "${EXPECT_PLUGIN_VERSION:-}" ] && [ "$PLUGIN_VERSION" != "$EXPECT_PLUGIN_VERSION" ]; then
  die "the plugin is $PLUGIN_VERSION, not EXPECT_PLUGIN_VERSION $EXPECT_PLUGIN_VERSION"
fi
DRY_RUN=no
if [ "$PLUGIN_VERSION" = 0.2.0 ]; then
  DRY_RUN=yes
  [ "${ALLOW_RELEASED_PLUGIN_VERSION:-0}" = 1 ] \
    || die "the plugin is still 0.2.0, which emu-0.7-vst3-0.2.0 released with other bytes: bump it first (or ALLOW_RELEASED_PLUGIN_VERSION=1 for a dry run)"
  warn "the plugin is still 0.2.0: a dry run, not for the release"
fi
IFS=. read -r V_MAJOR V_MINOR V_PATCH <<< "$PLUGIN_VERSION"
AU_VERSION_INT=$(( 10#$V_MAJOR * 65536 + 10#$V_MINOR * 256 + 10#$V_PATCH ))	# 10#: 08 is no octal
TAG="${TAG:-emu-$EMU_VERSION-plugin-$PLUGIN_VERSION}"
existing="$(git -C "$REPO" rev-parse --verify --quiet "refs/tags/$TAG^{commit}" || true)"
if [ -n "$existing" ]; then
  [ "$existing" = "$SHA" ] || die "the tag $TAG exists already, on $existing, not on $SHA"
  echo "the tag $TAG exists already, on this commit"
fi
EMU_ZIP="LICHOMAT-Emu-$EMU_VERSION-macOS-arm64.zip"
VST3_ZIP="LICHOMAT-VST3-$PLUGIN_VERSION-macOS-arm64.zip"
AU_ZIP="LICHOMAT-AU-$PLUGIN_VERSION-macOS-arm64.zip"
echo "LICHOMAT Emu $EMU_VERSION, plugin $PLUGIN_VERSION (AU version $AU_VERSION_INT), tag $TAG"

# --- the repository's toolchain (tools/env.sh, .toolchain) -------------------------------------
# shellcheck source=/dev/null
source "$SRC/tools/env.sh" >/dev/null
for t in cmake ctest ninja; do
  p="$(command -v "$t")" || die "no $t: run tools/setup-toolchain.sh in $REPO"
  case "$p" in "$SRC/.toolchain/"*) ;; *) die "$t is $p, not the one in the repository's .toolchain" ;; esac
done
v="$(cmake --version)"; CMAKE_V="${v%%$'\n'*}"
NINJA_V="ninja $(ninja --version)"
v="$(xcrun clang --version)"; CLANG_V="${v%%$'\n'*}"
SDK_V="$(xcrun --show-sdk-version)"
MACOS_V="$(sw_vers -productVersion)"
echo "$CMAKE_V; $NINJA_V; $CLANG_V; SDK $SDK_V; macOS $MACOS_V; ninja -j $JOBS"

# run_log LOG CMD...: CMD's output into LOG; on a failure the end of LOG and a stop
run_log() {
  local log="$1"; shift
  if ! "$@" >> "$log" 2>&1; then
    tail -n 40 "$log" >&2
    die "$* (the log: $log)"
  fi
}

# --- LICHOMAT Emu.app with lichomat-render in it -----------------------------------------------
say "LICHOMAT Emu $EMU_VERSION: Release build in $EB"
run_log "$LOGS/emu-configure.log" cmake -S "$SRC/emu" -B "$EB" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLICHOMAT_EMU_SANITIZE= -DLICHOMAT_EMU_APP=ON
grep -q -F -- "-- emulator: LICHOMAT $EMU_VERSION" "$LOGS/emu-configure.log" || die "the emulator's configure does not say LICHOMAT $EMU_VERSION"
grep -q -F -- "-- emulator: Release, sanitizers ''" "$LOGS/emu-configure.log" || die "the emulator is not configured as Release without sanitizers"
# emu_app_bundle: the app, lichomat-render copied into it, the licences, the two ad hoc signatures
run_log "$LOGS/emu-build.log" ninja -C "$EB" -j "$JOBS" emu_app_bundle
n="$(grep -c 'warning:' "$LOGS/emu-build.log" || true)"
if [ "$n" != 0 ]; then
  grep 'warning:' "$LOGS/emu-build.log" | sort -u | head -n 20 >&2 || true
  die "$n compiler warnings in the emulator's build (CI allows 0)"
fi
echo "built, 0 warnings"
# R4_bundle, as the previous release ran it: both signatures, the plist, the licences and README byte for
# byte the tree's, arm64 only, system libraries only, the renderer's --version, the README's rules
run_log "$LOGS/emu-r4-bundle.log" ctest --test-dir "$EB" -R '^R4_bundle$' --no-tests=error --output-on-failure
grep -q -E 'R4_bundle [.]* *Passed' "$LOGS/emu-r4-bundle.log" || die "R4_bundle did not pass (the log: $LOGS/emu-r4-bundle.log)"
echo "R4_bundle passed"

# --- LICHOMAT.vst3, LICHOMAT.component and the VST 3 SDK's validator ---------------------------
say "the plugin $PLUGIN_VERSION: Release build in $PB"
run_log "$LOGS/plugin-configure.log" cmake -S "$SRC/plugin" -B "$PB" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLICHOMAT_EMU_SANITIZE=
# the emulator's device objects in the engine: the same firmware, Release, no sanitizer runtime
grep -q -F -- "-- emulator: LICHOMAT $EMU_VERSION" "$LOGS/plugin-configure.log" || die "the plugin's configure does not say LICHOMAT $EMU_VERSION"
grep -q -F -- "-- emulator: Release, sanitizers ''" "$LOGS/plugin-configure.log" || die "the plugin is not configured as Release without sanitizers"
# the targets plugin/tools/install_plugin.sh builds: both bundles (each with the engine in Contents/Helpers,
# the notices in Contents/Resources, signed ad hoc by the build) and the validator
run_log "$LOGS/plugin-build.log" ninja -C "$PB" -j "$JOBS" LICHOMAT LICHOMAT_AU validator
# the warnings of our own files, as plugin/tools/plugin_check.sh counts them (the vendored SDK's own warn)
n="$( { grep 'warning:' "$LOGS/plugin-build.log" || true; } \
  | { grep -v -e '/plugin/third_party/vst3sdk/' -e '/CommandLineTools/' || true; } | wc -l | tr -d ' ')"
if [ "$n" != 0 ]; then
  grep 'warning:' "$LOGS/plugin-build.log" | grep -v -e '/plugin/third_party/vst3sdk/' -e '/CommandLineTools/' | sort -u | head -n 20 >&2 || true
  die "$n compiler warnings of our files in the plugin's build (plugin_check.sh allows 0)"
fi
echo "built, 0 warnings of our files"

# --- clean copies, signed ad hoc as the build signs them -----------------------------------------
say "signing clean copies in $STAGE"
APP_BUILT="$EB/LICHOMAT Emu.app"
VST3_BUILT="$PB/VST3/Release/LICHOMAT.vst3"
AU_BUILT="$PB/AU/LICHOMAT.component"
for b in "$APP_BUILT" "$VST3_BUILT" "$AU_BUILT"; do
  [ -d "$b" ] || die "the build made no $b"
done
mkdir -p "$STAGE"
APP="$STAGE/LICHOMAT Emu.app"
VST3="$STAGE/LICHOMAT.vst3"
AU="$STAGE/LICHOMAT.component"
# --norsrc: no extended attributes, ACLs or quarantine (the SDK's signature of moduleinfo.json is one)
ditto --norsrc --noqtn "$APP_BUILT" "$APP"
ditto --norsrc --noqtn "$VST3_BUILT" "$VST3"
ditto --norsrc --noqtn "$AU_BUILT" "$AU"
# (com.apple.provenance, which macOS may put on any new file, is no part of a bundle's seal)
xa="$(xattr -r "$APP" "$VST3" "$AU" | grep -v ': com\.apple\.provenance$' || true)"
[ -z "$xa" ] || die "the copies still have extended attributes: $xa"
adhoc() { run_log "$LOGS/sign.log" codesign --force --sign - "$1"; }
# the nested executable first, then the bundle (emu/CMakeLists.txt, plugin/CMakeLists.txt)
adhoc "$APP/Contents/MacOS/lichomat-render";   adhoc "$APP"
adhoc "$VST3/Contents/Helpers/lichomat-engine"; adhoc "$VST3"
adhoc "$AU/Contents/Helpers/lichomat-engine";   adhoc "$AU"
for b in "$APP" "$VST3" "$AU"; do
  run_log "$LOGS/verify.log" codesign --verify --deep --strict --verbose=2 "$b"
  info="$(codesign -dv "$b" 2>&1)"
  grep -q -x 'Signature=adhoc' <<< "$info" || die "$b is not signed ad hoc"
done
for x in "$APP/Contents/MacOS/lichomat-render" "$VST3/Contents/Helpers/lichomat-engine" "$AU/Contents/Helpers/lichomat-engine"; do
  run_log "$LOGS/verify.log" codesign --verify --strict --verbose=2 "$x"
done
echo "ad hoc; codesign --verify --deep --strict: valid"

# --- what the bundles hold ---------------------------------------------------------------------
say "checking the bundles"
plist_is() {	# plist_is BUNDLE KEY VALUE
  local got
  got="$(/usr/libexec/PlistBuddy -c "Print :$2" "$1/Contents/Info.plist" 2>/dev/null)" || die "$1: Info.plist has no $2"
  [ "$got" = "$3" ] || die "$1: Info.plist's $2 is '$got', not '$3'"
}
plist_is "$APP" CFBundleIdentifier io.github.isthar.lichomat-emu
plist_is "$APP" CFBundleExecutable "LICHOMAT Emu"
plist_is "$APP" CFBundleShortVersionString "$EMU_VERSION"
plist_is "$APP" LSMinimumSystemVersion 13.0
plist_is "$VST3" CFBundleIdentifier org.lichomat.plugin
plist_is "$VST3" CFBundleShortVersionString "$PLUGIN_VERSION"
plist_is "$AU" CFBundleIdentifier org.lichomat.au
plist_is "$AU" CFBundleShortVersionString "$PLUGIN_VERSION"
plist_is "$AU" AudioComponents:0:type aumu
plist_is "$AU" AudioComponents:0:subtype Lcht
plist_is "$AU" AudioComponents:0:manufacturer Lchm
plist_is "$AU" AudioComponents:0:version "$AU_VERSION_INT"
plist_is "$AU" AudioComponents:0:factoryFunction LichomatAUFactory
moduleinfo="$(tr -d '\r' < "$VST3/Contents/Resources/moduleinfo.json")"
grep -q -x -F "  \"Version\": \"$PLUGIN_VERSION\"," <<< "$moduleinfo" \
  || die "the VST3's moduleinfo.json does not name version $PLUGIN_VERSION"

MACHO_APP="Contents/MacOS/LICHOMAT Emu|Contents/MacOS/lichomat-render"
MACHO_PLUG="Contents/MacOS/LICHOMAT|Contents/Helpers/lichomat-engine"
check_macho() {	# check_macho FILE: arm64 only, system libraries only, no path of this machine or run
  local f="$1" a libs bad s
  [ -x "$f" ] || die "$f is missing or not executable"
  a="$(lipo -archs "$f")"
  [ "$a" = arm64 ] || die "$f is for '$a', not arm64 alone"
  libs="$(otool -L "$f" | tail -n +2 | awk '{print $1}')"
  bad="$(grep -v -E '^(/usr/lib/|/System/Library/)' <<< "$libs" || true)"
  [ -z "$bad" ] || die "$f links $bad"
  for s in "/Users/" "$WORK" "$REPO"; do
    if LC_ALL=C grep -a -F -q -- "$s" "$f"; then die "$f holds the path $s"; fi
  done
}
for_each() {	# for_each BUNDLE 'A|B' FUNCTION: FUNCTION on BUNDLE/A and BUNDLE/B
  local IFS='|' r
  for r in $2; do "$3" "$1/$r"; done
}
for_each "$APP" "$MACHO_APP" check_macho
for_each "$VST3" "$MACHO_PLUG" check_macho
for_each "$AU" "$MACHO_PLUG" check_macho
syms="$(nm -gU "$AU/Contents/MacOS/LICHOMAT" | awk '{print $3}')"
[ "$syms" = _LichomatAUFactory ] || die "the component exports $(echo $syms), not _LichomatAUFactory alone"
for e in "$VST3/Contents/Helpers/lichomat-engine" "$AU/Contents/Helpers/lichomat-engine"; do
  v="$("$e" --version)"
  [ "${v%%$'\n'*}" = "lichomat-engine $PLUGIN_VERSION, the engine of the LICHOMAT plugin" ] || die "$e --version: ${v%%$'\n'*}"
  grep -q -x -F "Runs LICHOMAT $EMU_VERSION. Built from commit $SHA12." <<< "$v" \
    || die "$e --version does not say: Runs LICHOMAT $EMU_VERSION. Built from commit $SHA12."
done
v="$("$APP/Contents/MacOS/lichomat-render" --version)"
[ "${v%%$'\n'*}" = "lichomat-render $EMU_VERSION, the renderer of LICHOMAT Emu" ] || die "lichomat-render --version: ${v%%$'\n'*}"
line="$(grep '^Runs LICHOMAT ' <<< "$v" || true)"
case "$line" in
  "Runs LICHOMAT $EMU_VERSION with the emulator changes "*". Built from commit $SHA12.") ;;
  *) die "lichomat-render --version does not name LICHOMAT $EMU_VERSION and commit $SHA12: $line" ;;
esac
# the bundles hold the executables this build linked (a re-signature leaves LC_UUID as it is)
uuid() { otool -l "$1" | awk '/cmd LC_UUID/ { getline; getline; print $2 }'; }
u="$(uuid "$PB/lichomat-engine")"
[ -n "$u" ] || die "no LC_UUID in $PB/lichomat-engine"
[ "$(uuid "$VST3/Contents/Helpers/lichomat-engine")" = "$u" ] || die "the VST3 holds another engine than the one built"
[ "$(uuid "$AU/Contents/Helpers/lichomat-engine")" = "$u" ] || die "the AU holds another engine than the one built"
[ "$(uuid "$APP/Contents/MacOS/lichomat-render")" = "$(uuid "$EB/lichomat-render")" ] || die "the app holds another lichomat-render than the one built"
echo "Info.plists, arm64, system libraries, no local paths, the AU's one export, the engines and the renderer"
echo "  the ones built, --version: as expected"

# the licence texts in each bundle's Contents/Resources, byte for byte their sources in the checkout
FATFS_REF="$WORK/LICENSE.fatfs.expected"
head -n 18 "$SRC/Middlewares/Third_Party/FatFs/src/ff.h" > "$FATFS_REF"
same() {	# same BUNDLE RESOURCE SOURCE
  [ -f "$1/Contents/Resources/$2" ] || die "$1 has no Contents/Resources/$2"
  cmp -s "$1/Contents/Resources/$2" "$3" || die "$1/Contents/Resources/$2 is not ${3#"$SRC"/} of the checkout"
}
for b in "$APP" "$VST3" "$AU"; do
  same "$b" LICENSE "$SRC/LICENSE"
  same "$b" NOTICE.md "$SRC/NOTICE.md"
  same "$b" LICENSE.arm-optimized-routines "$SRC/emu/libm/LICENSE"
  same "$b" LICENSE.fatfs "$FATFS_REF"
done
same "$APP" README.md "$SRC/emu/README.md"
same "$APP" LICENSE.dear-imgui "$SRC/emu/third_party/imgui/LICENSE.txt"
same "$VST3" VST3-SDK-LICENSE.txt "$SRC/plugin/third_party/vst3sdk/LICENSE.txt"
same "$AU" VST3-SDK-LICENSE.txt "$SRC/plugin/third_party/vst3sdk/LICENSE.txt"
same "$AU" AudioUnitSDK-LICENSE.txt "$SRC/plugin/third_party/AudioUnitSDK/LICENSE.txt"
echo "licences: the app 6 files (LICENSE, NOTICE.md, README.md, Arm Optimized Routines, Dear ImGui, FatFs),"
echo "  the VST3 5 (LICENSE, NOTICE.md, VST 3 SDK, Arm Optimized Routines, FatFs), the AU 6 (the VST3's and AudioUnitSDK)"
for b in "$APP" "$VST3" "$AU"; do
  echo "## ${b##*/}: bytes, file"
  (cd "$b/.." && find "${b##*/}" -type f -exec stat -f '%z %N' {} + | sort -k 2)
done > "$LOGS/bundles.txt"

# --- the zips ----------------------------------------------------------------------------------
say "zipping into $OUT"
zip_one() {	# zip_one BUNDLE ZIP
  local list stray
  ditto -c -k --norsrc --keepParent "$1" "$OUT/$2"
  list="$(zipinfo -1 "$OUT/$2")"
  if grep -q -E '(^|/)(__MACOSX|\._)' <<< "$list"; then die "$2 holds AppleDouble entries"; fi
  stray="$(awk -v top="${1##*/}/" 'index($0, top) != 1' <<< "$list")"
  [ -z "$stray" ] || die "$2 holds entries outside ${1##*/}/: $stray"
}
zip_one "$APP" "$EMU_ZIP"
zip_one "$VST3" "$VST3_ZIP"
zip_one "$AU" "$AU_ZIP"

# unpacked twice, by ditto (Finder's way) and by unzip: each copy verifies and is what was signed
unpack_check() {	# unpack_check ZIP NAME BUNDLE-NAME MACHO-LIST
  local x
  mkdir -p "$VERIFY/ditto/$2" "$VERIFY/unzip/$2"
  ditto -x -k "$OUT/$1" "$VERIFY/ditto/$2"
  unzip -q "$OUT/$1" -d "$VERIFY/unzip/$2"
  for x in "$VERIFY/ditto/$2/$3" "$VERIFY/unzip/$2/$3"; do
    run_log "$LOGS/verify.log" codesign --verify --deep --strict --verbose=2 "$x"
    diff -r "$STAGE/$3" "$x" > /dev/null || die "$x differs from the signed copy"
    for_each "$x" "$4" check_macho
  done
}
unpack_check "$EMU_ZIP" emu "LICHOMAT Emu.app" "$MACHO_APP"
unpack_check "$VST3_ZIP" vst3 LICHOMAT.vst3 "$MACHO_PLUG"
unpack_check "$AU_ZIP" au LICHOMAT.component "$MACHO_PLUG"
echo "each zip, unpacked by ditto and by unzip: codesign --verify --deep --strict valid, the same files as signed"

say "the VST 3 SDK's validator on the VST3 unpacked from $VST3_ZIP"
VALIDATOR="$PB/bin/Release/validator"
[ -x "$VALIDATOR" ] || die "the build made no $VALIDATOR"
if ! "$VALIDATOR" "$VERIFY/unzip/vst3/LICHOMAT.vst3" > "$LOGS/validator.txt" 2>&1; then
  tail -n 30 "$LOGS/validator.txt" >&2
  die "the validator failed (the log: $LOGS/validator.txt)"
fi
RESULT="$(grep '^Result:' "$LOGS/validator.txt" | tail -n 1 || true)"
re='^Result: [0-9]+ tests passed, 0 tests failed$'
[[ "$RESULT" =~ $re ]] || die "the validator says '$RESULT' (the log: $LOGS/validator.txt)"
echo "$RESULT"
# each instance's engine ends with its instance; one still running after the validator is a finding
sleep 2
# (any process of this run's work folder: the engines' paths and their --card folders are in it)
left="$(pgrep -f -- "$WORK/" || true)"
if [ -n "$left" ]; then
  kill $left 2>/dev/null || true
  sleep 1
  still="$(pgrep -f -- "$WORK/" || true)"
  [ -z "$still" ] || kill -9 $still 2>/dev/null || true
  die "engines still ran after the validator (pids $(echo $left)); stopped now"
fi
if [ -d "$LICHOMAT_PLUGIN_HOME/logs" ]; then cp -R "$LICHOMAT_PLUGIN_HOME/logs" "$LOGS/validator-instance-logs"; fi
# every instance removes its folder (16 hex digits) when the host closes it, as P10_plugin_validator checks
inst="$(find "$LICHOMAT_PLUGIN_HOME" -mindepth 1 -maxdepth 1 -type d -name '????????????????' 2>/dev/null \
  | grep -E '/[0-9a-f]{16}$' || true)"
[ -z "$inst" ] || die "instance folders left after the validator: $(echo $inst)"

# --- SHA256SUMS --------------------------------------------------------------------------------
say "SHA256SUMS"
(cd "$OUT" && shasum -a 256 "$EMU_ZIP" "$VST3_ZIP" "$AU_ZIP" > SHA256SUMS && shasum -a 256 -c SHA256SUMS)
n="$(find "$OUT" -mindepth 1 | wc -l | tr -d ' ')"
[ "$n" = 4 ] || die "$OUT holds $n entries, not the 4 assets"

# --- nothing else changed ----------------------------------------------------------------------
library_state > "$LOGS/library-after.txt"
if ! cmp -s "$LOGS/library-before.txt" "$LOGS/library-after.txt"; then
  diff "$LOGS/library-before.txt" "$LOGS/library-after.txt" >&2 || true
  die "the plug-in folders or the LICHOMAT folders under ~/Library changed during the run"
fi
[ -z "$(git -C "$SRC" status --porcelain --untracked-files=no)" ] || die "the build changed tracked files of the checkout"

# --- the record and the notes ------------------------------------------------------------------
size() { stat -f %z "$1"; }
{
  [ "$DRY_RUN" = no ] || echo "DRY RUN        the plugin is still 0.2.0: not for a release"
  echo "tag            $TAG"
  echo "commit         $SHA ($SHA7), main; on origin/main: $PUSHED"
  echo "LICHOMAT Emu   $EMU_VERSION (io.github.isthar.lichomat-emu)"
  echo "plugin         $PLUGIN_VERSION (VST3 org.lichomat.plugin; AU org.lichomat.au, aumu Lcht Lchm, version $AU_VERSION_INT)"
  echo "validator      $RESULT"
  echo "toolchain      $CLANG_V; SDK $SDK_V; $CMAKE_V; $NINJA_V; macOS $MACOS_V"
  echo "built          $(date '+%Y-%m-%d %H:%M %Z')"
  echo "assets"
  for z in "$EMU_ZIP" "$VST3_ZIP" "$AU_ZIP"; do printf '  %-40s %9s bytes\n' "$z" "$(size "$OUT/$z")"; done
  sed 's/^/  /' "$OUT/SHA256SUMS"
} > "$LOGS/release-info.txt"

NOTES_IN="$RELEASE_DIR/notes.md"
NOTES_OUT="$RELEASE_DIR/notes-$TAG.md"
if [ -f "$NOTES_IN" ]; then
  # without the one-line HTML comments (notes for whoever edits the draft, not for the release page)
  sed -e '/^<!--.*-->$/d' -e "s|<TAG>|$TAG|g" -e "s|<COMMIT>|$SHA7|g" -e "s|<PLUGIN_VERSION>|$PLUGIN_VERSION|g" \
    "$NOTES_IN" > "$NOTES_OUT"
  grep -q -F "LICHOMAT Emu $EMU_VERSION" "$NOTES_OUT" || warn "$NOTES_OUT does not say LICHOMAT Emu $EMU_VERSION: the notes were written for another version"
  rest="$(grep -n -o '<[A-Z][A-Z_]*>' "$NOTES_OUT" || true)"
  [ -z "$rest" ] || warn "placeholders still to fill by hand in $NOTES_OUT: $(echo $rest)"
fi

say "produced (nothing installed, tagged, pushed or uploaded)"
ls -l "$OUT"
cat "$LOGS/release-info.txt"
echo
echo "logs: $LOGS"
[ ! -f "$NOTES_OUT" ] || echo "notes: $NOTES_OUT"
if [ "$DRY_RUN" = yes ]; then
  echo
  echo "DRY RUN: the plugin is still 0.2.0, the version emu-0.7-vst3-0.2.0 released; do not tag or upload these assets"
  exit 0
fi
DL="$WORK/downloaded"
cat <<EOF

For a person to run after reviewing (as for emu-0.7-vst3-0.2.0: an annotated tag, a draft release; the owner publishes):
  git -C "$REPO" tag -a "$TAG" "$SHA" -m "LICHOMAT Emu $EMU_VERSION + plugin $PLUGIN_VERSION (VST3, AU)"
  git -C "$REPO" push origin "$TAG"
  gh release create "$TAG" --repo isthar/lxr-desktop-app --draft --prerelease --verify-tag \\
    --title "LICHOMAT Emu $EMU_VERSION + plugin $PLUGIN_VERSION, VST3 and AU (unofficial)" \\
    --notes-file "$NOTES_OUT" "$OUT/$EMU_ZIP" "$OUT/$VST3_ZIP" "$OUT/$AU_ZIP" "$OUT/SHA256SUMS"
then the uploaded assets checked against the sums, as for emu-0.7-vst3-0.2.0:
  mkdir "$DL" && gh release download "$TAG" --repo isthar/lxr-desktop-app -D "$DL" \\
    && (cd "$DL" && shasum -a 256 -c SHA256SUMS) && cmp "$DL/SHA256SUMS" "$OUT/SHA256SUMS"
EOF
