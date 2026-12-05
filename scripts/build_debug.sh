#!/usr/bin/env bash

set -Eeuo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
output_dir="${repo_root}/out"
runtime_dir="${output_dir}/debug"
widget_helper="${runtime_dir}/lib/Yurigram/TelegramWidgetHelper"
deps_dir="${output_dir}/deps"
tdlib_build_dir="${output_dir}/tde2e-build"
tdlib_source_dir="${TDLIB_SOURCE_DIR:-${repo_root}/../yurigram-pkgbuild/src/telegram-tdlib}"
# Match the WebRTC revision used by Telegram/build/docker/centos_env/Dockerfile.
tg_owt_revision="a9aea5d1b0bb02a9646941906d671186e9b8bace"
tg_owt_work_dir="${output_dir}/tg_owt/${tg_owt_revision}"
tg_owt_prefix="${deps_dir}/tg_owt/${tg_owt_revision}"
tg_owt_package_dir="${tg_owt_prefix}/lib/cmake/tg_owt"
mold_linker_flag="-fuse-ld=mold"

bail() {
	echo "$*" >&2
	exit 1
}

validate_api() {
	[[ "${API_ID:-}" =~ ^[1-9][0-9]*$ ]] \
		|| bail "API_ID must be a positive number"
	[[ "${API_HASH:-}" =~ ^[0-9a-f]{32}$ ]] \
		|| bail "API_HASH must contain 32 lowercase hexadecimal digits"
}

build_tg_owt() {
	local marker="${tg_owt_prefix}/.installed"
	local package_config="${tg_owt_package_dir}/tg_owtConfig.cmake"
	local archive="${tg_owt_prefix}/lib/libtg_owt.a"
	if [[ -f "${marker}" && -f "${package_config}" && -f "${archive}" ]]; then
		return
	fi

	command -v git >/dev/null || bail "git is required to build tg_owt"
	local source_dir="${tg_owt_work_dir}/src"
	local build_dir="${tg_owt_work_dir}/build"
	local current_revision
	rm -f -- "${marker}"
	git init --quiet "${source_dir}"
	current_revision="$(git -C "${source_dir}" rev-parse --verify HEAD 2>/dev/null || true)"
	if [[ "${current_revision}" != "${tg_owt_revision}" ]]; then
		git -C "${source_dir}" fetch --depth=1 \
			https://github.com/desktop-app/tg_owt.git "${tg_owt_revision}"
		git -C "${source_dir}" checkout --detach "${tg_owt_revision}"
	fi
	git -C "${source_dir}" submodule update --init --recursive --depth=1

	cmake -S "${source_dir}" -B "${build_dir}" -G Ninja \
		-DCMAKE_BUILD_TYPE=Debug \
		-DCMAKE_INSTALL_PREFIX="${tg_owt_prefix}" \
		-DCMAKE_INSTALL_LIBDIR=lib \
		-DBUILD_SHARED_LIBS=OFF \
		-DTG_OWT_DLOPEN_PIPEWIRE=ON
	cmake --build "${build_dir}" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-10}"
	cmake --install "${build_dir}"
	[[ -f "${package_config}" && -f "${archive}" ]] \
		|| bail "tg_owt was not installed into ${tg_owt_prefix}"
	touch "${marker}"
}

command -v cmake >/dev/null || bail "cmake is required"
command -v ninja >/dev/null || bail "ninja is required"
command -v mold >/dev/null || bail "mold is required"
[[ -f "${repo_root}/CMakeLists.txt" ]] || bail "Not a Telegram Desktop checkout: ${repo_root}"
[[ -f "${tdlib_source_dir}/CMakeLists.txt" ]] \
	|| bail "TDLib source not found: ${tdlib_source_dir} (set TDLIB_SOURCE_DIR)"

validate_api

build_tg_owt

cmake -S "${tdlib_source_dir}" -B "${tdlib_build_dir}" -G Ninja \
	-DCMAKE_BUILD_TYPE=Debug \
	-DCMAKE_INSTALL_PREFIX="${deps_dir}" \
	-DTD_E2E_ONLY=ON \
	-DBUILD_SHARED_LIBS=OFF \
	-DBUILD_TESTING=OFF \
	-DCMAKE_EXE_LINKER_FLAGS="${mold_linker_flag}" \
	-Wno-dev

cmake --build "${tdlib_build_dir}" --parallel
cmake --install "${tdlib_build_dir}"

cmake -S "${repo_root}" -B "${output_dir}" -G Ninja \
	-DCMAKE_BUILD_TYPE=Debug \
	-DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${runtime_dir}/bin" \
	-DCMAKE_PREFIX_PATH="${deps_dir}" \
	-Dtg_owt_DIR:PATH="${tg_owt_package_dir}" \
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF \
	-DCMAKE_EXE_LINKER_FLAGS="${mold_linker_flag}" \
	-DTDESKTOP_API_ID="${API_ID}" \
	-DTDESKTOP_API_HASH="${API_HASH}" \
	-DDESKTOP_APP_DISABLE_AUTOUPDATE=ON \
	-DDESKTOP_APP_DISABLE_PRIVATE_QT_API=OFF \
	-DDESKTOP_APP_USE_PACKAGED=ON \
	-DDESKTOP_APP_SPECIAL_TARGET= \
	-DDESKTOP_APP_USE_PANGO=OFF \
	-DCMAKE_INSTALL_BINDIR=bin \
	-DCMAKE_INSTALL_LIBEXECDIR=lib \
	-DCMAKE_JOB_POOLS="compile=10;link=12" \
	-DCMAKE_JOB_POOL_COMPILE=compile \
	-DCMAKE_JOB_POOL_LINK=link \
	-Wno-dev

cmake --build "${output_dir}" --target Telegram --parallel

[[ -f "${widget_helper}" && -x "${widget_helper}" ]] \
	|| bail "Widget helper is missing or is not executable: ${widget_helper}"
echo "Debug binary: ${runtime_dir}/bin/yurigram"
echo "Widget helper: ${widget_helper}"
