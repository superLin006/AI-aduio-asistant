#!/bin/sh
# 部署到 RK3588 / RK3576 板卡并运行离线验收。
# 用法:
#   PLATFORM=rk3588 BOARD_IP=172.16.58.55 BOARD_PORT=26666 BOARD_USER=root \
#     BOARD_PASS=... sh deploy.sh
#   PROVIDER=cpu sh deploy.sh        # 只跑 CPU
#   RUN_DEMO=0 sh deploy.sh          # 只上传不运行
#
# 板卡密码不落盘；从 /home/xh/itc_project/0_Note/board_credentials.md 读取后导出。
set -eu

DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PLATFORM=${PLATFORM:-rk3588}
BOARD_IP=${BOARD_IP:-172.16.58.55}
BOARD_PORT=${BOARD_PORT:-26666}
BOARD_USER=${BOARD_USER:-root}
REMOTE_DIR=${REMOTE_DIR:-ai_audio_kws_${PLATFORM}}
PROVIDER=${PROVIDER:-both}
RUN_DEMO=${RUN_DEMO:-1}
: "${BOARD_PASS:?请先 export BOARD_PASS（见 0_Note/board_credentials.md）}"

case "$PLATFORM" in rk3588|rk3576) ;; *) echo "PLATFORM 只支持 rk3588 / rk3576" >&2; exit 2 ;; esac
case "$REMOTE_DIR" in
  /*) RD=$REMOTE_DIR ;;
  *) RD="~/$REMOTE_DIR" ;;
esac

B=$DIR/build/$PLATFORM/bundle
if [ ! -d "$B" ]; then
  echo "运行包不存在，先构建..."
  sh "$DIR/build.sh" "$PLATFORM"
fi
command -v sshpass >/dev/null 2>&1 || { echo "缺少 sshpass" >&2; exit 1; }

export SSHPASS="$BOARD_PASS"
SSH="sshpass -e ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
  -o ConnectTimeout=10 -p $BOARD_PORT $BOARD_USER@$BOARD_IP"

echo "== 部署 $PLATFORM -> $BOARD_USER@$BOARD_IP:$BOARD_PORT ($RD) =="
tar -C "$B" -cf - . | $SSH "mkdir -p $RD && tar -C $RD -xf - && chmod +x $RD/bin/kws_demo $RD/demo.sh $RD/mic_demo.sh && echo REMOTE_OK"

if [ "$RUN_DEMO" = "1" ]; then
  echo "== 板端验收 =="
  $SSH "cd $RD && sh demo.sh $PROVIDER" | tee "$DIR/build/$PLATFORM/deploy.log"
fi
echo DEPLOY_DONE
