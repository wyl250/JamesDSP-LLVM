#!/usr/bin/env bash
set -euo pipefail
# GitHub ubuntu-24.04 runner. Only the versioned LLVM packages use this key.
base=https://apt.llvm.org
key=$(mktemp)
trap 'rm -f "$key"' EXIT
curl -fsSL --retry 4 "$base/llvm-snapshot.gpg.key" -o "$key"
gpg --batch --show-keys --with-colons "$key" | awk -F: '$1 == "fpr" {print $10}' |
    grep -Fx 6084F3CF814B57C1CF12EFD515CF4D18AF4F7421
sudo install -m 0644 "$key" /usr/share/keyrings/llvm.asc
echo "deb [signed-by=/usr/share/keyrings/llvm.asc] $base/noble/ llvm-toolchain-noble-23 main" |
    sudo tee /etc/apt/sources.list.d/llvm23.list >/dev/null
sudo apt-get -o Acquire::Retries=4 update -qq
sudo apt-get -o Acquire::Retries=4 install -y --no-install-recommends clang-23 llvm-23-dev llvm-23 lld-23 ninja-build
llvm-config-23 --version
