#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p downloads vendor
fetch() {
    local url="$1" archive="$2" digest="$3"
    if [[ ! -f "downloads/$archive" ]]; then
        curl --fail --location --retry 2 "$url" -o "downloads/$archive"
    fi
    local actual
    actual=$(shasum -a 256 "downloads/$archive" | cut -d ' ' -f 1)
    [[ "$actual" == "$digest" ]] || { echo "Hash mismatch: $archive"; exit 1; }
}
if [[ ! -f vendor/JUCE-8.0.15/CMakeLists.txt ]]; then
    fetch 'https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.15' 'juce-8.0.15.tar.gz' '0eafd736286c6e7bb6958d79fce18d42cb654b8e231890d327b7cece379bd156'
    tar -xzf downloads/juce-8.0.15.tar.gz -C vendor
fi
if [[ ! -f vendor/sfizz-1.2.3/CMakeLists.txt ]]; then
    fetch 'https://github.com/sfztools/sfizz/releases/download/1.2.3/sfizz-1.2.3.tar.gz' 'sfizz-1.2.3.tar.gz' 'a9339eac7620d7f0f6b44bdfe860680fab73e66efad4b5f15b21198dd9436822'
    tar -xzf downloads/sfizz-1.2.3.tar.gz -C vendor
    patch -p1 < patches/sfizz-macos.patch
fi
cmake -S . -B build/plugin -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0
cmake --build build/plugin -j 4
