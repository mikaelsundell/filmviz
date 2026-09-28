#!/usr/bin/env bash
# Build, Developer ID sign, notarize, and archive the macOS OFX plug-in.
set -euo pipefail

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_dir=$(cd "$script_dir/../.." && pwd)
build_dir="$repo_dir/build.ofx-release"
output_dir="$repo_dir/dist"
prefix_path="${CMAKE_PREFIX_PATH:-}"
identity="${FILMVIZ_CODESIGN_IDENTITY:-}"
team_id="${FILMVIZ_APPLE_TEAM_ID:-}"
notary_profile="${FILMVIZ_NOTARY_PROFILE:-}"
jobs=4

usage() {
    cat <<'EOF'
Usage: ofx/scripts/build_release_macos.sh --identity ID --team-id TEAM --notary-profile PROFILE [options]

Required (or set FILMVIZ_CODESIGN_IDENTITY, FILMVIZ_APPLE_TEAM_ID,
FILMVIZ_NOTARY_PROFILE):
  --identity ID          Developer ID Application signing identity
  --team-id TEAM         Apple Developer Team ID (checked against the signature)
  --notary-profile NAME  notarytool keychain profile name

Options:
  --prefix PATH          FilmViz dependency install prefix (CMAKE_PREFIX_PATH)
  --build-dir PATH       CMake build directory (default: build.ofx-release)
  --output-dir PATH      Archive directory (default: dist)
  --jobs N               Parallel build jobs (default: 4)
  --help                 Show this help

The script builds Release, signs a staged copy of the OFX bundle, notarizes a
temporary ZIP, staples the bundle, then writes a GitHub-ready ZIP and SHA-256.
It does not upload or publish a GitHub release.
EOF
}

fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

while (($#)); do
    case "$1" in
        --identity|--team-id|--notary-profile|--prefix|--build-dir|--output-dir|--jobs)
            (($# >= 2)) || fail "missing value for $1"
            case "$1" in
                --identity) identity=$2 ;;
                --team-id) team_id=$2 ;;
                --notary-profile) notary_profile=$2 ;;
                --prefix) prefix_path=$2 ;;
                --build-dir) build_dir=$2 ;;
                --output-dir) output_dir=$2 ;;
                --jobs) jobs=$2 ;;
            esac
            shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) fail "unknown option: $1" ;;
    esac
done

[[ $(uname -s) == Darwin ]] || fail 'this release script requires macOS'
[[ $identity == 'Developer ID Application:'* ]] || fail 'use a Developer ID Application identity'
[[ $team_id =~ ^[A-Z0-9]{10}$ ]] || fail 'provide a 10-character Apple Developer Team ID'
[[ -n $notary_profile ]] || fail 'provide a notarytool keychain profile'
[[ $jobs =~ ^[1-9][0-9]*$ ]] || fail '--jobs must be a positive integer'
if ! command -v cmake >/dev/null && [[ -x /Applications/CMake.app/Contents/bin/cmake ]]; then
    PATH="$PATH:/Applications/CMake.app/Contents/bin"
fi
for tool in cmake codesign ditto lipo xcrun xattr shasum unzip; do
    command -v "$tool" >/dev/null || fail "$tool is required"
done

if [[ ! -f "$build_dir/CMakeCache.txt" ]]; then
    [[ -n $prefix_path ]] || fail 'new build directory needs --prefix or CMAKE_PREFIX_PATH'
    cmake -S "$repo_dir" -B "$build_dir" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$prefix_path" \
        -DFILMVIZ_BUILD_OFX=ON \
        -DFILMVIZ_BUILD_PYTHON_APP=OFF \
        -DFILMVIZ_BUILD_EXAMPLES=OFF \
        -DFILMVIZ_BUILD_RGB2SPEC_OPT=OFF
else
    cached_build_type=$(sed -n 's/^CMAKE_BUILD_TYPE:STRING=//p' "$build_dir/CMakeCache.txt")
    [[ -z $cached_build_type || $cached_build_type == Release ]] || \
        fail "existing build directory uses $cached_build_type; use a Release build directory"
fi

cmake --build "$build_dir" --config Release --target filmviz_ofx --parallel "$jobs"
source_bundle="$build_dir/ofx/FilmViz.ofx.bundle"
[[ -d $source_bundle ]] || fail "OFX bundle missing: $source_bundle"

mkdir -p "$output_dir"
output_dir=$(cd "$output_dir" && pwd)
stage_dir=$(mktemp -d "$output_dir/.filmviz-ofx.XXXXXXXX")
submission_zip="$stage_dir/submission.zip"
cleanup() { rm -rf "$stage_dir"; }
trap cleanup EXIT

ditto "$source_bundle" "$stage_dir/FilmViz.ofx.bundle"
bundle="$stage_dir/FilmViz.ofx.bundle"
binary="$bundle/Contents/MacOS/FilmViz.ofx"
[[ -f $binary ]] || fail "OFX binary missing: $binary"
xattr -cr "$bundle"

# Sign nested Mach-O first; sign the bundle last so its resource seal covers
# the final nested signatures. CMake's ordinary local build is only ad hoc signed.
for dylib in "$bundle"/Contents/Libraries/*.dylib; do
    [[ -f $dylib ]] || continue
    codesign --force --sign "$identity" --options runtime --timestamp "$dylib"
done
codesign --force --sign "$identity" --options runtime --timestamp "$binary"
codesign --force --sign "$identity" --options runtime --timestamp "$bundle"
codesign --verify --deep --strict --verbose=2 "$bundle"

signed_team=$(codesign -dv --verbose=4 "$bundle" 2>&1 | sed -n 's/^TeamIdentifier=//p')
[[ $signed_team == "$team_id" ]] || fail "signature Team ID '$signed_team' differs from '$team_id'"

version=$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$bundle/Contents/Info.plist")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "unexpected bundle version: $version"
arch=$(lipo -archs "$binary" | tr ' ' '-')
artifact="$output_dir/FilmViz-OFX-${version}-macos-${arch}.zip"
[[ ! -e $artifact ]] || fail "release archive already exists: $artifact"
notary_json="$output_dir/FilmViz-OFX-${version}-macos-${arch}-notary.json"
notary_log="$output_dir/FilmViz-OFX-${version}-macos-${arch}-notary-log.json"

(cd "$stage_dir" && ditto -c -k --keepParent FilmViz.ofx.bundle "$submission_zip")
xcrun notarytool submit "$submission_zip" --keychain-profile "$notary_profile" \
    --wait --output-format json > "$notary_json"
notary_status=$(/usr/bin/python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("status", ""))' "$notary_json")
if [[ $notary_status != Accepted ]]; then
    submission_id=$(/usr/bin/python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("id", ""))' "$notary_json")
    if [[ -n $submission_id ]]; then
        xcrun notarytool log "$submission_id" --keychain-profile "$notary_profile" \
            "$notary_log" || true
    fi
    fail "notarization status is '$notary_status'; inspect $notary_json"
fi

xcrun stapler staple "$bundle"
xcrun stapler validate "$bundle"
codesign --verify --deep --strict --verbose=2 "$bundle"
(cd "$stage_dir" && ditto -c -k --keepParent FilmViz.ofx.bundle "$artifact")
unzip -tq "$artifact" >/dev/null
shasum -a 256 "$artifact" > "$artifact.sha256"

printf 'Release archive: %s\nSHA-256: %s.sha256\n' "$artifact" "$artifact"
