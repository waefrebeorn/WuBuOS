#!/bin/sh
# count_targets.sh - the number of test targets in mk/tests.mk, computed, never remembered.
# The docs used to claim 512 while the file defined 763 test_* targets; a hand-typed count
# drifts the moment someone adds a test. Any doc stating this number should cite this script.
set -u
cd "$(dirname "$0")/.." || exit 1
sed -n 's/^\(test_[A-Za-z0-9_.-]*\):.*/\1/p' mk/tests.mk | sort -u | wc -l
