#!/bin/sh
# check_tree.sh - refuse to start a build that a fresh clone cannot satisfy, and say
# exactly how to fix it. A clone missing submodules used to fail as
#   make: *** No rule to make target 'src/audio/bigmac/bigmac_out.c'
# which names a generated file and no cause. This names the cause.
set -u
cd "$(dirname "$0")/.." || exit 1
fail=0

missing=""
if [ -f .gitmodules ]; then
    for p in $(sed -n 's/^[[:space:]]*path[[:space:]]*=[[:space:]]*//p' .gitmodules); do
        if [ ! -d "$p" ] || [ -z "$(ls -A "$p" 2>/dev/null)" ]; then
            missing="$missing $p"
        fi
    done
fi

# src/compiler is the HolyC compiler, historically an absolute symlink into a
# developer's home directory (a path no clone can have). Treat it as required.
if [ ! -e src/compiler ]; then
    missing="$missing src/compiler(wubunos)"
fi

if [ -n "$missing" ]; then
    echo "error: this tree cannot build - uninitialised or missing:" >&2
    for m in $missing; do echo "         $m" >&2; done
    echo "" >&2
    echo "  fix:  git submodule update --init --recursive" >&2
    echo "        # and for the compiler, a wubunos checkout at src/compiler:" >&2
    echo "        git clone https://github.com/waefrebeorn/wubunos src/compiler" >&2
    exit 1
fi

# Dangling absolute symlinks anywhere in the build path are a repository defect,
# not an environment problem: they resolve only on the machine that made them.
dangling=$(find . -maxdepth 3 -xtype l -not -path './.git/*' 2>/dev/null)
if [ -n "$dangling" ]; then
    echo "error: dangling symlinks (absolute paths that no clone can resolve):" >&2
    echo "$dangling" | sed 's/^/         /' >&2
    fail=1
fi
exit $fail
