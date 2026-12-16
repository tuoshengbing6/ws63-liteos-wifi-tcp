/**
 * Copyright (c) HiSilicon (Shanghai) Technologies Co., Ltd. 2024-2024. All rights reserved.
 *
 * Description: WiFi 双向通信实训 —— AP 端。 \n
 *              SoftAP + TCP 服务器：串口输入一行文字，通过 WiFi 发给 STA；
 *              同时把 STA 回传的数据打印到串口。
 */

#include <string.h>
#include <stdio.h>

#include "lwip/netifapi.h"
#include "lwip/sockets.h"
#include "wifi_hotspot.h"
#include "wifi_hotspot_config.h"
#include "uart.h"
#include "cmsis_os2.h"
#include "soc_osal.h"
#include "app_init.h"

#define AP_TCP_LOG                     "[WIFI_AP_TCP]"
#define AP_SSID                        "dy"
#define AP_PASSWORD                    "12345678"
#define AP_CHANNEL_NUM                 6
#define AP_TCP_PORT                    8888
#define AP_IP_1                        192
#define AP_IP_2                        168
#define AP_IP_3                        63
#define AP_IP_4                        1
#define AP_UART_BUS                    UART_BUS_0
#define AP_UART_RING_SIZE              128
#define AP_LINE_MAX_LEN                64
#define AP_TASK_STACK_SIZE             0x2000
#define AP_UART_TASK_STACK_SIZE        0x1000
#define AP_TASK_PRIO                   24
#define AP_WIFI_WAIT_MS                5000

/* 当前已连接的 STA 套接字，-1 表示没有 STA 连接 */
static volatile int32_t g_ap_client_fd = -1;

/* 串口接收环形缓冲区：中断里写，任务里读 */
static uint8_t g_ap_uart_ring[AP_UART_RING_SIZE];
static volatile uint32_t g_ap_uart_head = 0;
static volatile uint32_t g_ap_uart_tail = 0;

/*****************************************************************************
  串口接收中断回调：只做搬运，不在中断里打印
*****************************************************************************/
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

/*****************************************************************************
  串口回显，让输入"您好"时能看到自己打的字
*****************************************************************************/
static void ap_uart_echo(char c)
{
    uint8_t out = (uint8_t)c;
    (void)uapi_uart_write(AP_UART_BUS, &out, 1, 0);
}

/*****************************************************************************
  把一行文字通过 TCP 发给 STA（行尾加 \r\n 方便 STA 拆包）
*****************************************************************************/
static void ap_send_to_sta(const char *text)
{
    int32_t fd = g_ap_client_fd;
    char buf[96];
    int32_t len;
    int32_t ret;

    if (fd < 0) {
        PRINT("%s STA 还没有连接，请先让 STA 连上热点 %s\r\n", AP_TCP_LOG, AP_SSID);
        return;
    }
    len = snprintf(buf, sizeof(buf), "%s\r\n", text);
    if (len <= 0) {
        return;
    }
    if (len > (int32_t)(sizeof(buf) - 1U)) {
        len = (int32_t)(sizeof(buf) - 1U); /* 超长时截断，避免越界发送 */
    }
    ret = send(fd, buf, (uint32_t)len, 0);
    if (ret < 0) {
        PRINT("%s 发送失败，STA 可能已断开\r\n", AP_TCP_LOG);
        return;
    }
    PRINT("%s 串口输入并已发送：%s\r\n", AP_TCP_LOG, text);
}

