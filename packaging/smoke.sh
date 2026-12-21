#!/bin/bash
# Tries the download the way a student does: a clean system, only the packages named in the guide.
#   packaging/smoke.sh <download.tar.xz> [image ...]
# Set VZLAB_SMOKE_PROJECT to a Vivado project (.xpr or .xpr.zip) to open that one as well.
set -euo pipefail
here=$(dirname "$(readlink -f "$0")")
archive=$(readlink -f "$1"); shift
[ $# -gt 0 ] || set -- ubuntu:24.04 debian:13 fedora:latest
out=$(dirname "$archive")/smoke
mkdir -p "$out"
extra=()
[ -z "${VZLAB_SMOKE_PROJECT:-}" ] || extra=(-v "$(readlink -f "$VZLAB_SMOKE_PROJECT"):/project/$(basename "$VZLAB_SMOKE_PROJECT"):ro")
pids=()
for image in "$@"; do
    log=$out/$(echo "$image" | tr -c 'a-z0-9.\n' -).log
    podman run --rm --security-opt label=disable -v "$archive:/download.tar.xz:ro" -v "$here/smoke-inside.sh:/smoke.sh:ro" \
        "${extra[@]}" "docker.io/library/$image" bash /smoke.sh > "$log" 2>&1 &
    pids+=("$!:$image:$log")
done
status=0
for entry in "${pids[@]}"; do
    IFS=: read -r pid rest <<< "$entry"
    log=${rest##*:}
    if wait "$pid"; then echo "PASS ${rest%:*}"; else status=1; echo "FAIL ${rest%:*} (see $log)"; tail -n 25 "$log"; fi
done
exit $status
