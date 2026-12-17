#!/bin/sh
# 部署到 BM1684X 板卡并运行离线验收。
# 用法:
#   BOARD_IP=172.16.25.249 BOARD_PASS=... sh deploy.sh
#   RUN_DEMO=0 sh deploy.sh          # 只上传不运行
#
# 板卡密码不落盘；从 /home/xh/itc_project/0_Note/board_credentials.md 读取后导出。
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BOARD_IP=${BOARD_IP:-172.16.25.249}
BOARD_PORT=${BOARD_PORT:-22}
BOARD_USER=${BOARD_USER:-root}
REMOTE_DIR=${REMOTE_DIR:-bm1684x_kws_demo}
RUN_DEMO=${RUN_DEMO:-1}
: "${BOARD_PASS:?请先 export BOARD_PASS（见 0_Note/board_credentials.md）}"

case "$REMOTE_DIR" in
  /*) RD=$REMOTE_DIR ;;
  *) RD="~/$REMOTE_DIR" ;;
esac

B=$DIR/build/bm1684x/bundle
if [ ! -d "$B" ]; then
  echo "运行包不存在，先构建..."
  sh "$DIR/build.sh"
fi
command -v sshpass >/dev/null 2>&1 || { echo "缺少 sshpass" >&2; exit 1; }

export SSHPASS="$BOARD_PASS"
SSH="sshpass -e ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
  -o ConnectTimeout=10 -p $BOARD_PORT $BOARD_USER@$BOARD_IP"

echo "== 部署 bm1684x -> $BOARD_USER@$BOARD_IP:$BOARD_PORT ($RD) =="
tar -C "$B" -cf - . | $SSH "mkdir -p $RD && tar -C $RD -xf - && chmod +x $RD/bin/keyword_demo $RD/demo.sh $RD/mic_demo.sh && echo REMOTE_OK"

if [ "$RUN_DEMO" = "1" ]; then
  echo "== 板端验收 =="
  $SSH "cd $RD && sh demo.sh" | tee "$DIR/build/bm1684x/deploy.log"
fi
echo DEPLOY_DONE
