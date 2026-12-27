#!/bin/sh
# Fetches the Arm GNU toolchain for the job of kw-rtos.yml, compares its SHA-256 and adds it to the PATH of the next steps.
# To enable: put the SHA-256 that Arm publishes beside the archive in the place of PIN-ME. Until then nothing is fetched.
# kw-rtos.yml 작업용 Arm GNU 툴체인을 받아 SHA-256을 비교하고 이후 단계의 PATH에 넣는다. 사용하려면 Arm이 압축 파일과 함께 공개한
# SHA-256을 PIN-ME 자리에 넣는다. 그 전에는 아무것도 받지 않는다.
#
#   toolchain.sh [DIRECTORY]      where the toolchain goes; default: $RUNNER_TEMP/toolchain
# toolchain.sh [DIRECTORY]에서 DIRECTORY는 툴체인을 둘 곳이다. 기본값은 $RUNNER_TEMP/toolchain이다.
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
