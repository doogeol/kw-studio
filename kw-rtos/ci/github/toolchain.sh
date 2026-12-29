#!/bin/sh
# Fetches the Arm GNU toolchain for the job of kw-rtos.yml, compares its SHA-256 and adds it to the PATH of the next steps.
# Arm publishes the checksum at the URL of the archive followed by .sha256asc.
# Arm이 배포하는 압축 파일의 .sha256asc와 대조한 뒤에만 압축을 푼다.
#
#   toolchain.sh [DIRECTORY]      where the toolchain goes; default: $RUNNER_TEMP/toolchain
# toolchain.sh [DIRECTORY]에서 DIRECTORY는 툴체인을 둘 곳이다. 기본값은 $RUNNER_TEMP/toolchain이다.
set -eu
version=13.3.rel1
sha256=95c011cee430e64dd6087c75c800f04b9c49832cc1000127a92a97f9c8d83af4
name=arm-gnu-toolchain-$version-x86_64-arm-none-eabi
url=https://developer.arm.com/-/media/Files/downloads/gnu/$version/binrel/$name.tar.xz

[ "${#sha256}" -eq 64 ] || { echo "toolchain.sh: error: SHA-256 is not filled in" >&2; exit 2; }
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
                                                        # 압축 파일 내부를 살펴보기 전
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
