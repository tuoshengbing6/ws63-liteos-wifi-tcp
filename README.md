# 基于 WS63E 的 WiFi 双向通信系统

《物联网操作系统原理（LiteOS）》期末答辩项目。项目使用两块 HiHope_NearLink_DK_WS63E_V03 核心板，在 fbb_ws63 LiteOS SDK 上实现 AP 端与 STA 端的 WiFi + TCP 双向通信。

- **班级**：25 级物联网一班
- **提交人**：庹胜兵（20250302032）
- **指导教师**：夏先玉
- **项目仓库**：<https://github.com/tuoshengbing6/ws63-liteos-wifi-tcp>
- **硬件平台**：HiHope_NearLink_DK_WS63E_V03 × 2
- **操作系统**：LiteOS（fbb_ws63 SDK）
- **网络参数**：SSID `dy` / 密码 `12345678` / 信道 6 / AP `192.168.63.1` / TCP 端口 `8888`

## 项目简介

AP 端启动 SoftAP、DHCP 服务器和 TCP 服务器，STA 端扫描并接入热点、自动获取 IP 后作为 TCP 客户端连接 AP。AP 端串口输入一行文字并通过 TCP 发给 STA；STA 端按 `\r\n` 分帧接收，在串口打印“接收到…”，随后自动回复“收到”，AP 端再打印 STA 的回复。

项目将 LiteOS 多任务、WiFi 驱动、lwIP Socket、UART 中断回调、环形缓冲区和 TCP 行分帧组合在一条完整的数据链路上。

## 系统拓扑

![系统拓扑](assets/network_topology.png)

## 目录结构

```text
.
├─ README.md
├─ docs/
│  ├─ 基于WS63E的WiFi双向通信系统-项目说明文档.docx
│  ├─ 实训答题记录_AP端.md
│  ├─ 实训答题记录_STA端.md
│  ├─ 集成说明.md
│  └─ 预期串口输出.txt
├─ src/
│  ├─ AP/wifi_ap_tcp.c + CMakeLists.txt
│  └─ STA/wifi_sta_tcp.c + CMakeLists.txt
├─ sdk_patch/
│  ├─ ws63_liteos_app_AP.config
│  ├─ ws63_liteos_app_STA.config
│  ├─ CMakeLists_需要追加.txt
│  ├─ Kconfig_需要追加.txt
│  └─ 配置片段说明.md
├─ firmware/
│  ├─ ws63-liteos-app_AP端.fwpkg
│  ├─ ws63-liteos-app_AP端_load_only.fwpkg
│  ├─ ws63-liteos-app_STA端.fwpkg
│  └─ ws63-liteos-app_STA端_load_only.fwpkg
└─ assets/
   ├─ network_topology.png
   └─ data_flow.png
```

## 集成到 SDK

1. 将 `src/AP` 复制到 `fbb_ws63/src/application/samples/peripheral/wifi_ap_tcp`；
2. 将 `src/STA` 复制到 `fbb_ws63/src/application/samples/peripheral/wifi_sta_tcp`；
3. 按 `sdk_patch/CMakeLists_需要追加.txt` 修改 `peripheral/CMakeLists.txt`；
4. 按 `sdk_patch/Kconfig_需要追加.txt` 修改 `peripheral/Kconfig`；
5. 编译 AP 端时用 `sdk_patch/ws63_liteos_app_AP.config` 覆盖 `src/build/config/target_config/ws63/menuconfig/acore/ws63_liteos_app.config`；编译 STA 端时改用 `_STA.config`。

详细步骤见 [docs/集成说明.md](docs/集成说明.md)。

## 编译与烧录

```powershell
cd D:\ws63_NEW\fbb_ws63\src
$env:PATH = 'D:\vs\tools\cfbb\thirdparty\ccache;D:\vs\tools\python;D:\vs\tools\python\Scripts;D:\vs\tools\Windows\ninja;D:\vs\tools\Windows\cc_riscv32_win_env;' + $env:PATH
python fbb.py build ws63-liteos-app
python fbb.py flash ws63-liteos-app --port COM8
```

也可以使用 `firmware/` 中已编译好的 `.fwpkg` 直接烧录：AP 板烧 AP 固件，STA 板烧 STA 固件。串口参数为 **115200、8-N-1、UTF-8**。

## 演示步骤

1. 先复位 AP 板，等待 `SoftAP`、`DHCP`、`TCP 服务器已启动` 日志；
2. 再复位 STA 板，等待扫描、连接、DHCP 和 TCP 连接日志；
3. 在 AP 板串口输入“您好”并回车；
4. 观察 STA 端输出“接收到‘您好’”“已自动返回‘收到’”，AP 端输出“收到 STA 的回复：收到”。

完整串口对照见 [docs/预期串口输出.txt](docs/预期串口输出.txt)。

## 项目文档

- [项目说明文档（Word）](docs/基于WS63E的WiFi双向通信系统-项目说明文档.docx)
- [AP 端实训答题记录](docs/实训答题记录_AP端.md)
- [STA 端实训答题记录](docs/实训答题记录_STA端.md)
- [SDK 集成说明](docs/集成说明.md)

## 说明

本项目基于 fbb_ws63 LiteOS SDK 的 SoftAP/STA 示例二次开发，源码保留了原 SDK 的 Apache 2.0 许可声明。GitHub 仓库只包含二次开发应用、配置片段、固件和文档，不包含体积较大的完整 SDK 与 `.git` 历史。
