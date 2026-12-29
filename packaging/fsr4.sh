#!/usr/bin/env bash
# AMD FSR 4's files for a download's fsr4/ folder: fsr4.sh linux|windows <folder>
# AMD's two Vulkan DLLs from its FSR SDK (MIT: the SDK's docs/license.md lists both), each checked against its
# SHA-256; on Linux also ffx-vk-linux (MIT), which maps them, built from a fixed commit. Their licences go beside them.
set -euo pipefail
system=$1
mkdir -p "$2"
out=$(cd "$2" && pwd)
sdk=v2.4.0
bridge=a09f2fad8b57c3c6ff8a1d7863520e4f2a48fe3b # (its portable branch: runs on glibc 2.31 and later)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

get() { # <path in AMD's SDK> <SHA-256> <file>
  curl -fsSL --retry 4 -o "$3" "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/$sdk/$1"
  echo "$2 *$3" | sha256sum -c -
}
get Kits/FidelityFX/signedbin/amd_fidelityfx_loader_vk.dll 38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9 "$out/amd_fidelityfx_loader_vk.dll"
get Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_vk.dll 4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7 "$out/amd_fidelityfx_upscaler_vk.dll"
get docs/license.md 410f9c138e766e846acf2dc93db768198def0293a017d7e3296815b451688dbe "$out/AMD-FSR-SDK-LICENSE.md"

if [ "$system" = linux ]; then
  git init -q "$work/src"
  git -C "$work/src" fetch -q --depth 1 https://github.com/DuIslingr/ffx-vk-linux.git "$bridge"
  git -C "$work/src" checkout -q FETCH_HEAD
  git -C "$work/src" submodule update -q --init --depth 1
  cmake -S "$work/src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release
  cmake --build "$work/build" -j 4 --target ffx_vk_linux
  lib=$(find "$work/build" -name libffx_vk_linux.so | head -1)
  strip --strip-unneeded -o "$out/libffx_vk_linux.so" "$lib"
  cp "$work/src/LICENSE" "$out/ffx-vk-linux-LICENSE.txt"
  cp "$work/src/third_party/SPIRV-Tools/LICENSE" "$out/SPIRV-Tools-LICENSE.txt"
fi
ls -la "$out"
