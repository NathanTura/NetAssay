#!/usr/bin/env bash
# Test fixture: violates the contract by printing text that is not JSON.
echo "this is not json {"
exit 0