/*****************************************************************************
  串口任务：把环形缓冲区里的字节拼成一行，回车即发送
*****************************************************************************/
static void *ap_uart_task(const char *arg)
{
    char line[AP_LINE_MAX_LEN];
    uint32_t line_len = 0;

    (void)arg;
    if (uapi_uart_register_rx_callback(AP_UART_BUS, UART_RX_CONDITION_FULL_OR_SUFFICIENT_DATA_OR_IDLE,
        1, ap_uart_rx_callback) != ERRCODE_SUCC) {
        PRINT("%s 串口接收回调注册失败\r\n", AP_TCP_LOG);
    }
    PRINT("\r\n");
    PRINT("================ AP 端就绪 ================\r\n");
    PRINT("1. 手机/STA 连接热点：%s，密码：%s\r\n", AP_SSID, AP_PASSWORD);
    PRINT("2. 在串口输入 您好 并回车，就会通过 WiFi 发给 STA\r\n");
    PRINT("===========================================\r\n");

    for (;;) {
        while (g_ap_uart_tail != g_ap_uart_head) {
            char c = (char)g_ap_uart_ring[g_ap_uart_tail];
            g_ap_uart_tail = (g_ap_uart_tail + 1U) % AP_UART_RING_SIZE;

            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                ap_uart_echo('\r');
                ap_uart_echo('\n');
                if (line_len > 0) {
                    line[line_len] = '\0';
                    ap_send_to_sta(line);
                    line_len = 0;
                }
                continue;
            }
            if (line_len < (sizeof(line) - 1U)) {
                line[line_len] = c;
                line_len++;
            }
            ap_uart_echo(c);
        }
        (void)osal_msleep(10);
    }
    return NULL;
}

/*****************************************************************************
  TCP 服务器任务：等 STA 连上来，然后把 STA 发回的信息打印到串口
*****************************************************************************/
static void *ap_tcp_server_task(const char *arg)
{
    struct sockaddr_in server_addr;
    struct sockaddr_in client_addr;
    socklen_t addr_len;
    int32_t listen_fd;
    int32_t opt = 1;

    (void)arg;
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        PRINT("%s 创建服务器套接字失败\r\n", AP_TCP_LOG);
        return NULL;
    }
    (void)setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    (void)memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(AP_TCP_PORT);
    server_addr.sin_addr.s_addr = 0; /* 任意本机地址 */

    if (bind(listen_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) != 0) {
        PRINT("%s 绑定端口 %d 失败\r\n", AP_TCP_LOG, AP_TCP_PORT);
        (void)lwip_close(listen_fd);
        return NULL;
    }
    if (listen(listen_fd, 1) != 0) {
        PRINT("%s 监听端口 %d 失败\r\n", AP_TCP_LOG, AP_TCP_PORT);
        (void)lwip_close(listen_fd);
        return NULL;
    }
    PRINT("%s TCP 服务器已启动：%d.%d.%d.%d:%d，等待 STA 连接...\r\n",
        AP_TCP_LOG, AP_IP_1, AP_IP_2, AP_IP_3, AP_IP_4, AP_TCP_PORT);

    for (;;) {
        int32_t client_fd;
        char line[AP_LINE_MAX_LEN];
        uint32_t line_len = 0;

        addr_len = sizeof(client_addr);
        (void)memset(&client_addr, 0, sizeof(client_addr));
        client_fd = accept(listen_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0) {
            (void)osal_msleep(200);
            continue;
        }
        g_ap_client_fd = client_fd;
        PRINT("%s STA 已连接，请到串口输入 您好 并回车\r\n", AP_TCP_LOG);

        for (;;) {
            uint8_t buf[128];
            int32_t recv_len = recv(client_fd, buf, sizeof(buf) - 1U, 0);

            if (recv_len <= 0) {
                PRINT("%s STA 已断开连接\r\n", AP_TCP_LOG);
                break;
            }
            buf[recv_len] = '\0';
            for (int32_t i = 0; i < recv_len; i++) {
                char c = (char)buf[i];
                if (c == '\r') {
                    continue;
                }
                if (c == '\n') {
                    if (line_len > 0) {
                        line[line_len] = '\0';
                        PRINT("%s 收到 STA 的回复：%s\r\n", AP_TCP_LOG, line);
                        line_len = 0;
                    }
                    continue;
                }
                if (line_len < (sizeof(line) - 1U)) {
                    line[line_len] = c;
                    line_len++;
                }
            }
        }
        g_ap_client_fd = -1;
        (void)lwip_close(client_fd);
    }
    return NULL;
}

