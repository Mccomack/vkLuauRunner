#!/bin/bash
set -e

# NestedSpawnStopsAtCStackLimit: TSan이 네이티브 스택 오버플로로 abort
filter="${1:-ThreadBase.*:TaskSchedulerWait.*:TaskScheduler*:Task.*:Event*:Worker*:Ipc*:Process*:ProfilerPause.*:ProfilerGate.*:ProfilerRecorder.*:ProfilerScope.*:ScriptProfile.*-Task.NestedSpawnStopsAtCStackLimit}"

case "$(uname -s)" in
    Darwin) toolchain="cmake/toolchain/macos.cmake" ;;
    Linux)  toolchain="cmake/toolchain/linux.cmake" ;;
    *)      echo "TSan build supports macOS and Linux only"; exit 1 ;;
esac

cmake -S . -B "build/Tsan" -G "Ninja" -DCMAKE_TOOLCHAIN_FILE=$toolchain -DCMAKE_BUILD_TYPE=Debug -DBUILD_TEST=ON -DCMAKE_C_FLAGS=-fsanitize=thread -DCMAKE_CXX_FLAGS=-fsanitize=thread

cmake --build "build/Tsan" --target program_test

TSAN_OPTIONS="suppressions=$(pwd)/scripts/tsan.supp" ./build/Tsan/test/program_test --gtest_filter="$filter"
