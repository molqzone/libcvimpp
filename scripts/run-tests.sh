#!/usr/bin/env bash
# Deploy the cross-built tests and run them on the board.
#
# The tests link the vendor libraries and talk to /dev/cvi-*, so they need root
# on the board and the camera application has to be stopped: `CVI_VB_SetConfig`
# is a kernel-global floorplan and the tests build their own.
#
# usage: CVIMPP_TEST_TARGET=debian@10.42.0.1 scripts/run-tests.sh [build-dir]
set -euo pipefail

target="${CVIMPP_TEST_TARGET:?set CVIMPP_TEST_TARGET=user@board}"
build="${1:-build/board-test}"
remote=/tmp/cvimpp-test

if [[ ! -d "${build}/bin" ]]; then
    echo "no test build in ${build}" >&2
    exit 1
fi

echo "== deploying ${build} to ${remote}"
tar cf - -C "${build}" lib bin | ssh "${target}" "rm -rf ${remote} && mkdir -p ${remote} && tar xf - -C ${remote}"

echo "== stopping the camera application"
ssh "${target}" "sudo -n systemctl stop guidance-vision"

# shellcheck disable=SC2016
ssh "${target}" "REMOTE=${remote} bash -s" <<'REMOTE_SCRIPT'
set -u
cd "${REMOTE}" || exit 1
export LD_LIBRARY_PATH="/tmp/cvimpp-test/lib:/mnt/system/usr/lib"

failed=0
for test in bin/*_test; do
    name=$(basename "${test}")
    if timeout 120 sudo -n env LD_LIBRARY_PATH="${LD_LIBRARY_PATH}" "${test}" \
            --gtest_color=no >"/tmp/${name}.log" 2>&1; then
        printf '  PASS  %s  (%s)\n' "${name}" "$(grep -c '^\[       OK \]' "/tmp/${name}.log")"
    else
        printf '  FAIL  %s\n' "${name}"
        sed -n '/\[  FAILED  \]/,$p' "/tmp/${name}.log" | head -20
        failed=$((failed + 1))
    fi
done
exit "${failed}"
REMOTE_SCRIPT
status=$?

echo "== restarting the camera application"
ssh "${target}" "sudo -n systemctl start guidance-vision"

exit "${status}"
