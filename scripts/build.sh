#!/bin/bash
set -e

buildType=""
tmp=$(echo "$1" | tr '[:upper:]' '[:lower:]')

if [ "$tmp" == "release" ]; then
    buildType="Release"
else
    if [ "$tmp" != "debug" ]
    then
        echo "Please set build type(Release, Debug) at the first argument. using default build type(Debug)..."
    fi

    buildType="Debug"
fi

buildTest="OFF"
tmp=$(echo "$2" | tr '[:upper:]' '[:lower:]')
if [ "$tmp" == "test" ]; then
    buildTest="ON"
fi

buildBundle="OFF"
tmp=$(echo "$3" | tr '[:upper:]' '[:lower:]')
if [ "$tmp" == "bundle" ]; then
    buildBundle="ON"
fi

echo "buildType=$buildType, buildTest=$buildTest, buildBundle=$buildBundle"

case "$(uname -s)" in
    Darwin) target="$HOME/Library/Application Support/vkLuauRunner" toolchain="cmake/toolchain/macos.cmake" ;;
    *)      target="$HOME/.local/share/vkLuauRunner" toolchain="cmake/toolchain/linux.cmake";;
esac

cmake -S . -B "build/$buildType" -G "Ninja" -DCMAKE_TOOLCHAIN_FILE=$toolchain -DCMAKE_BUILD_TYPE=$buildType -DBUILD_TEST=$buildTest -DBUILD_BUNDLE=$buildBundle

cmake --build "build/$buildType"

ln -sfn "$buildType" "build/current"

mkdir -p logs
mkdir -p runtest

ln -sfn ../logs runtest/logs

# 콘텐츠 루트는 저장소 루트다(app.json, asset/). VFS는 루트 밖을 가리키는 링크를
# 거부하므로 runtest에 링크하지 않는다. 셰이더는 VFS를 거치지 않지만 루트 안에 있어야
# 찾으므로 빌드 결과를 가리키는 링크를 둔다
ln -sfn build/shaders shaders

ln -sfn "$(pwd)/runtest" "$target"
