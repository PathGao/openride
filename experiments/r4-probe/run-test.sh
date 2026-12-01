#!/usr/bin/env bash
# R4 后台截图测试：亮屏 ON_MIN 分钟 → 熄屏 OFF_MIN 分钟 → 拉回 shots 并汇总 log.csv
# 用法: ./run-test.sh [熄屏分钟=10] [亮屏分钟=1]
# 前提: 模拟器或真机已连上 adb；APK 已构建（gradle --no-daemon assembleDebug）
set -euo pipefail
export MSYS_NO_PATHCONV=1   # Git Bash 会把 /sdcard/... 改写成 Windows 路径
OFF_MIN=${1:-10}
ON_MIN=${2:-1}
HERE="$(cd "$(dirname "$0")" && pwd)"
command -v cygpath >/dev/null && HERE="$(cygpath -m "$HERE")"   # 关了路径转换，本地路径要给 adb.exe 写成 D:/...
. "$HERE/../../.toolchain/env.sh"
PKG=com.openride.probe
APK="$HERE/app/build/outputs/apk/debug/app-debug.apk"
OUT="$HERE/results/$(date +%Y%m%d-%H%M%S)"
REMOTE=/sdcard/Android/data/$PKG/files/shots

adb get-state >/dev/null
echo "== 安装 $APK"
adb install -r -g "$APK" >/dev/null
adb shell pm grant $PKG android.permission.POST_NOTIFICATIONS 2>/dev/null || true
adb shell am force-stop $PKG
adb shell rm -rf "$REMOTE"

echo "== 亮屏并启动 App"
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard 2>/dev/null || adb shell input keyevent KEYCODE_MENU
adb shell svc power stayon false
adb shell am start -W -n $PKG/.MainActivity >/dev/null
sleep 3   # 等 MapView 建好，ProbeService 靠 Probe.map 拿地图
# ProbeService 未导出，shell 不能直接启动，所以按 UI 上的「开始」
B=$(adb exec-out uiautomator dump /dev/tty | grep -o 'text="开始"[^>]*bounds="\[[0-9]*,[0-9]*\]\[[0-9]*,[0-9]*\]"' | grep -o '\[[0-9,]*\]\[[0-9,]*\]' | tr '[],' '   ')
[ -n "$B" ] || { echo "界面上找不到「开始」按钮"; exit 1; }
set -- $B
adb shell input tap $(( ($1 + $3) / 2 )) $(( ($2 + $4) / 2 ))
sleep 2
adb shell dumpsys activity services $PKG | grep -q ProbeService || { echo "ProbeService 没起来"; exit 1; }

echo "== 亮屏跑 ${ON_MIN} 分钟"
sleep $((ON_MIN * 60))
echo "== 熄屏跑 ${OFF_MIN} 分钟"
adb shell input keyevent KEYCODE_SLEEP
sleep $((OFF_MIN * 60))
adb shell input keyevent KEYCODE_WAKEUP
sleep 20   # 熄屏期间积压的截图回调在亮屏后才陆续回来，等它们写进 log.csv

echo "== 拉取到 $OUT"
mkdir -p "$OUT"
adb pull "$REMOTE" "$OUT" >/dev/null
adb exec-out screencap -p > "$OUT/after-wake.png"
adb logcat -d -t 2000 > "$OUT/logcat.txt" || true
# logcat 里可能带出高德 Key，落盘前抹掉
for k in $(grep -E "^amap.(key|webKey)=" "$HERE/local.properties" 2>/dev/null | cut -d= -f2-); do
  if [ -n "$k" ]; then sed -i "s/$k/<AMAP_KEY>/g" "$OUT/logcat.txt"; fi
done
LOG="$OUT/shots/log.csv"
[ -f "$LOG" ] || { echo "没有 log.csv，ProbeService 没跑起来？看 $OUT/logcat.txt"; exit 1; }

echo "== 汇总（screenOn × source）"
printf "%-8s %-7s %5s %5s %8s %8s %5s %7s %5s %6s %10s\n" screenOn source rows ok lateOk timeout null no-map err black sameAsPrev
# source: sdk / static / vd（虚拟屏 ImageReader 帧）/ vdshot（虚拟屏地图 getMapScreenShot）/ ml（MapLibre 快照）
# result 列取冒号前的类别：ok / timeout / null / no-map / err；static 无 Web Key 时不写行
# 同一 tick 先记 timeout、后来回调才到的 ok 算 lateOk（不计入 ok），通常是亮屏后补发的
awk -F, 'NR>1 {
  k=$3" "$4; split($5,a,":"); r=a[1]; n[k]++; keys[k]=1
  if (r=="timeout") to[$4" "$2]=1
  if (r=="ok" && to[$4" "$2]) r="lateOk"
  c[k" "r]++
  if (r=="ok" && $8!="" && $8+0>=0.95) black[k]++
  if (r=="ok" && $9=="true") same[k]++
} END {
  for (k in keys) { split(k,p," ")
    printf "%-8s %-7s %5d %5d %8d %8d %5d %7d %5d %6d %10d\n",p[1],p[2],n[k],c[k" ok"],c[k" lateOk"],c[k" timeout"],c[k" null"],c[k" no-map"],c[k" err"],black[k],same[k] }
}' "$LOG" | sort
[ -f "$OUT/shots/events.csv" ] && { echo "== 事件（events.csv）"; cat "$OUT/shots/events.csv"; }
echo "黑图 = blackRatio>=0.95 的按时 ok 截图；black/sameAsPrev 只统计按时 ok。结果目录: $OUT"
