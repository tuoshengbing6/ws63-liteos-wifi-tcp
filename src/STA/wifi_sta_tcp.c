/**
 * Copyright (c) HiSilicon (Shanghai) Technologies Co., Ltd. 2024-2024. All rights reserved.
 *
 * Description: WiFi 双向通信实训 —— STA 端。 \n
 *              STA 连接 AP 热点，作为 TCP 客户端连到 AP 的服务器；
 *              收到串口发来的"您好"后打印，并自动回复"收到"。
 */

#include <string.h>

#include "lwip/netifapi.h"
#include "lwip/sockets.h"
#include "wifi_hotspot.h"
#include "wifi_hotspot_config.h"
#include "td_base.h"
#include "td_type.h"
#include "uart.h"
#include "cmsis_os2.h"
#include "soc_osal.h"
#include "app_init.h"

#define STA_TCP_LOG                    "[WIFI_STA_TCP]"
#define STA_TARGET_SSID                "dy"
#define STA_TARGET_PASSWORD            "12345678"
#define STA_TCP_PORT                   8888
#define AP_IP_1                        192
#define AP_IP_2                        168
#define AP_IP_3                        63
#define AP_IP_4                        1
#define STA_IFNAME                     "wlan0"
#define STA_WIFI_IFNAME_MAX_SIZE       16
#define STA_SCAN_AP_LIMIT              64
#define STA_MAC_LEN                    6
#define STA_GET_IP_MAX_COUNT           300
#define STA_TASK_STACK_SIZE            0x2000
#define STA_TASK_PRIO                  24
#define STA_RECONNECT_DELAY_MS         2000
#define STA_LINE_MAX_LEN               64

#define STA_WIFI_NOT_AVAILABLE         0
#define STA_WIFI_AVAILABLE             1

enum {
    STA_STATE_INIT = 0,
    STA_STATE_SCANING,
    STA_STATE_SCAN_DONE,
    STA_STATE_FOUND_TARGET,
    STA_STATE_CONNECTING,
    STA_STATE_CONNECT_DONE,
    STA_STATE_GET_IP,
};

static td_u8 g_sta_state = STA_STATE_INIT;

/*****************************************************************************
  STA 扫描完成回调
*****************************************************************************/
static void sta_scan_state_changed(td_s32 state, td_s32 size)
{
    UNUSED(state);
    UNUSED(size);
    PRINT("%s Scan done!\r\n", STA_TCP_LOG);
    g_sta_state = STA_STATE_SCAN_DONE;
}

/*****************************************************************************
  STA 关联状态回调
*****************************************************************************/
static void sta_connection_changed(td_s32 state, const wifi_linked_info_stru *info, td_s32 reason_code)
{
    UNUSED(info);
    UNUSED(reason_code);
    if (state == STA_WIFI_NOT_AVAILABLE) {
        PRINT("%s Connect fail! try again!\r\n", STA_TCP_LOG);
        g_sta_state = STA_STATE_INIT;
    } else {
        PRINT("%s Connect succ!\r\n", STA_TCP_LOG);
        g_sta_state = STA_STATE_CONNECT_DONE;
    }
}

static wifi_event_stru g_sta_wifi_event_cb = {
    .wifi_event_connection_changed = sta_connection_changed,
    .wifi_event_scan_state_changed = sta_scan_state_changed,
};

/*****************************************************************************
  从扫描结果里找到目标 AP，并填好连接参数
*****************************************************************************/
static td_s32 sta_get_match_network(wifi_sta_config_stru *expected_bss)
{
    td_s32 ret;
    td_u32 num = STA_SCAN_AP_LIMIT;
    td_char expected_ssid[] = STA_TARGET_SSID;
    td_char key[] = STA_TARGET_PASSWORD;
    td_bool find_ap = TD_FALSE;
    td_u8 bss_index;
    td_u32 scan_len = sizeof(wifi_scan_info_stru) * STA_SCAN_AP_LIMIT;
    wifi_scan_info_stru *result = osal_kmalloc(scan_len, OSAL_GFP_ATOMIC);

    if (result == TD_NULL) {
        return -1;
    }
    (void)memset(result, 0, scan_len);
    ret = wifi_sta_get_scan_info(result, &num);
    if (ret != 0) {
        osal_kfree(result);
        return -1;
    }
    for (bss_index = 0; bss_index < num; bss_index++) {
        if (strlen(expected_ssid) == strlen(result[bss_index].ssid)) {
            if (memcmp(expected_ssid, result[bss_index].ssid, strlen(expected_ssid)) == 0) {
                find_ap = TD_TRUE;
                break;
            }
        }
    }
    if (find_ap == TD_FALSE) {
        osal_kfree(result);
        return -1;
    }
    if (memcpy_s(expected_bss->ssid, WIFI_MAX_SSID_LEN, expected_ssid, strlen(expected_ssid)) != 0) {
        osal_kfree(result);
        return -1;
    }
    if (memcpy_s(expected_bss->bssid, STA_MAC_LEN, result[bss_index].bssid, STA_MAC_LEN) != 0) {
        osal_kfree(result);
        return -1;
    }
    expected_bss->security_type = result[bss_index].security_type;
    if (memcpy_s(expected_bss->pre_shared_key, WIFI_MAX_KEY_LEN, key, strlen(key)) != 0) {
        osal_kfree(result);
        return -1;
    }
    expected_bss->ip_type = 1; /* 1：DHCP 动态获取 IP */
    osal_kfree(result);
    return 0;
}

