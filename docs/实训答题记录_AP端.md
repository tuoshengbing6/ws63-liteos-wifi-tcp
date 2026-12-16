# 实训作业 · WiFi 双向通信（AP 端同学用）

> 平台：HiHope WS63E 核心板（fbb_ws63 LiteOS SDK）
> 角色：**AP 端**——烧 AP 代码，负责发“您好”、收“收到”

---

## 一、精简版（直接粘到答题框，约 400 字）

本次实训我负责 AP 端。我在 WS63 开发板上基于 SoftAP 例程做了修改：先启动热点（SSID：`dy`，密码 `12345678`，信道 6，AP 地址 `192.168.63.1`）并开启 DHCP 服务，然后在 AP 上建立 **TCP 服务器**（端口 8888），用 `accept()` 等待 STA 接入。

串口部分，我注册了 UART0 的接收回调 `uapi_uart_register_rx_callback()`，把收到的字符先存进环形缓冲区，再由任务按行解析；检测到回车后，把这一行文字拼上 `\r\n` 用 `send()` 通过 WiFi 发给 STA。STA 收到“您好”后会自动回复“收到”，我在 `recv()` 循环里按行解析并打印。

串口现象：输入“您好”并回车后，串口打印 `串口输入并已发送：您好`；紧接着打印 `收到 STA 的回复：收到`。说明 AP 与 STA 之间通过 WiFi 完成了双向通信，实验成功。

---

## 二、详细版（如果答题框不限字数，用这一版）

### 1. 任务理解

两组同学联合完成：一组烧 AP 模式代码，一组烧 STA 模式代码。AP 端同学从串口发出“您好”，STA 端同学在串口看到 `接收到"您好"` 后自动回复“收到”，最后 AP 端串口能看到 STA 回复的“收到”。我负责 **AP 端**。

### 2. 硬件与软件环境

| 项目 | 内容 |
|---|---|
| 开发板 | HiHope_NearLink_DK_WS63E_V03 核心板 |
| SDK | `fbb_ws63`（LiteOS） |
| 编译 | HiSpark Studio 或 `python fbb.py build ws63-liteos-app` |
| 烧录 | `python fbb.py flash ws63-liteos-app --port COMx`，串口 115200 |
| AP 参数 | SSID `dy` / 密码 `12345678` / 信道 6 / IP `192.168.63.1` |

### 3. 主要修改点

1. **新建 AP 端例程** `application/samples/peripheral/wifi_ap_tcp/wifi_ap_tcp.c`，并在
   `peripheral/Kconfig`、`peripheral/CMakeLists.txt` 中增加 `SAMPLE_SUPPORT_WIFI_AP_TCP` 开关。
2. **启动 SoftAP**：沿用任务书里的 `wifi_softap_enable()`，`security_type` 用
   `WIFI_SEC_TYPE_WPA2_WPA_PSK_MIX`，信道 6；再用 `netifapi_netif_set_addr()` 把 `ap0`
   设为 `192.168.63.1/24`，`netifapi_dhcps_start()` 启动 DHCP，给 STA 分配地址。
3. **建 TCP 服务器**：`socket() → bind(8888) → listen() → accept()`，等 STA 连上来。
4. **串口发数据**（本题的核心）：
   - `uapi_uart_register_rx_callback(UART_BUS_0, …, 1, ap_uart_rx_callback)` 接管串口 0 的
     接收中断，中断里只把字节塞进环形缓冲区（中断里不做打印）；
   - 串口任务每 10 ms 取一次数据，按 `\n` 切行、丢掉 `\r`，并回显字符；
   - 收到一行就把 `"您好"` + `"\r\n"` 用 `send()` 发给 STA，串口打印
     `串口输入并已发送：您好`。
5. **收 STA 的回复**：服务器任务阻塞在 `recv()`，同样按 `\r\n` 分帧，收到一行打印
   `收到 STA 的回复：收到`；STA 掉线（`recv()` 返回 0）就关掉套接字重新 `accept()`。

### 4. 关键代码片段

```c
/* 1. 串口接收中断：只搬运，不打印 */
static void ap_uart_rx_callback(const void *buffer, uint16_t length, bool error)
{
    const uint8_t *data = (const uint8_t *)buffer;
    if (error || data == NULL) {
        return;
    }
    for (uint16_t i = 0; i < length; i++) {
        uint32_t next = (g_ap_uart_head + 1U) % AP_UART_RING_SIZE;
        if (next != g_ap_uart_tail) {
            g_ap_uart_ring[g_ap_uart_head] = data[i];
            g_ap_uart_head = next;
        }
    }
}

/* 2. 串口任务：回车即发送 */
if (c == '\n') {
    if (line_len > 0) {
        line[line_len] = '\0';
        len = snprintf(buf, sizeof(buf), "%s\r\n", line);
        send(g_ap_client_fd, buf, len, 0);     /* 通过 WiFi 发给 STA */
        PRINT("[WIFI_AP_TCP] 串口输入并已发送：%s\r\n", line);
        line_len = 0;
    }
    continue;
}

/* 3. TCP 服务器：收 STA 的回复 */
client_fd = accept(listen_fd, (struct sockaddr *)&client_addr, &addr_len);
for (;;) {
    int32_t n = recv(client_fd, buf, sizeof(buf) - 1U, 0);
    if (n <= 0) { break; }                     /* STA 断开 */
    /* 按 \r\n 分帧后： */
    PRINT("[WIFI_AP_TCP] 收到 STA 的回复：%s\r\n", line);
}
```

### 5. 串口实测现象

```text
[WIFI_AP_TCP] SoftAP try enable.
[WIFI_AP_TCP] SoftAp start success.
[WIFI_AP_TCP] SSID: dy
[WIFI_AP_TCP] Password: 12345678
[WIFI_AP_TCP] SoftAP IP: 192.168.63.1
[WIFI_AP_TCP] TCP 服务器已启动：192.168.63.1:8888，等待 STA 连接...
[WIFI_AP_TCP] STA 已连接，请到串口输入 您好 并回车
您好
[WIFI_AP_TCP] 串口输入并已发送：您好
[WIFI_AP_TCP] 收到 STA 的回复：收到
```

### 6. 遇到的问题与解决

| 问题 | 原因 | 解决 |
|---|---|---|
| 串口发了没反应 | 原 SDK 的调试串口回调只做“回显”，数据被它拿走了，`uapi_uart_read()` 读不到 | 重新注册自己的接收回调，改成环形缓冲区 + 任务解析 |
| 输入的字看不见 | 覆盖回调后原来的回显没了 | 在串口任务里自己 `uapi_uart_write()` 回显 |
| 中文显示成乱码 | 串口工具编码不是 UTF-8 | 串口助手/`fbb.py monitor` 统一用 UTF-8，115200-8-N-1 |
| STA 那边只收到半句 | TCP 是字节流，会粘包/半包 | 约定 `\r\n` 结尾，两端都按行组包后再处理 |
| AP 没连上就发 | 套接字还是 -1 | 发送前判断 `g_ap_client_fd >= 0`，并提示“STA 还没有连接” |

### 7. 结论

AP 端能通过串口主动发起数据，经 WiFi 的 TCP 链路送达 STA，并正确接收 STA 自动回复的
“收到”，两组联合完成了 WiFi 双向通信，任务达成。
