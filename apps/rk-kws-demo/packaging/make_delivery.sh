#!/bin/sh
# 生成自包含交付包: delivery/<platform>-kws-demo/ 与 .tar.gz
# 用法: sh packaging/make_delivery.sh rk3588
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
REPO_DIR=$(CDPATH= cd -- "$DIR/../.." && pwd)
PLATFORM=${1:-rk3588}
case "$PLATFORM" in rk3588|rk3576) ;; *) echo "PLATFORM 只支持 rk3588 / rk3576" >&2; exit 2 ;; esac

B=$DIR/build/$PLATFORM/bundle
[ -d "$B" ] || sh "$DIR/build.sh" "$PLATFORM"

PKG=$REPO_DIR/delivery/${PLATFORM}-kws-demo
rm -rf "$PKG"
mkdir -p "$PKG"
cp -R "$B"/. "$PKG"/
cp "$DIR/packaging/README-${PLATFORM}.md" "$PKG/README.md"
cp "$DIR/packaging/THIRD_PARTY_NOTICES.md" "$PKG/"
chmod +x "$PKG/bin/kws_demo" "$PKG/demo.sh" "$PKG/mic_demo.sh" "$PKG/sdk_example/kws_api_demo"

echo "== 生成 SHA256SUMS =="
(
  cd "$PKG"
  find . -type f ! -name SHA256SUMS -exec sha256sum {} + | sort -k2 > SHA256SUMS
)
(cd "$PKG" && sha256sum -c SHA256SUMS >/dev/null)
echo "SHA256_OK $(wc -l < "$PKG/SHA256SUMS") files"

TAR=$REPO_DIR/delivery/${PLATFORM}-kws-demo.tar.gz
rm -f "$TAR"
tar -C "$REPO_DIR/delivery" -czf "$TAR" "${PLATFORM}-kws-demo"
du -sh "$PKG" "$TAR"
echo "PACKAGE_DONE $TAR"
