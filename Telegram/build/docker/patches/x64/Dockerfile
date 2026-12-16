# syntax=docker/dockerfile:1

ARG BASE_IMAGE
FROM ${BASE_IMAGE} AS patch-build

USER root
WORKDIR /tmp/image-patch

COPY centos_env/Dockerfile /tmp/image-patch/upstream.Dockerfile
COPY patches/ /tmp/image-patch/patches/

RUN --mount=type=cache,target=/var/cache/ccache <<EOF
set -Eeuo pipefail
unset CCACHE_DISABLE
mkdir -p /install/usr/local
shopt -s nullglob
for script in /tmp/image-patch/patches/x64/[0-9][0-9]-*.sh; do
	echo "[patch] Running $(basename "${script}")..."
	bash "${script}"
done
EOF

FROM ${BASE_IMAGE}
COPY --from=patch-build /install/usr/local/ /usr/local/
