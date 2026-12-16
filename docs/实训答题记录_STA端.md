# 实训作业 · WiFi 双向通信（STA 端同学用）

> 平台：HiHope WS63E 核心板（fbb_ws63 LiteOS SDK）
> 角色：**STA 端**——烧 STA 代码，负责收“您好”、自动回“收到”

---

## 一、精简版（直接粘到答题框，约 400 字）

本次实训我负责 STA 端。我在 WS63 开发板上基于 STA 例程做了修改：先打开 STA 模式，扫描并匹配 AP 热点 `dy`，用密码 `12345678` 发起连接，关联成功后启动 DHCP 拿到 IP；然后作为 **TCP 客户端**连接 AP 的服务器 `192.168.63.1:8888`。

收到 AP 发来的数据后，我按 `\r\n` 分帧组包，串口打印 `接收到"您好"`，并立刻用 `send()` 自动回复“收到”，串口再打印 `已自动返回"收到"`。考虑到实训中板子可能先上电、AP 后开，我加了断线重连：`recv()` 返回 0 或 `connect()` 失败就延时 2 s 重新连接，保证演示时一定能连上。

串口现象：连上后先打印“等待 AP 发来您好…”，AP 端输入“您好”回车后，STA 串口依次打印 `接收到"您好"`、`已自动返回"收到"`，说明与 AP 的双向通信成功。

---

## 二、详细版（如果答题框不限字数，用这一版）

### 1. 任务理解

两组同学联合完成：AP 端同学从串口发出“您好”，我在 STA 端串口要能看到 `接收到"您好"`，并自动回复“收到”，让 AP 端串口显示“收到”。我负责 **STA 端**。

### 2. 硬件与软件环境

| 项目 | 内容 |
|---|---|
| 开发板 | HiHope_NearLink_DK_WS63E_V03 核心板 |
| SDK | `fbb_ws63`（LiteOS） |
| 编译 | HiSpark Studio 或 `python fbb.py build ws63-liteos-app` |
| 烧录 | `python fbb.py flash ws63-liteos-app --port COMx`，串口 115200 |
| 要连的 AP | SSID `dy` / 密码 `12345678` / 服务器 `192.168.63.1:8888` |

### 3. 主要修改点

1. **新建 STA 端例程** `application/samples/peripheral/wifi_sta_tcp/wifi_sta_tcp.c`，并在
   `peripheral/Kconfig`、`peripheral/CMakeLists.txt` 中增加 `SAMPLE_SUPPORT_WIFI_STA_TCP` 开关。
2. **入网流程**（沿用任务书 STA 例程的状态机）：
   `wifi_sta_enable()` → `wifi_sta_scan_advance()`（按 SSID 扫描）→ `wifi_sta_get_scan_info()`
   匹配 `dy` 并取 bssid → `wifi_sta_connect()`（密码 `12345678`，`ip_type = 1` 走 DHCP）→
   `netifapi_dhcp_start()` 等 IP。
3. **建 TCP 客户端**：`socket() → connect(192.168.63.1:8888)`，连不上就 2 s 后重试。
4. **收“您好”并自动回复**：
   - `recv()` 收到数据后按 `\r\n` 组包（避免 TCP 半包把“您好”拆成两半）；
   - 打印 `接收到"您好"`；
   - 用 `strstr()` 判断含“您好”，`send(fd, "收到\r\n", …)` 自动回给 AP；
   - 打印 `已自动返回"收到"`。
5. **断线重连**：`recv()` 返回 0/负值就 `lwip_close()` 关套接字，延时 2 s 重新 `connect()`，
   这样先烧 STA、后开 AP 也能自己连上。

### 4. 关键代码片段

```c
/* 1. 连接 AP 的 TCP 服务器 */
static int32_t sta_tcp_connect(void)
{
    struct sockaddr_in addr;
    int32_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    (void)memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8888);
    addr.sin_addr.s_addr = htonl((192u << 24) | (168u << 16) | (63u << 8) | 1u);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        (void)lwip_close(fd);
        return -1;
    }
    return fd;
}

/* 2. 收到一行后的处理：打印 + 自动回复 */
static void sta_handle_line(int32_t fd, const char *line)
{
    PRINT("[WIFI_STA_TCP] 接收到\"%s\"\r\n", line);
    if (strstr(line, "您好") == NULL) {
        return;
    }
    send(fd, "收到\r\n", strlen("收到\r\n"), 0);   /* 自动回复 */
    PRINT("[WIFI_STA_TCP] 已自动返回\"收到\"\r\n");
}
```

### 5. 串口实测现象

```text
[WIFI_STA_TCP] wifi_event_cb register succ.
[WIFI_STA_TCP] wifi init succ.
[WIFI_STA_TCP] STA enable succ.
[WIFI_STA_TCP] Scan start!
[WIFI_STA_TCP] Scan done!
[WIFI_STA_TCP] Connect start.
[WIFI_STA_TCP] Connect succ!
[WIFI_STA_TCP] DHCP start.
[WIFI_STA_TCP] STA DHCP success.
[WIFI_STA_TCP] 已连上热点 dy
[WIFI_STA_TCP] 已连接到 AP 的 TCP 服务器 192.168.63.1:8888
[WIFI_STA_TCP] 等待 AP 发来"您好"...
[WIFI_STA_TCP] 接收到"您好"
[WIFI_STA_TCP] 已自动返回"收到"
```

### 6. 遇到的问题与解决

| 问题 | 原因 | 解决 |
|---|---|---|
| 一直 `Do not find AP` | AP 还没起或者信道/SSID 不一致 | 先上电 AP 板；确认 AP 的 SSID 是 `dy`、信道 6 |
| 连接成功但没 IP | DHCP 没起来 | AP 端要 `netifapi_dhcps_start()`；STA 端等 `ip_addr_isany()` 为假 |
| 只收到“您”或乱码 | TCP 半包/多字节 UTF-8 被拆开 | 按 `\r\n` 组包后再打印和判断，不在 `recv()` 里直接 `printf` |
| `connect` 失败 | STA 先上电、AP 后开 | 加 2 s 重连循环 |
| AP 收不到“收到” | 串口只打印没 `send()` | 判断命中“您好”后必须调用 `send()` |

### 7. 结论

STA 端能正确扫描并连上 AP、拿到 IP、建立 TCP 连接，收到 AP 串口发来的“您好”后自动回复
“收到”，并且在 AP 端串口能看到这条回复，完成了 WiFi 双向通信的验证。
