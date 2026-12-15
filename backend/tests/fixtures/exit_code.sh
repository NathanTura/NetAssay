#!/usr/bin/env bash
# Test fixture: fails with the exit code given as $1 and a real error envelope.
source "$(dirname "${BASH_SOURCE[0]}")/../../lib/common.sh"
nm_init "tests/exit_code"
echo "diagnostic line on stderr" >&2
nm_fail "${1:-5}" "TEST_FAILURE" "fixture asked to fail with code ${1:-5}"