/*****************************************************************************
  发起一次扫描
*****************************************************************************/
static td_u32 sta_scan_ap(void)
{
    td_u32 ret;
    wifi_scan_params_stru scan_params = {0};

    ret = memcpy_s(scan_params.ssid, sizeof(scan_params.ssid), STA_TARGET_SSID, strlen(STA_TARGET_SSID) + 1);
    if (ret != EOK) {
        return ERRCODE_FAIL;
    }
    scan_params.scan_type = WIFI_SSID_SCAN;
    scan_params.ssid_len = strlen(STA_TARGET_SSID);
    scan_params.ssid[scan_params.ssid_len] = '\0';
    return wifi_sta_scan_advance(&scan_params);
}

/*****************************************************************************
  DHCP 是否拿到 IP
*****************************************************************************/
static td_bool sta_check_dhcp_status(struct netif *netif_p, td_u32 *wait_count)
{
    if ((ip_addr_isany(&(netif_p->ip_addr)) == 0) && (*wait_count <= STA_GET_IP_MAX_COUNT)) {
        PRINT("%s STA DHCP success.\r\n", STA_TCP_LOG);
        return 0;
    }
    if (*wait_count > STA_GET_IP_MAX_COUNT) {
        PRINT("%s STA DHCP timeout, try again!\r\n", STA_TCP_LOG);
        *wait_count = 0;
        g_sta_state = STA_STATE_INIT;
    }
    return -1;
}

/*****************************************************************************
  连接 AP 的 TCP 服务器
*****************************************************************************/
static int32_t sta_tcp_connect(void)
{
    struct sockaddr_in addr;
    int32_t fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0) {
        return -1;
    }
    (void)memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(STA_TCP_PORT);
    addr.sin_addr.s_addr = htonl(((uint32_t)AP_IP_1 << 24) | ((uint32_t)AP_IP_2 << 16) |
                                 ((uint32_t)AP_IP_3 << 8) | (uint32_t)AP_IP_4);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        (void)lwip_close(fd);
        return -1;
    }
    return fd;
}

/*****************************************************************************
  收到一行完整数据后的处理：打印 + 自动回复
*****************************************************************************/
static void sta_handle_line(int32_t fd, const char *line)
{
    int32_t ret;

    PRINT("%s 接收到\"%s\"\r\n", STA_TCP_LOG, line);
    if (strstr(line, "您好") == NULL) {
        return;
    }
    ret = send(fd, "收到\r\n", (uint32_t)strlen("收到\r\n"), 0);
    if (ret < 0) {
        PRINT("%s 自动回复失败\r\n", STA_TCP_LOG);
        return;
    }
    PRINT("%s 已自动返回\"收到\"\r\n", STA_TCP_LOG);
}

