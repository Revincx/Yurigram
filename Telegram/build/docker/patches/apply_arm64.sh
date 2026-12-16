#!/usr/bin/env bash

set -Eeuo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/../../../.." && pwd)"
centos_env_dir="${repo_root}/Telegram/build/docker/centos_env"
arm64_dir="${script_dir}/arm64"
versions_file="${script_dir}/versions.env"

output_path=""
github_output=""

usage() {
	cat >&2 <<'EOF'
Usage: apply_arm64.sh --output PATH [--github-output PATH]

Copy Telegram/build/docker/centos_env/Dockerfile to a temporary directory, apply
any patches under Telegram/build/docker/patches/arm64/*.patch, and render the
final Dockerfile to PATH without modifying tracked upstream files.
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
	--output)
		(( $# >= 2 )) || bail "--output requires a value"
		output_path="$2"
		shift 2
		;;
	--output=*)
		output_path="${1#*=}"
		shift
		;;
	--github-output)
		(( $# >= 2 )) || bail "--github-output requires a value"
		github_output="$2"
		shift 2
		;;
	--github-output=*)
		github_output="${1#*=}"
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

[[ -n "${output_path}" ]] || bail "--output is required"
[[ -f "${centos_env_dir}/Dockerfile" ]] \
	|| bail "Upstream Dockerfile not found: ${centos_env_dir}/Dockerfile"
[[ -f "${centos_env_dir}/gen_dockerfile.py" ]] \
	|| bail "Template renderer not found: ${centos_env_dir}/gen_dockerfile.py"

work_dir="$(mktemp -d)"
trap 'rm -rf "${work_dir}"' EXIT

cp "${centos_env_dir}/Dockerfile" "${work_dir}/Dockerfile"
cp "${centos_env_dir}/gen_dockerfile.py" "${work_dir}/gen_dockerfile.py"

shopt -s nullglob
patch_files=("${arm64_dir}"/*.patch)
shopt -u nullglob

if (( ${#patch_files[@]} == 0 )); then
	info "No arm64 Dockerfile patches found in ${arm64_dir}; rendering unmodified template"
else
	for patch_file in "${patch_files[@]}"; do
		info "Applying arm64 patch $(basename "${patch_file}")"
		git -C "${work_dir}" apply --check "${patch_file}"
		git -C "${work_dir}" apply "${patch_file}"
	done
fi

mkdir -p "$(dirname -- "${output_path}")"

if command -v poetry >/dev/null 2>&1 \
	&& (cd "${centos_env_dir}" && poetry env info --path >/dev/null 2>&1) \
	&& (cd "${centos_env_dir}" && poetry run python -c 'import jinja2' >/dev/null 2>&1); then
	(
		cd "${centos_env_dir}"
		poetry run python "${work_dir}/gen_dockerfile.py"
	) > "${output_path}"
else
	python3 "${work_dir}/gen_dockerfile.py" > "${output_path}"
fi

if [[ -n "${github_output}" && -f "${versions_file}" ]]; then
	{
		echo "build-args<<EOF"
		grep -E '^[A-Za-z_][A-Za-z0-9_]*=' "${versions_file}" || true
		echo "EOF"
	} >> "${github_output}"
fi

info "Rendered arm64 Dockerfile to ${output_path}"
