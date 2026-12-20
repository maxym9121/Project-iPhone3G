#!/usr/bin/env bash
set -euo pipefail
# Ubuntu 22.04 x86_64, native or WSL2
sudo apt-get update
sudo apt-get install -y git clang-14 llvm-14-dev libclang-14-dev automake autoconf libtool pkg-config libssl-dev libxml2-dev libblocksruntime-dev liblzma-dev zlib1g-dev libplist-dev make g++ python3 uuid-dev libtapi-dev 2>/dev/null || {
  echo "Retry without optional TAPI (legacy binary SDK)"
  sudo apt-get install -y git clang-14 llvm-14-dev libclang-14-dev automake autoconf libtool pkg-config libssl-dev libxml2-dev libblocksruntime-dev liblzma-dev zlib1g-dev libplist-dev make g++ python3 uuid-dev
}
mkdir -p .local/bin
cd .local
export PATH="/usr/lib/llvm-14/bin:$PATH"
for repo in tpoechtrager/cctools-port ProcursusTeam/ldid; do
  dir=${repo#*/}
  test -d "$dir" || git clone "https://github.com/$repo.git"
  git -C "$dir" rev-parse HEAD > "$dir.rev"
done
(cd cctools-port/cctools && ./autogen.sh && ./configure --prefix="$(cd ../.. && pwd)" --target=arm-apple-darwin11 --disable-lto && make -j2 && make install)
make -C ldid -j2
install ldid/ldid bin/ldid
bin/arm-apple-darwin11-ld -v
