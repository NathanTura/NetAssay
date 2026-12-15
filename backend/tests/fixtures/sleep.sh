#!/usr/bin/env bash
# Test fixture: sleeps for $1 seconds (default 30) so the runner's timeout can
# be tested. The marker argument lets the test find leftover processes.
sleep "${1:-30}"
echo '{"schema":1,"script":"tests/sleep","status":"ok","collected_at":null,"sources":[],"data":null,"errors":[]}'
