#!/usr/bin/env bash

set -Eeuo pipefail

check_patch() {
	"${NM:-nm}" --defined-only /usr/local/lib64/libavif.a 2>/dev/null \
		| grep -F 'avifCodecCreateAOM' >/dev/null \
		&& "${NM:-nm}" --defined-only /usr/local/lib64/libavif.a 2>/dev/null \
			| grep -F 'avifCodecCreateDav1d' >/dev/null \
		&& pkg-config --libs libavif 2>/dev/null \
			| grep -E '(^|[[:space:]])-laom([[:space:]]|$)' >/dev/null
}

if [[ "${1:-}" == "--check" ]]; then
	check_patch
	exit 0
fi

if check_patch; then
	echo "[patch] libavif already includes AOM encoder support, skipping."
	exit 0
fi

versions_file="/tmp/image-patch/patches/versions.env"
if [[ ! -f "${versions_file}" ]]; then
	echo "[patch] Missing versions file: ${versions_file}" >&2
	exit 1
fi

# shellcheck source=/dev/null
source "${versions_file}"
if [[ -z "${LIBAOM_VERSION:-}" || -z "${LIBAOM_SHA256:-}" ]]; then
	echo "[patch] LIBAOM_VERSION and LIBAOM_SHA256 are required." >&2
	exit 1
fi

avif_version="$(pkg-config --modversion libavif)"
if [[ -z "${avif_version}" ]]; then
	echo "[patch] Failed to detect installed libavif version via pkg-config." >&2
	exit 1
fi

work_dir="$(mktemp -d /tmp/avif-aom-patch.XXXXXX)"
trap 'rm -rf "${work_dir}"' EXIT

aom_tarball="${work_dir}/libaom-${LIBAOM_VERSION}.tar.gz"
curl -fsSL --retry 3 -o "${aom_tarball}" \
	"https://storage.googleapis.com/aom-releases/libaom-${LIBAOM_VERSION}.tar.gz"
printf '%s  %s\n' "${LIBAOM_SHA256}" "${aom_tarball}" | sha256sum -c -
tar -xzf "${aom_tarball}" -C "${work_dir}"

cmake -S "${work_dir}/libaom-${LIBAOM_VERSION}" -B "${work_dir}/aom-build" \
	-DCMAKE_INSTALL_PREFIX=/usr/local \
	-DCMAKE_INSTALL_LIBDIR=lib64 \
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON \
	-DBUILD_SHARED_LIBS=OFF \
	-DCONFIG_AV1_DECODER=0 \
	-DENABLE_APPS=OFF \
	-DENABLE_DOCS=OFF \
	-DENABLE_EXAMPLES=OFF \
	-DENABLE_TESTS=OFF \
	-DENABLE_TOOLS=OFF
cmake --build "${work_dir}/aom-build"
cmake --install "${work_dir}/aom-build"
DESTDIR=/install cmake --install "${work_dir}/aom-build"
install -Dm644 -t /install/usr/local/share/licenses/libaom \
	"${work_dir}/libaom-${LIBAOM_VERSION}/LICENSE" \
	"${work_dir}/libaom-${LIBAOM_VERSION}/PATENTS"

git clone -b "v${avif_version}" --depth=1 \
	https://github.com/AOMediaCodec/libavif.git "${work_dir}/libavif"
cmake -S "${work_dir}/libavif" -B "${work_dir}/avif-build" \
	-DCMAKE_INSTALL_PREFIX=/usr/local \
	-DCMAKE_INSTALL_LIBDIR=lib64 \
	-DBUILD_SHARED_LIBS=OFF \
	-DAVIF_CODEC_DAV1D=SYSTEM \
	-DAVIF_LIBYUV=OFF \
	-DAVIF_CODEC_AOM=SYSTEM \
	-DAVIF_CODEC_AOM_DECODE=OFF
cmake --build "${work_dir}/avif-build"
cmake --install "${work_dir}/avif-build"
DESTDIR=/install cmake --install "${work_dir}/avif-build"

check_patch
