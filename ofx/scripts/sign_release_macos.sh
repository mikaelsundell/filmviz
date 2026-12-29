#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
# Sign and notarize an OFX handoff from the macOS account that owns the key.
set -euo pipefail

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

usage() {
    printf 'Usage: %s HANDOFF [--identity ID --team-id TEAM --notary-profile PROFILE] [--output-dir PATH]\n' "${0##*/}"
    printf 'Missing signing settings are prompted for in an interactive terminal.\n'
    printf 'Flags override the FILMVIZ_* release environment variables.\n'
    printf 'The default output directory is ~/Filmviz-Releases in the signing account.\n'
}
if [[ ${1:-} == --help || ${1:-} == -h ]]; then
    usage
    exit 0
fi
if [[ $# -eq 0 ]]; then
    usage >&2
    exit 1
fi

handoff=$1
shift
identity=${FILMVIZ_CODESIGN_IDENTITY:-}
team_id=${FILMVIZ_APPLE_TEAM_ID:-}
notary_profile=${FILMVIZ_NOTARY_PROFILE:-}
output_dir="$HOME/Filmviz-Releases"

fail() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

while (( $# )); do
    case "$1" in
        --identity|--team-id|--notary-profile|--output-dir)
            (( $# >= 2 )) || fail "missing value for $1"
            [[ -n $2 && $2 != --* ]] || fail "missing value for $1"
            case "$1" in
                --identity) identity=$2 ;;
                --team-id) team_id=$2 ;;
                --notary-profile) notary_profile=$2 ;;
                --output-dir) output_dir=$2 ;;
            esac
            shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) fail "unknown option: $1" ;;
    esac
done

stage_dir=$(mktemp -d "${TMPDIR:-/tmp}/filmviz-ofx-sign.XXXXXXXX")
trap 'rm -rf "$stage_dir"' EXIT
cp -- "$handoff/Filmviz.ofx.bundle.zip" "$handoff/SHA256SUMS" "$stage_dir/"
(
    cd "$stage_dir"
    if [[ $(shasum -a 256 Filmviz.ofx.bundle.zip) != "$(<SHA256SUMS)" ]]; then
        printf 'error: OFX handoff checksum mismatch\n' >&2
        exit 1
    fi
    ditto -x -k Filmviz.ofx.bundle.zip .
)

if [[ -t 0 ]]; then
    if [[ -z $identity ]]; then
        IFS= read -r -p 'Developer ID Application identity: ' identity || fail 'input cancelled'
        [[ $identity == 'Developer ID Application:'* ]] ||
            fail 'enter the full Developer ID Application identity from security find-identity -v -p codesigning'
    fi
    if [[ -z $team_id ]]; then
        team_suffix='\(([A-Z0-9]{10})\)$'
        if [[ $identity =~ $team_suffix ]]; then
            default_team=${BASH_REMATCH[1]}
            IFS= read -r -p "Apple Developer Team ID [$default_team]: " team_id || fail 'input cancelled'
            team_id=${team_id:-$default_team}
        else
            IFS= read -r -p 'Apple Developer Team ID: ' team_id || fail 'input cancelled'
        fi
    fi
    if [[ -z $notary_profile ]]; then
        IFS= read -r -p 'notarytool keychain profile [filmviz-ofx]: ' notary_profile || fail 'input cancelled'
        notary_profile=${notary_profile:-filmviz-ofx}
    fi
elif [[ -z $identity || -z $team_id || -z $notary_profile ]]; then
    fail 'set --identity, --team-id and --notary-profile or their environment variables for non-interactive signing'
fi

"$script_dir/build_release_macos.sh" --output-dir "$output_dir" \
    --identity "$identity" --team-id "$team_id" --notary-profile "$notary_profile" \
    --source-bundle "$stage_dir/Filmviz.ofx.bundle"
