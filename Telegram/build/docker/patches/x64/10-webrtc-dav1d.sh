#!/usr/bin/env bash

set -Eeuo pipefail

archive="/usr/local/lib64/libtg_owt.a"

check_patch() {
	[[ -f "${archive}" ]] \
		&& "${NM:-nm}" --defined-only "${archive}" 2>/dev/null \
			| grep -F '_ZN6webrtc18CreateDav1dDecoderEv' >/dev/null
}

if [[ "${1:-}" == "--check" ]]; then
	check_patch
	exit 0
fi

if [[ ! -f "${archive}" ]]; then
	echo "[patch] ${archive} not found." >&2
	exit 1
fi

if check_patch; then
	echo "[patch] tg_owt already provides webrtc::CreateDav1dDecoder(), skipping."
	exit 0
fi

upstream_dockerfile="/tmp/image-patch/upstream.Dockerfile"
if [[ ! -f "${upstream_dockerfile}" ]]; then
	echo "[patch] Upstream Dockerfile not found: ${upstream_dockerfile}" >&2
	exit 1
fi

tg_owt_rev="$(awk '
	/https:\/\/github\.com\/desktop-app\/tg_owt\.git/ { found = 1; next }
	found && /git fetch/ { print $NF; exit }
' "${upstream_dockerfile}")"
if [[ ! "${tg_owt_rev}" =~ ^[0-9a-f]{40}$ ]]; then
	echo "[patch] Failed to read tg_owt revision from ${upstream_dockerfile}." >&2
	exit 1
fi

work_dir="$(mktemp -d /tmp/tg-owt-patch.XXXXXX)"
trap 'rm -rf "${work_dir}"' EXIT

raw_base="https://raw.githubusercontent.com/desktop-app/tg_owt/${tg_owt_rev}/src/modules/video_coding/codecs/av1"
curl -fsSL --retry 3 -o "${work_dir}/dav1d_decoder.h" "${raw_base}/dav1d_decoder.h"
curl -fsSL --retry 3 -o "${work_dir}/dav1d_decoder.cc" "${raw_base}/dav1d_decoder.cc"

header_rel="include/tg_owt/modules/video_coding/codecs/av1/dav1d_decoder.h"
install -Dm644 "${work_dir}/dav1d_decoder.h" "/usr/local/${header_rel}"
install -Dm644 "${work_dir}/dav1d_decoder.h" "/install/usr/local/${header_rel}"

cat > "${work_dir}/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.16)
project(tg_owt_dav1d_patch LANGUAGES CXX)
find_package(tg_owt REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DAV1D REQUIRED IMPORTED_TARGET dav1d)
add_library(dav1d_decoder OBJECT dav1d_decoder.cc)
target_link_libraries(dav1d_decoder PRIVATE tg_owt::tg_owt PkgConfig::DAV1D)
CMAKE

cmake -S "${work_dir}" -B "${work_dir}/build"
cmake --build "${work_dir}/build"

obj="$(find "${work_dir}/build" -name 'dav1d_decoder.cc.o' | head -n 1)"
if [[ -z "${obj}" ]]; then
	echo "[patch] Failed to locate compiled dav1d_decoder.cc.o." >&2
	exit 1
fi

mkdir -p /install/usr/local/lib64
cp -a "${archive}" /install/usr/local/lib64/libtg_owt.a
"${AR:-ar}" rcs /install/usr/local/lib64/libtg_owt.a "${obj}"
"${RANLIB:-ranlib}" /install/usr/local/lib64/libtg_owt.a
cp -a /install/usr/local/lib64/libtg_owt.a "${archive}"

check_patch