/*****************************************************************************
  TCP 客户端主循环：断开后自动重连
*****************************************************************************/
static void sta_tcp_client_run(void)
{
    char line[STA_LINE_MAX_LEN];

    for (;;) {
        int32_t fd = sta_tcp_connect();
        uint32_t line_len = 0;

        if (fd < 0) {
            PRINT("%s 连接 AP 的 TCP 服务器失败，%d ms 后重试\r\n", STA_TCP_LOG, STA_RECONNECT_DELAY_MS);
            (void)osal_msleep(STA_RECONNECT_DELAY_MS);
            continue;
        }
        PRINT("%s 已连接到 AP 的 TCP 服务器 %d.%d.%d.%d:%d\r\n",
            STA_TCP_LOG, AP_IP_1, AP_IP_2, AP_IP_3, AP_IP_4, STA_TCP_PORT);
        PRINT("%s 等待 AP 发来\"您好\"...\r\n", STA_TCP_LOG);

        for (;;) {
            uint8_t buf[128];
            int32_t recv_len = recv(fd, buf, sizeof(buf) - 1U, 0);

            if (recv_len <= 0) {
                PRINT("%s 与 AP 的连接已断开\r\n", STA_TCP_LOG);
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
                        sta_handle_line(fd, line);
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
        (void)lwip_close(fd);
        (void)osal_msleep(STA_RECONNECT_DELAY_MS);
    }
}

/*****************************************************************************
  STA 入网：扫描 -> 连接 -> DHCP
*****************************************************************************/
static td_s32 sta_join_ap(void)
{
    char ifname[STA_WIFI_IFNAME_MAX_SIZE + 1] = STA_IFNAME;
    wifi_sta_config_stru expected_bss = {0};
    struct netif *netif_p = TD_NULL;
    td_u32 wait_count = 0;

    if (wifi_sta_enable() != 0) {
        return -1;
    }
    PRINT("%s STA enable succ.\r\n", STA_TCP_LOG);

    do {
        (void)osDelay(1);
        if (g_sta_state == STA_STATE_INIT) {
            PRINT("%s Scan start!\r\n", STA_TCP_LOG);
            g_sta_state = STA_STATE_SCANING;
            if (sta_scan_ap() != 0) {
                g_sta_state = STA_STATE_INIT;
                (void)osDelay(100);
                continue;
            }
        } else if (g_sta_state == STA_STATE_SCAN_DONE) {
            if (sta_get_match_network(&expected_bss) != 0) {
                PRINT("%s Do not find AP %s, try again!\r\n", STA_TCP_LOG, STA_TARGET_SSID);
                g_sta_state = STA_STATE_INIT;
                continue;
            }
            g_sta_state = STA_STATE_FOUND_TARGET;
        } else if (g_sta_state == STA_STATE_FOUND_TARGET) {
            PRINT("%s Connect start.\r\n", STA_TCP_LOG);
            g_sta_state = STA_STATE_CONNECTING;
            if (wifi_sta_connect(&expected_bss) != 0) {
                g_sta_state = STA_STATE_INIT;
                continue;
            }
        } else if (g_sta_state == STA_STATE_CONNECT_DONE) {
            PRINT("%s DHCP start.\r\n", STA_TCP_LOG);
            g_sta_state = STA_STATE_GET_IP;
            netif_p = netifapi_netif_find(ifname);
            if (netif_p == TD_NULL || netifapi_dhcp_start(netif_p) != 0) {
                PRINT("%s find netif or start DHCP fail, try again!\r\n", STA_TCP_LOG);
                g_sta_state = STA_STATE_INIT;
                continue;
            }
        } else if (g_sta_state == STA_STATE_GET_IP) {
            if (sta_check_dhcp_status(netif_p, &wait_count) == 0) {
                break;
            }
            wait_count++;
        }
        /* SCANING / CONNECTING 状态由 wifi 事件回调推进，这里不做处理 */
    } while (1);

    PRINT("%s 已连上热点 %s\r\n", STA_TCP_LOG, STA_TARGET_SSID);
    return 0;
}

static void *sta_main_task(const char *arg)
{
    (void)arg;
    if (wifi_register_event_cb(&g_sta_wifi_event_cb) != 0) {
        PRINT("%s wifi_event_cb register fail.\r\n", STA_TCP_LOG);
        return NULL;
    }
    PRINT("%s wifi_event_cb register succ.\r\n", STA_TCP_LOG);

    while (wifi_is_wifi_inited() == 0) {
        (void)osDelay(10);
    }
    PRINT("%s wifi init succ.\r\n", STA_TCP_LOG);

    if (sta_join_ap() != 0) {
        PRINT("%s join AP fail.\r\n", STA_TCP_LOG);
        return NULL;
    }
    sta_tcp_client_run();
    return NULL;
}

static void wifi_sta_tcp_entry(void)
{
    osal_task *task_handle = NULL;

    osal_kthread_lock();
    task_handle = osal_kthread_create((osal_kthread_handler)sta_main_task, 0, "WifiStaTcpTask", STA_TASK_STACK_SIZE);
    if (task_handle != NULL) {
        osal_kthread_set_priority(task_handle, STA_TASK_PRIO);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

/* Run the wifi_sta_tcp_entry. */
app_run(wifi_sta_tcp_entry);
