#!/usr/bin/env bash

set -Eeuo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
docker_dir="$(cd -- "${script_dir}/.." && pwd)"
x64_dir="${script_dir}/x64"
versions_file="${script_dir}/versions.env"
upstream_dockerfile="${docker_dir}/centos_env/Dockerfile"

base_image=""
output_tag=""
force_rebuild=0

usage() {
	cat >&2 <<'EOF'
Usage: apply_x64.sh --base-image IMAGE [--output-tag TAG] [--force]

Build a patched x64 centos_env overlay image when Telegram/build/docker/patches/x64
contains patch scripts, then print the resulting image reference to stdout.
EOF
}

bail() {
	echo "[patch] $*" >&2
	exit 1
}

info() {
	echo "[patch] $*" >&2
}

while (( $# > 0 )); do
	case "$1" in
	--base-image)
		(( $# >= 2 )) || bail "--base-image requires a value"
		base_image="$2"
		shift 2
		;;
	--base-image=*)
		base_image="${1#*=}"
		shift
		;;
	--output-tag)
		(( $# >= 2 )) || bail "--output-tag requires a value"
		output_tag="$2"
		shift 2
		;;
	--output-tag=*)
		output_tag="${1#*=}"
		shift
		;;
	--force)
		force_rebuild=1
		shift
		;;
	-h|--help)
		usage
		exit 0
		;;
	*)
		bail "Unknown argument: $1"
		;;
	esac
done

[[ -n "${base_image}" ]] || bail "--base-image is required"
command -v docker >/dev/null || bail "docker is required"
command -v sha256sum >/dev/null || bail "sha256sum is required"

shopt -s nullglob
patch_scripts=("${x64_dir}"/[0-9][0-9]-*.sh)
shopt -u nullglob

if (( ${#patch_scripts[@]} == 0 )); then
	info "No x64 patch scripts found in ${x64_dir}; using base image ${base_image}"
	printf '%s\n' "${base_image}"
	exit 0
fi

[[ -f "${x64_dir}/Dockerfile" ]] || bail "Missing overlay Dockerfile: ${x64_dir}/Dockerfile"
[[ -f "${upstream_dockerfile}" ]] || bail "Missing upstream Dockerfile: ${upstream_dockerfile}"

base_image_id="$(docker image inspect --format '{{.Id}}' "${base_image}" 2>/dev/null)" \
	|| bail "Base image is not available locally: ${base_image}"

verify_image() {
	local target_image="$1"
	docker run --rm --pull=never \
		--user 0:0 \
		--volume "${x64_dir}:/tmp/patch-check:ro" \
		--entrypoint bash "${target_image}" -c '
			set -Eeuo pipefail
			shopt -s nullglob
			for script in /tmp/patch-check/[0-9][0-9]-*.sh; do
				echo "[patch] Checking $(basename "${script}")..."
				bash "${script}" --check
			done
		' >&2
}

if [[ -z "${output_tag}" ]]; then
	hash_files=("${upstream_dockerfile}" "${x64_dir}/Dockerfile" "${patch_scripts[@]}")
	if [[ -f "${versions_file}" ]]; then
		hash_files=("${versions_file}" "${hash_files[@]}")
	fi
	patch_hash="$({
		printf 'base=%s\n' "${base_image_id}"
		for file in "${hash_files[@]}"; do
			printf 'file=%s\n' "${file#"${docker_dir}/"}"
			cat "${file}"
		done
	} | sha256sum | cut -c1-12)"
	output_tag="yurigram-centos-env:x64-patched-${patch_hash}"
fi

if (( ! force_rebuild )) && docker image inspect "${output_tag}" >/dev/null 2>&1; then
	info "Reusing existing patched x64 image ${output_tag}"
	verify_image "${output_tag}"
	printf '%s\n' "${output_tag}"
	exit 0
fi

info "Building patched x64 image ${output_tag} from ${base_image}"
DOCKER_BUILDKIT=1 docker build \
	--pull=false \
	--file "${x64_dir}/Dockerfile" \
	--tag "${output_tag}" \
	--build-arg "BASE_IMAGE=${base_image}" \
	"${docker_dir}" >&2

info "Verifying patched x64 image ${output_tag}"
verify_image "${output_tag}"

printf '%s\n' "${output_tag}"
