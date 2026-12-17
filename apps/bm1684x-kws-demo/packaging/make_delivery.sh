#!/bin/sh
# 生成自包含交付包: delivery/bm1684x-kws-demo/ 与 .tar.gz
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
REPO_DIR=$(CDPATH= cd -- "$DIR/../.." && pwd)
B=$DIR/build/bm1684x/bundle
[ -d "$B" ] || sh "$DIR/build.sh"

PKG=$REPO_DIR/delivery/bm1684x-kws-demo
rm -rf "$PKG"
mkdir -p "$PKG"
cp -R "$B"/. "$PKG"/
cp "$DIR/packaging/README-bm1684x.md" "$PKG/README.md"
cp "$DIR/packaging/THIRD_PARTY_NOTICES.md" "$PKG/"
chmod +x "$PKG/bin/keyword_demo" "$PKG/sdk_example/keyword_register_example" "$PKG/demo.sh" "$PKG/mic_demo.sh"

echo "== 生成 SHA256SUMS =="
(
  cd "$PKG"
  find . -type f ! -name SHA256SUMS -exec sha256sum {} + | sort -k2 > SHA256SUMS
)
(cd "$PKG" && sha256sum -c SHA256SUMS >/dev/null)
echo "SHA256_OK $(wc -l < "$PKG/SHA256SUMS") files"

TAR=$REPO_DIR/delivery/bm1684x-kws-demo.tar.gz
rm -f "$TAR"
tar -C "$REPO_DIR/delivery" -czf "$TAR" "bm1684x-kws-demo"
du -sh "$PKG" "$TAR"
echo "PACKAGE_DONE $TAR"
