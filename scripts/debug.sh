#!/bin/bash
set -e

./scripts/build.sh "Debug"

xattr -cr build/Debug/program

mkdir -p runtest && cd runtest && VKLR_TRACE=1 VKLR_CONTENT="$(cd .. && pwd)" lldb ../build/Debug/program -o "process launch --working-dir $(pwd)"
