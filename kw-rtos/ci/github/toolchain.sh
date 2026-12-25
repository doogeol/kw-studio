#!/bin/sh
# Fetches the Arm GNU toolchain for the job of kw-rtos.yml, compares its SHA-256 and adds it to the PATH of the next steps.
# To enable: put the SHA-256 that Arm publishes beside the archive in the place of PIN-ME. Until then nothing is fetched.
#
#   toolchain.sh [DIRECTORY]      where the toolchain goes; default: $RUNNER_TEMP/toolchain
set -eu
version=13.3.rel1
sha256=PIN-ME-64-hex-digits
name=arm-gnu-toolchain-$version-x86_64-arm-none-eabi
url=https://developer.arm.com/-/media/Files/downloads/gnu/$version/binrel/$name.tar.xz

case $sha256 in
*[!0-9a-f]*)
    echo "toolchain.sh: error: the SHA-256 of $name.tar.xz is not filled in" >&2
    exit 2 ;;
esac
to=${1:-${RUNNER_TEMP:-}}
[ -n "$to" ] || { echo "toolchain.sh: error: name a directory, or set RUNNER_TEMP" >&2; exit 2; }
[ $# -gt 0 ] || to=$to/toolchain
mkdir -p "$to"
to=$(cd "$to" && pwd)
trap 'rm -f "$to/archive"' EXIT
curl --fail --silent --show-error --location --proto '=https' --retry 3 --max-time 900 -o "$to/archive" "$url"
if command -v sha256sum >/dev/null; then
    found=$(sha256sum "$to/archive")
else
    found=$(shasum -a 256 "$to/archive")
fi
if [ "${found%% *}" != "$sha256" ]; then                # before anything looks into the archive
    echo "toolchain.sh: error: $url has the SHA-256 ${found%% *}, expected $sha256" >&2
    exit 1
fi
tar -xf "$to/archive" -C "$to" --strip-components=1
"$to/bin/arm-none-eabi-gcc" --version | head -n 1
if [ -n "${GITHUB_PATH:-}" ]; then
    echo "$to/bin" >>"$GITHUB_PATH"
else
    echo "add to PATH: $to/bin"
fi