/*****************************************************************************
  启动 SoftAP + DHCP 服务器
*****************************************************************************/
static int32_t ap_start_softap(void)
{
    char ssid[WIFI_MAX_SSID_LEN] = AP_SSID;
    char pre_shared_key[WIFI_MAX_KEY_LEN] = AP_PASSWORD;
    char ifname[] = "ap0";
    softap_config_stru hapd_conf = {0};
    struct netif *netif_p = NULL;
    ip4_addr_t st_gw = {0};
    ip4_addr_t st_ipaddr = {0};
    ip4_addr_t st_netmask = {0};

    PRINT("%s SoftAP try enable.\r\n", AP_TCP_LOG);
    (void)memcpy_s(hapd_conf.ssid, sizeof(hapd_conf.ssid), ssid, sizeof(ssid));
    (void)memcpy_s(hapd_conf.pre_shared_key, WIFI_MAX_KEY_LEN, pre_shared_key, WIFI_MAX_KEY_LEN);
    hapd_conf.security_type = WIFI_SEC_TYPE_WPA2_WPA_PSK_MIX;
    hapd_conf.channel_num = AP_CHANNEL_NUM;

    if (wifi_softap_enable(&hapd_conf) != ERRCODE_SUCC) {
        PRINT("%s softap enable fail.\r\n", AP_TCP_LOG);
        return -1;
    }

    netif_p = netif_find(ifname);
    if (netif_p == NULL) {
        PRINT("%s find netif fail: %s\r\n", AP_TCP_LOG, ifname);
        (void)wifi_softap_disable();
        return -1;
    }
    IP4_ADDR(&st_ipaddr, AP_IP_1, AP_IP_2, AP_IP_3, AP_IP_4);
    IP4_ADDR(&st_netmask, 255, 255, 255, 0);
    IP4_ADDR(&st_gw, 192, 168, 63, 2);
    if (netifapi_netif_set_addr(netif_p, &st_ipaddr, &st_netmask, &st_gw) != ERR_OK) {
        PRINT("%s set addr fail.\r\n", AP_TCP_LOG);
        (void)wifi_softap_disable();
        return -1;
    }
    if (netifapi_dhcps_start(netif_p, NULL, 0) != ERR_OK) {
        PRINT("%s dhcps start fail.\r\n", AP_TCP_LOG);
        (void)wifi_softap_disable();
        return -1;
    }
    PRINT("%s SoftAp start success.\r\n", AP_TCP_LOG);
    PRINT("%s SSID: %s\r\n", AP_TCP_LOG, ssid);
    PRINT("%s Password: %s\r\n", AP_TCP_LOG, pre_shared_key);
    PRINT("%s SoftAP IP: %d.%d.%d.%d\r\n", AP_TCP_LOG, AP_IP_1, AP_IP_2, AP_IP_3, AP_IP_4);
    return 0;
}

static void *ap_main_task(const char *arg)
{
    (void)arg;
    (void)osal_msleep(AP_WIFI_WAIT_MS); /* 等协议栈初始化完成 */
    if (ap_start_softap() != 0) {
        PRINT("%s AP 启动失败\r\n", AP_TCP_LOG);
        return NULL;
    }
    (void)ap_tcp_server_task(NULL);
    return NULL;
}

static void wifi_ap_tcp_entry(void)
{
    osal_task *task_handle = NULL;

    osal_kthread_lock();
    task_handle = osal_kthread_create((osal_kthread_handler)ap_main_task, 0, "WifiApTcpTask", AP_TASK_STACK_SIZE);
    if (task_handle != NULL) {
        osal_kthread_set_priority(task_handle, AP_TASK_PRIO);
        osal_kfree(task_handle);
    }
    task_handle = osal_kthread_create((osal_kthread_handler)ap_uart_task, 0, "ApUartTask", AP_UART_TASK_STACK_SIZE);
    if (task_handle != NULL) {
        osal_kthread_set_priority(task_handle, AP_TASK_PRIO);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

/* Run the wifi_ap_tcp_entry. */
app_run(wifi_ap_tcp_entry);
