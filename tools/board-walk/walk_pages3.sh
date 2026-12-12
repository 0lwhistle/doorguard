#!/bin/sh
# walk_pages3.sh — 板端七页走查(C3 结构)+ 第三批 13 页坐标同步(2026-12-12)
# 登录:10001/123456 auth_flags=5(有方式选择页)+有流模式
# 坐标来源:同批 Xvfb 720x1280 模拟器实测(见 README 走查坐标表);板上键盘未变。
# 本批不同步跑板端注入走查(进菜单要管理员,板上不造临时管理员);脚本只做坐标同步留档。
shot() { rm -f /tmp/dg_walk/dg_screen.raw; touch /tmp/dg_shot; i=0; while [ ! -f /tmp/dg_walk/dg_screen.raw ] && [ $i -lt 40 ]; do sleep 0.1; i=$((i+1)); done; mv /tmp/dg_walk/dg_screen.raw /tmp/dg_walk/$1.raw; }
tap() { printf "P $1 $2\nR\n" >> /tmp/dg_touch; }

printf 'P 360 640\nR\n' >> /tmp/dg_touch
sleep 12
tap 189 1188
sleep 0.8
tap 531 1188
sleep 0.9
# UID 10001:1/0/0/0/1,确认
tap 153 521; tap 352 725; tap 352 725; tap 352 725; tap 153 521; tap 551 725
sleep 2
# 方式选择(第 2 项 = 密码)
tap 360 656
sleep 0.9
# 密码 123456
tap 153 521; tap 352 521; tap 551 521; tap 153 589; tap 352 589; tap 551 589; tap 551 725
sleep 6
# ===== 子页走查 =====
tap 194 326; sleep 3; shot 04_usermgr
tap 360 144; sleep 3; shot 05_useredit
# 拍摄页(无脸用户直接进;有脸用户在板上会先出重录/清除弹窗)
tap 360 696; sleep 3; shot 06_capture; tap 546 1188; sleep 2
# 指纹管理
tap 360 816; sleep 3; shot 07_finger; tap 91 48; sleep 2
tap 91 48; sleep 2          # 回用户列表
tap 91 48; sleep 2          # 回菜单
tap 194 650; sleep 3; shot 08_accessset
tap 91 48; sleep 2
tap 526 650; sleep 3; shot 09_logs
tap 91 48; sleep 2
tap 526 326; sleep 3; shot 10_device
# 网络配置 → WiFi(进页有扫描失败弹窗,等 3s)
tap 360 512; sleep 3; shot 11_netset
tap 360 624; sleep 4; shot 12_wifi
tap 91 48; sleep 2
tap 91 48; sleep 2
tap 360 608; sleep 3; shot 13_webset
tap 91 48; sleep 2
tap 360 416; sleep 3; shot 14_faceset
tap 91 48; sleep 2
tap 360 704; sleep 3; shot 15_displayset
tap 91 48; sleep 2
tap 360 992; sleep 3; shot 16_about
tap 360 1208; sleep 3; shot 17_devicedata
tap 91 48; sleep 2             # 设备数据 -> 关于设备
tap 91 48; sleep 2             # 关于设备 -> 设备管理
tap 91 48; sleep 2             # 设备管理 -> 菜单
# ===== 残影专项 =====
tap 194 326; sleep 1.5; tap 91 48; sleep 1.5
tap 526 650; sleep 1.5; tap 91 48; sleep 1.5
tap 526 326; sleep 1.5; tap 91 48; sleep 1.5
tap 91 48; sleep 4
shot 18_home_clean
echo WALK_PAGES3_DONE