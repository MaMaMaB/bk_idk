/*
 * Copyright (C) 2015-2017 Alibaba Group Holding Limited
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "iot_import.h"
#include "iot_export.h"

#include "iot_export_mqtt.h"

#if CONFIG_SHELL_ASYNCLOG
#include "components/shell_task.h"
int handle_shell_input2(char *inbuf, int in_buf_size, char * outbuf, int out_buf_size);
#endif

#include <os/os.h>
#include <os/str.h>
#include <components/system.h>
#include <components/event.h>
#include <components/netif.h>
#include <modules/wifi.h>

#include <cJSON.h> // MB 20250928
#include "bk_posix.h"// MB 20251021
#include "bk_ef.h"// MB 20251027
#include "components/bluetooth/bk_dm_bluetooth_types.h"// MB 20260123
#include "../../../../components/multimedia/include/media_app.h"// MB 20260205

#define PRODUCT_KEY             "aclsemi"
#define DEVICE_NAME             "bk7256"
#define DEVICE_SECRET           "nMwWRZrjupURGSByK7qu3uCwzEYUHORu"

// These are pre-defined topics
#define TOPIC_UPDATE            "/"PRODUCT_KEY"/"DEVICE_NAME"/update"
#define TOPIC_ERROR             "/"PRODUCT_KEY"/"DEVICE_NAME"/update/error"
#define TOPIC_GET               "/"PRODUCT_KEY"/"DEVICE_NAME"/get"
#define TOPIC_DATA              "/"PRODUCT_KEY"/"DEVICE_NAME"/data"
#define TOPIC_CMD               "/"PRODUCT_KEY"/"DEVICE_NAME"/cmd"
#define TOPIC_RESP               "/"PRODUCT_KEY"/"DEVICE_NAME"/resp"

#define MSG_LEN_MAX             (2048)
#define MSG_BUF_LEN             (128)
#define DEVICE_MAC_MAXLEN            (16)

static int is_subscribed = 0;
static char mac_str[DEVICE_MAC_MAXLEN] = {0};

static int cnt = 0;
void *gpclient;
static char *msg_buf = NULL, *msg_readbuf = NULL, *user_topic = NULL, *user_topic_resp = NULL;
static char *s_host_name = NULL, *s_username = NULL, *s_password = NULL;

char *mqtt_get_mac_str()
{
    uint8_t mac[BK_MAC_ADDR_LEN] = {0};

    if (0x0 == mac_str[0]) {
        bk_get_mac(mac, MAC_TYPE_BASE);
        HAL_Snprintf(mac_str, sizeof(mac_str), "%02x%02x%02x%02x%02x%02x",
                     mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    }

    return mac_str;
}

char *mqtt_get_host_name() {
    return s_host_name;
}

char *mqtt_get_username() {
    return s_username;
}

char *mqtt_get_password() {
    return s_password;
}

beken_mutex_t g_publish_mutex = NULL;

static void mqtt_publish_data(void *pclient);
int mqtt_client_example(const char *host_name, const char *username,
                        const char *password, const char *topic);

void release_buff() {
    if (NULL != msg_buf) {
        LITE_free(msg_buf);
        msg_buf = NULL;
    }

    if (NULL != msg_readbuf) {
        LITE_free(msg_readbuf);
        msg_readbuf = NULL;
    }

    if (NULL != user_topic) {
        LITE_free(user_topic);
        user_topic = NULL;
    }

    if(NULL != user_topic_resp) {
        LITE_free(user_topic_resp);
        user_topic_resp = NULL;
    }

    if(NULL != s_host_name) {
        LITE_free(s_host_name);
        s_host_name = NULL;
    }

    if(NULL != s_username) {
        LITE_free(s_username);
        s_username = NULL;
    }

    if(NULL != s_password) {
        LITE_free(s_password);
        s_password = NULL;
    }
}

// static void wifi_service_event(void *event, void *priv_data) {
//     // if (event->type != EV_WIFI) {
//     //     return;
//     // }

//     // if (event->code != CODE_WIFI_ON_GOT_IP) {
//     //     return;
//     // }
//     log_info("wifi_service_event!");
//     mqtt_client_example();
// }



static int mqtt_publish_resp_data(void *pclient, const char* buffer, uint32_t len)
{
    int rc = 0;
    char *topic_resp = TOPIC_RESP;
    iotx_mqtt_topic_info_t topic_msg = {0};

    rtos_lock_mutex(&g_publish_mutex);

    /* Initialize topic information */
    topic_msg.qos = IOTX_MQTT_QOS0;
    topic_msg.retain = 0;
    topic_msg.dup = 0;

    topic_msg.payload = (void *)buffer;
    topic_msg.payload_len = len;

    if (NULL != user_topic_resp) {
        topic_resp = user_topic_resp;
    }

    log_info("publish topic(%s).\n", topic_resp);

    rc = IOT_MQTT_Publish(pclient, topic_resp, &topic_msg);
    if (rc < 0) {
        log_info("error occur when publish,rc(%d).\n", rc);
    }
#ifdef MQTT_ID2_CRYPTO
    log_info("packet-id=%u, publish topic msg='0x%02x%02x%02x%02x'...\n",
            (uint32_t)rc,
            buffer[0], buffer[1], buffer[2], buffer[3]);
#else
    log_info("packet-id=%u, publish topic msg=%s.\n", (uint32_t)rc, buffer);
#endif

    rtos_unlock_mutex(&g_publish_mutex);
    return rc;
}

static void mqtt_cmd_msg_handle(void *pcontext, void *pclient, iotx_mqtt_event_msg_pt msg)
{
    iotx_mqtt_topic_info_pt ptopic_info = (iotx_mqtt_topic_info_pt) msg->msg;

    char buffer[MSG_BUF_LEN + 1] = {0};
    char *recv_msg = NULL;

    int resp_len = 0;
    char *mac_str = mqtt_get_mac_str();
    int mac_len = 0;

    // print topic name and topic message
    log_info("----\n");
    log_info("Topic: '%.*s' (Length: %d).\n",
                  ptopic_info->topic_len,
                  ptopic_info->ptopic,
                  ptopic_info->topic_len);
    log_info("Payload: '%.*s' (Length: %d).\n",
                  ptopic_info->payload_len,
                  ptopic_info->payload,
                  ptopic_info->payload_len);
    log_info("----\n");

    recv_msg = os_malloc(ptopic_info->payload_len + 1);
    if (NULL == recv_msg) {
        log_info("os malloc failed.\n");
        return;
    }
    memcpy(recv_msg, ptopic_info->payload, ptopic_info->payload_len);
    recv_msg[ptopic_info->payload_len] = '\0';

#if CONFIG_SHELL_ASYNCLOG
    handle_shell_input2((char *)recv_msg, ptopic_info->payload_len, buffer, MSG_BUF_LEN);
#endif

    resp_len = strlen(buffer);

    cnt++;

    mac_len = os_snprintf(buffer + resp_len, MSG_BUF_LEN - resp_len, "[%s_%ld]", mac_str, cnt);

    mqtt_publish_resp_data(pclient, buffer, resp_len + mac_len);

    os_free(recv_msg);
}

// static void mqtt_service_event(void *event, void *priv_data) {
//     log_info("mqtt_service_event!.\n");
// }

/*
 * Subscribe the topic: IOT_MQTT_Subscribe(pclient, topic, IOTX_MQTT_QOS1, mqtt_cmd_msg_handle, NULL);
 * Subscribe the topic: IOT_MQTT_Subscribe(pclient, TOPIC_CMD, IOTX_MQTT_QOS1, mqtt_cmd_msg_handle, NULL);
 */
static void mqtt_subcribe_topic(void *pclient, const char *topic) {
    int rc = -1;

    if(is_subscribed == 0) {

        if (NULL != topic) {
            /* Subscribe the specific topic */
            rc = IOT_MQTT_Subscribe(pclient, topic, IOTX_MQTT_QOS0, mqtt_cmd_msg_handle, NULL);
            if (rc < 0) {
                // IOT_MQTT_Destroy(&pclient);
                log_info("IOT_MQTT_Subscribe() topic(%s) failed, rc = %d.\n", topic, rc);
            }
        } else {
            /* Subscribe the specific topic */
            rc = IOT_MQTT_Subscribe(pclient, TOPIC_CMD, IOTX_MQTT_QOS0, mqtt_cmd_msg_handle, NULL);
            if (rc < 0) {

                log_info("IOT_MQTT_Subscribe() TOPIC_CMD failed, rc = %d.\n", rc);
            }
        }

        is_subscribed = 1;
    }
}

/*
 * Publish the topic: IOT_MQTT_Publish(pclient, TOPIC_DATA, &topic_msg);
 */
static void mqtt_publish_data(void *pclient) {
    iotx_mqtt_topic_info_t topic_msg;
    char msg_pub[MSG_BUF_LEN] = {0};
    int rc = -1;

    /* Initialize topic information */
    memset(&topic_msg, 0x0, sizeof(iotx_mqtt_topic_info_t));

    topic_msg.qos = IOTX_MQTT_QOS0;
    topic_msg.retain = 0;
    topic_msg.dup = 0;

    /* Generate topic message */
    int msg_len = snprintf(msg_pub, sizeof(msg_pub), "{\"attr_name\":\"temperature\", \"attr_value\":\"%d\"}", cnt);
    if (msg_len < 0) {
        log_info("Error occur! Exit program.\n");
    }

    topic_msg.payload = (void *)msg_pub;
    topic_msg.payload_len = msg_len;

    rc = IOT_MQTT_Publish(pclient, TOPIC_DATA, &topic_msg);
    if (rc < 0) {
        log_info("error occur when publish.\n");
    }
#ifdef MQTT_ID2_CRYPTO
    log_info("packet-id=%u, publish topic msg='0x%02x%02x%02x%02x'...\n",
            (uint32_t)rc,
            msg_pub[0], msg_pub[1], msg_pub[2], msg_pub[3]);
#else
    log_info("packet-id=%u, publish topic msg=%s.\n", (uint32_t)rc, msg_pub);
#endif

}



void event_handle_mqtt(void *pcontext, void *pclient, iotx_mqtt_event_msg_pt msg)
{
    uintptr_t packet_id = (uintptr_t)msg->msg;
    iotx_mqtt_topic_info_pt topic_info = (iotx_mqtt_topic_info_pt)msg->msg;

    switch (msg->event_type) {
        case IOTX_MQTT_EVENT_UNDEF:
            log_info("undefined event occur.\n");
            break;

        case IOTX_MQTT_EVENT_DISCONNECT:
            log_info("MQTT disconnect.\n");
            break;

        case IOTX_MQTT_EVENT_RECONNECT:
            log_info("MQTT reconnect.\n");
            break;

        case IOTX_MQTT_EVENT_SUBCRIBE_SUCCESS:
            log_info("subscribe success, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_SUBCRIBE_TIMEOUT:
            log_info("subscribe wait ack timeout, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_SUBCRIBE_NACK:
            log_info("subscribe nack, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_UNSUBCRIBE_SUCCESS:
            log_info("unsubscribe success, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_UNSUBCRIBE_TIMEOUT:
            log_info("unsubscribe timeout, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_UNSUBCRIBE_NACK:
            log_info("unsubscribe nack, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_PUBLISH_SUCCESS:
            log_info("publish success, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_PUBLISH_TIMEOUT:
            log_info("publish timeout, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_PUBLISH_NACK:
            log_info("publish nack, packet-id=%u.\n", (unsigned int)packet_id);
            break;

        case IOTX_MQTT_EVENT_PUBLISH_RECVEIVED:
            log_info("topic message arrived but without any related handle:\n");
            log_info("    topic=%.*s,\n",
                          topic_info->topic_len,
                          topic_info->ptopic);
            log_info("    topic_msg=%.*s.\n",
                          topic_info->payload_len,
                          topic_info->payload);
            break;

        default:
            log_info("Should NOT arrive here.\n");
            break;
    }
}

/*
 * initialization parameter: mqtt_params
 */
int mqtt_client_example(const char *host_name, const char *username,
                        const char *password, const char *topic)
{
    int rc = 0;
    int topic_len = 0;
    iotx_conn_info_pt pconn_info;
    iotx_mqtt_param_t mqtt_params;

    if (msg_buf != NULL) {
        return rc;
    }

    if(kNoErr != rtos_init_mutex(&g_publish_mutex)){
        log_info("init mutex failed.\n");
        rc = -1;
        return rc;
    }

    do{
        if (NULL != topic) {
            topic_len = strlen(topic);
            if (NULL == (user_topic = (char *)LITE_malloc(topic_len + 1))) {
                log_info("not enough memory.\n");
                rc = -1;
                break;
            }
            memset(user_topic, 0x0, topic_len + 1);
            memcpy(user_topic, topic, topic_len);

            if (NULL == (user_topic_resp = (char *)LITE_malloc(topic_len + 6))) {
                log_info("not enough memory.\n");
                rc = -1;
                break;
            }
            memset(user_topic_resp, 0x0, topic_len + 6);
            os_snprintf(user_topic_resp, topic_len + 6, "%s/%s", user_topic, "resp");
        }

        if(NULL != host_name) {
            int host_name_len = strlen(host_name);
            if (NULL == (s_host_name = (char *)LITE_malloc(host_name_len + 1))) {
                log_info("not enough memory.\n");
                rc = -1;
                break;
            }
            memset(s_host_name, 0x0, host_name_len + 1);
            memcpy(s_host_name, host_name, host_name_len);
        }

        if(NULL != username) {
            int username_len = strlen(username);
            if (NULL == (s_username = (char *)LITE_malloc(strlen(username) + 1))) {
                log_info("not enough memory.\n");
                rc = -1;
                break;
            }
            memset(s_username, 0x0, username_len + 1);
            memcpy(s_username, username, username_len);
        }

        if(NULL != password) {
            int pwd_len = strlen(password);
            if (NULL == (s_password = (char *)LITE_malloc(pwd_len + 1))) {
                log_info("not enough memory.\n");
                rc = -1;
                break;
            }
            memset(s_password, 0x0, pwd_len + 1);
            memcpy(s_password, password, pwd_len);
        }

        if (NULL == (msg_buf = (char *)LITE_malloc(MSG_LEN_MAX))) {
            log_info("not enough memory.\n");
            rc = -1;
            break;
        }

        if (NULL == (msg_readbuf = (char *)LITE_malloc(MSG_LEN_MAX))) {
            log_info("not enough memory.\n");
            rc = -1;
            break;
        }

        /* Device AUTH */
        if (0 != IOT_SetupConnInfo(PRODUCT_KEY, DEVICE_NAME, DEVICE_SECRET, (void **)&pconn_info)) {
            log_info("AUTH request failed!\n");
            rc = -1;
            break;
        }


        /* Initialize MQTT parameter */
        memset(&mqtt_params, 0x0, sizeof(mqtt_params));

        mqtt_params.port = pconn_info->port;
        mqtt_params.host = pconn_info->host_name;
        mqtt_params.client_id = pconn_info->client_id;
        mqtt_params.username = pconn_info->username;
        mqtt_params.password = pconn_info->password;
        mqtt_params.pub_key = pconn_info->pub_key;

        mqtt_params.request_timeout_ms = 3000;
        mqtt_params.clean_session = 0;
        mqtt_params.keepalive_interval_ms = 60000;
        mqtt_params.pread_buf = msg_readbuf;
        mqtt_params.read_buf_size = MSG_LEN_MAX;
        mqtt_params.pwrite_buf = msg_buf;
        mqtt_params.write_buf_size = MSG_LEN_MAX;

        mqtt_params.handle_event.h_fp = event_handle_mqtt;
        mqtt_params.handle_event.pcontext = NULL;


        /* Construct a MQTT client with specify parameter */
        gpclient = IOT_MQTT_Construct(&mqtt_params);
    }while(0);


    if (NULL == gpclient || 0 != rc) {
        log_info("MQTT construct failed.\n");
        rc = -1;
        release_buff();
    } else{
        mqtt_subcribe_topic(gpclient, user_topic);
        mqtt_publish_data(gpclient);
    }

    return rc;
}

// void deinit_mqtt_client(void) {
//     if(NULL != gpclient) {
//         if(NULL != user_topic) {
//             IOT_MQTT_Unsubscribe(gpclient, user_topic);
//         } else {
//             IOT_MQTT_Unsubscribe(gpclient, TOPIC_CMD);
//         }

//         rtos_delay_milliseconds(200);

//         IOT_MQTT_Destroy(&gpclient);
//         gpclient = NULL;

//         release_buff();

//         rtos_deinit_mutex(&g_publish_mutex);
//         g_publish_mutex = NULL;

//         is_subscribed = 0;
//     }
// }

// normal case for mqtt subscribe & publish
void test_mqtt_start(const char *host_name, const char *username,
                     const char *password, const char *topic)
{
    int ret = 0;
    if(NULL == gpclient) {
        ret = mqtt_client_example(host_name, username, password, topic);
        log_info("test_mqtt_start ret: %d.\n", ret);
    } else {
        // deinit_mqtt_client();
    }
}


int mqtt_cmd_msg_send(char *topic, char *msg)
{
    int rc = 0;
    // char *topic_resp = TOPIC_RESP;
    iotx_mqtt_topic_info_t topic_msg = {0};

    if (NULL == gpclient) {
        log_warning("gpclient is null, please start mqtt first.\n");
        return -1;
    }

    if (NULL == topic || NULL == msg) {
        log_warning("invalid para, topic/msg is null.\n");
        return -1;
    }

    rtos_lock_mutex(&g_publish_mutex);

    /* Initialize topic information */
    topic_msg.qos = IOTX_MQTT_QOS0;
    topic_msg.retain = 0;
    topic_msg.dup = 0;

    topic_msg.payload = (void *)msg;
    topic_msg.payload_len = strlen(msg);

    log_info("publish topic(%s).\n", topic);

    rc = IOT_MQTT_Publish(gpclient, topic, &topic_msg);
    if (rc < 0) {
        log_info("error occur when publish,rc(%d).\n", rc);
    }
#ifdef MQTT_ID2_CRYPTO
    log_info("packet-id=%u, publish topic msg='0x%02x%02x%02x%02x'...\n",
            (uint32_t)rc,
            msg[0], msg[1], msg[2], msg[3]);
#else
    log_info("packet-id=%u, publish topic msg=%s.\n", (uint32_t)rc, msg);
#endif

    rtos_unlock_mutex(&g_publish_mutex);
    return rc;
}



// =============================================== myMqtt ========================================================= //

typedef struct{
    cJSON *id;
    cJSON *keywords;
    cJSON *type;
    cJSON *url;
    cJSON *version;
    cJSON *bgMusic;
}mqtt_res_t;

#define ENVIRONMENT_HOST        "dev"   // 开发环境-dev 正式环境-release
#define SUBSCRIBE_TOPIC_PREFIX  "box/" ENVIRONMENT_HOST "/subscribe/yingge001/1.0/" // 订阅主题前缀
#define PUBLISH_TOPIC_PREFIX    "box/" ENVIRONMENT_HOST "/publish/yingge001/1.0/"   // 发布主题前缀
#define SUBSCRIBE_PUBLIC_TOPIC  "box/" ENVIRONMENT_HOST "/subscribe/yingge001/public" // 订阅公共主题

#define ADV_NAME_LEN    32
char adv_name[ADV_NAME_LEN] = {0};// 设备名称

extern bool g_myMqtt_batLevel_publish;// 电量更新请求标志 // MB 20260206
extern uint8_t batVal;// 电量值

// 全局变量用于存储接收到的消息
char g_received_msg[MSG_LEN_MAX] = {0};// 缓冲区
bool g_msg_received = false;// 接收标志

void *myMqtt_client = NULL;
beken_thread_t  myMqtt_thread_hdl = NULL;
beken_semaphore_t myMqtt_sem = NULL;
bool g_myMqtt_wifi_flag = 0;
bool g_myMqtt_runing = false;
bool g_myMqtt_resList_publish = false;// 资源列表请求标志
bool g_myMqtt_init_publish = false;

// 比较函数用于排序
#if CONFIG_EASY_FLASH
static int compare_by_id(const void *a, const void *b) {
    myMqtt_data_t *data_a = (myMqtt_data_t *)a;
    myMqtt_data_t *data_b = (myMqtt_data_t *)b;

    // 空闲项（id=0）排在最后
    if (data_a->id == 0 && data_b->id != 0) return 1;
    if (data_a->id != 0 && data_b->id == 0) return -1;

    // 有效项按ID升序排序
    return data_a->id - data_b->id;
}
#endif

// 发布消息
static int myMqtt_publish_message(void *mqtt_client, const char *topic, const char *payload)
{
    if (mqtt_client == NULL || topic == NULL || payload == NULL) {
        log_err("Invalid publish parameters\n");
        return -1;
    }

    iotx_mqtt_topic_info_t topic_msg = {
        .qos = IOTX_MQTT_QOS0,
        .retain = 0,
        .dup = 0,
        .payload = (void *)payload,
        .payload_len = strlen(payload)
    };
    log_info("%s, %d: Publishing message to: %s\n", __func__, __LINE__, topic);
    log_info("%s, %d: Message content: %s\n", __func__, __LINE__, payload);

    int rc = IOT_MQTT_Publish(mqtt_client, topic, &topic_msg);
    if (rc < 0) {
        log_err("%s, %d: Publish failed: %d\n", __func__, __LINE__, rc);
    } else {
        log_info("%s, %d: Message published successfully: %d\n", __func__, __LINE__, rc);
    }

    return rc;
}

// 处理开机音量控制的消息
static int process_volume_control(cJSON *body) 
{
    // body验证
    if (!cJSON_IsObject(body)) {
        log_err("%s, %d: 'body' is not an object\n", __func__, __LINE__);
        return -1;
    }

    // 获取volume字段并验证
    cJSON *volume_item = cJSON_GetObjectItem(body, "volume");
    if (volume_item == NULL || !cJSON_IsNumber(volume_item)) {
        log_err("%s, %d: Invalid or missing 'volume' field\n", __func__, __LINE__);
        return -1;
    }

    int volume = volume_item->valueint;
    log_info("%s, %d: value - %d\n", __func__, __LINE__, volume);

    // 边界保护
    if (volume < 0) { 
        volume = 0; 
    } else if (volume > 100) { 
        volume = 100; 
    }

    // 线性映射（0-100 映射到 0-11）
    uint32_t mapped_volume = (uint32_t)((volume / 100.0) * 11 + 0.5);
    log_info("%s, %d: mapped value - %u\n", __func__, __LINE__, mapped_volume);

    // 声明外部音量设置
    extern void volume_set(uint32_t vol);
    volume_set(mapped_volume); // 设置音量

    return 0;
}

// 解析json数据
static void myMqtt_parse_json(void) 
{
    log_info("%s, %d\n", __func__, __LINE__);

    mqtt_res_t mqtt_res;

// #if (CONFIG_SYS_CPU1)
#if CONFIG_EASY_FLASH
    uint8_t used[EF_MAX_MYMQTT_DATA_NUM] = {0};
    int current_id = 0;
    char current_version[64] = {0};
    bool found = false; 
#endif
// #endif

    // 1. 检查数据是否为空
    if (!g_msg_received || strlen(g_received_msg) == 0) {
        log_err("%s, %d: No message received or message is empty\n", __func__, __LINE__);
        return;
    }

    // 2. 解析JSON
    cJSON *root = cJSON_Parse(g_received_msg);
    if (root == NULL) {
        log_err("%s, %d: Failed to parse JSON: %s\n", __func__, __LINE__, cJSON_GetErrorPtr());
        return;
    }

    // 3. 获取msgId, body等字段并进行基本验证
    cJSON *msgId = cJSON_GetObjectItem(root, "msgId");
    if (msgId == NULL || !cJSON_IsString(msgId)) {
        log_err("%s, %d: Invalid or missing 'msgId'\n", __func__, __LINE__);
        cJSON_Delete(root);
        return;
    }
    cJSON *body = cJSON_GetObjectItem(root, "body");
    if (body == NULL) {
        log_err("%s, %d: Invalid or missing 'body' array\n", __func__, __LINE__);
        cJSON_Delete(root);
        return;
    }

    // 4. 通过msgId类型进行不同的处理
    log_info("%s, %d: msgId - %s\n", __func__, __LINE__, msgId->valuestring);
    if(!strcmp(msgId->valuestring, "2000101")) {// 配置参数（开机音量控制）
        log_info("%s, %d: %s - Configuration Parameters (Startup Volume Control)\n", __func__, __LINE__, msgId->valuestring);

        if (process_volume_control(body) != 0) {
            cJSON_Delete(root);
            return;
        }

        // // body验证
        // if (!cJSON_IsObject(body)) {
        //     log_err("%s, %d: 'body' is not an object\n", __func__, __LINE__);
        //     cJSON_Delete(root);
        //     return;
        // }

        // // 获取volume字段并验证
        // cJSON *volume_item = cJSON_GetObjectItem(body, "volume");
        // if (volume_item == NULL || !cJSON_IsNumber(volume_item)) {
        //     log_err("%s, %d: Invalid or missing 'volume' field\n", __func__, __LINE__);
        //     cJSON_Delete(root);
        //     return;
        // }

        // int volume = volume_item->valueint;
        // log_info("%s, %d: value - %d\n", __func__, __LINE__, volume);

        // if (volume < 0) { volume = 0; } // 边界保护
        // else if (volume > 100) { volume = 100; }

        // uint32_t mapped_volume = (uint32_t)((volume / 100.0) * 11 + 0.5);// 线性映射
        // log_info("%s, %d: mapped value - %u\n", __func__, __LINE__, mapped_volume);

        // extern void volume_set(uint32_t vol);
        // volume_set(mapped_volume);// 设置音量

    } else if (!strcmp(msgId->valuestring, "2000102")) {// 资源列表
        log_info("%s, %d: %s - Resource List\n", __func__, __LINE__, msgId->valuestring);

        // body验证
        if (!cJSON_IsArray(body)) {
            log_err("%s, %d: 'body' is not an array\n", __func__, __LINE__);
            cJSON_Delete(root);
            return;
        }

        // 读取easyflash中的信息
        myMqtt_easyflash_cmd("read");

        // 获取body数组中的对象数量
        int array_size = cJSON_GetArraySize(body);
        log_info("Found %d items to download\n", array_size);

        // 对比并处理每个对象
        for (int i = 0; i < array_size; i++) 
        {
            cJSON *item = cJSON_GetArrayItem(body, i);
            if (item == NULL) {
                log_err("Failed to get item at index %d\n", i);
                continue;
            }

            // 提取bgMusic, id, keywords, type, url和version字段
            mqtt_res.id = cJSON_GetObjectItem(item, "id");
            mqtt_res.keywords = cJSON_GetObjectItem(item, "keywords");
            mqtt_res.type = cJSON_GetObjectItem(item, "type");
            mqtt_res.url = cJSON_GetObjectItem(item, "url");
            mqtt_res.version = cJSON_GetObjectItem(item, "version");
            mqtt_res.bgMusic = cJSON_GetObjectItem(item, "bgMusic");

            // 定义错误信息缓冲区
            char error_msg[512] = {0};
            int error_count = 0;
            // 检查每个条件并记录错误
            if (mqtt_res.id == NULL) {// id
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "id is NULL; ");
                error_count++;
            } else if (!cJSON_IsNumber(mqtt_res.id)) {
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "id is not a number; ");
                error_count++;
            }
            if (mqtt_res.keywords == NULL) {// keywords
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "keywords is NULL; ");
                error_count++;
            }
            if (mqtt_res.type == NULL) {// type
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "type is NULL; ");
                error_count++;
            } else if (!cJSON_IsNumber(mqtt_res.type)) {
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "type is not a number; ");
                error_count++;
            }
            if (mqtt_res.url == NULL) {// url
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "url is NULL; ");
                error_count++;
            } else if (!cJSON_IsString(mqtt_res.url)) {
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "url is not a string; ");
                error_count++;
            } else if (mqtt_res.url->valuestring == NULL) {
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "url->valuestring is NULL; ");
                error_count++;
            }
            if (mqtt_res.version == NULL) {// version
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "version is NULL; ");
                error_count++;
            } else if (!cJSON_IsString(mqtt_res.version)) {
                snprintf(error_msg + strlen(error_msg), sizeof(error_msg) - strlen(error_msg), "version is not a string; ");
                error_count++;
            }
            if (error_count > 0) {// 如果有错误则输出并进入分支
                log_err("Item %d has invalid value: %s\n", i, error_msg);
                continue;
            }

            // 打印当前信息
            log_info("=============== %d ==============\n", i);
            log_info("id: %d \n", mqtt_res.id->valueint);
            log_info("keywords: %s \n", mqtt_res.keywords->valuestring);
            log_info("type: %d \n", mqtt_res.type->valueint);
            log_info("url: %s \n", mqtt_res.url->valuestring);
            log_info("version: %s \n", mqtt_res.version->valuestring);
            if (mqtt_res.type->valueint == 4) {
                log_info("bgMusic: %s \n", mqtt_res.bgMusic->valuestring);
            }
            log_info("==================================\n");

// #if (CONFIG_SYS_CPU1)
#if CONFIG_EASY_FLASH
            // 对比id和version，决定是否下载
            current_id = mqtt_res.id->valueint;
            strcpy(current_version, mqtt_res.version->valuestring);
            found = false;
            extern void process_downloads_from_msg(mqtt_res_t *res);

            // 1.遍历所有已有ID，查找匹配项
            for(int j = 0; j < EF_MAX_MYMQTT_DATA_NUM; j++) 
            {
                if (g_ef_myMqtt_res[j].id == current_id) {
                    used[j] = 1;  // 标记为在使用
                    found = true; // 标记为找到

                    // 版本不同则下载更新
                    if (strcmp(current_version, g_ef_myMqtt_res[j].version) != 0) {
                        log_info("ID %d version changed, updating...\n", current_id);
                        strncpy(g_ef_myMqtt_res[j].version, current_version, sizeof(g_ef_myMqtt_res[j].version) - 1);
                        g_ef_myMqtt_res[j].version[sizeof(g_ef_myMqtt_res[j].version) - 1] = '\0';

                        // 处理下载
                        // if(mqtt_res.type->valueint == 4) {
                        //     log_info("Processing bgMusic download for ID %d\n", current_id);
                        //     process_downloads_from_msg(mqtt_res.id, mqtt_res.bgMusic);
                        // } else if(mqtt_res.type->valueint == 2) {
                        //     log_info("Processing url download for ID %d\n", current_id);
                        //     process_downloads_from_msg(mqtt_res.id, mqtt_res.url);
                        // } else {
                        //     log_info("No download action for type %d\n", mqtt_res.type->valueint);
                        // }

                        // process_downloads_from_msg(&mqtt_res);
                    } else {
                        log_info("ID %d version unchanged\n", current_id);
                    }
                    break;// 找到匹配项，终止循环
                }
            }

            // 2.遍历完所有已有ID后，若未找到则添加新ID，并下载
            if (!found) 
            {
                log_info("ID %d is new, adding to list\n", current_id);
                for (int k = 0; k < EF_MAX_MYMQTT_DATA_NUM; k++) {
                    if (g_ef_myMqtt_res[k].id == 0) {  // 找到空槽位
                        used[k] = 1;// 标记为在使用
                        g_ef_myMqtt_res[k].id = current_id;
                        strncpy(g_ef_myMqtt_res[k].version, current_version, sizeof(g_ef_myMqtt_res[k].version) - 1);
                        g_ef_myMqtt_res[k].version[sizeof(g_ef_myMqtt_res[k].version) - 1] = '\0';

                        // 处理下载
                        // if(mqtt_res.type->valueint == 4) {
                        //     log_info("Processing bgMusic download for ID %d\n", current_id);
                        //     process_downloads_from_msg(mqtt_res.id, mqtt_res.bgMusic);
                        // } else if(mqtt_res.type->valueint == 2) {
                        //     log_info("Processing url download for ID %d\n", current_id);
                        //     process_downloads_from_msg(mqtt_res.id, mqtt_res.url);
                        // } else {
                        //     log_info("No download action for type %d\n", mqtt_res.type->valueint);
                        // }

                        // process_downloads_from_msg(&mqtt_res);
                        break;
                    }
                }
            }
#endif// CONFIG_EASY_FLASH
// #endif// (CONFIG_SYS_CPU1)
        }

// #if (CONFIG_SYS_CPU1)
#if CONFIG_EASY_FLASH
        log_info("%s, %d \n", __func__, __LINE__);
        extern void process_downloads_from_msg(mqtt_res_t *res);
        process_downloads_from_msg(&mqtt_res);// 下载最后一个资源，测试用

        // 清理不再使用的资源（未被标记的项）
        for (int z = 0; z < EF_MAX_MYMQTT_DATA_NUM; z++) {
            if (!used[z]) {
                if (g_ef_myMqtt_res[z].id != 0) {
                    log_info("ID %d is removed\n", g_ef_myMqtt_res[z].id);
                }
                g_ef_myMqtt_res[z].id = 0;// 标记为空闲，0xFF方便后续重新排序
                memset(g_ef_myMqtt_res[z].version, 0, sizeof(g_ef_myMqtt_res[z].version));
            }
        }

        // 按ID升序排序
        qsort(g_ef_myMqtt_res, EF_MAX_MYMQTT_DATA_NUM, sizeof(myMqtt_data_t), compare_by_id);
        log_info("%s, %d: Resources sorted by ID\n", __func__, __LINE__);

        // 保存更新后的数据到easyflash
        myMqtt_easyflash_cmd("write");
#endif// CONFIG_EASY_FLASH
// #endif// (CONFIG_SYS_CPU1)

    } else if (!strcmp(msgId->valuestring, "2000201")) {// 音量控制（运行过程中单独控制音量）
        log_info("%s, %d: %s - Volume Control (Individually Control Volume During Operation)\n", __func__, __LINE__, msgId->valuestring);
    
        if (process_volume_control(body) != 0) {
            cJSON_Delete(root);
            return;
        }

    } else if (!strcmp(msgId->valuestring, "2000202")) {// 播放控制
        log_info("%s, %d: %s - AVIPlay Control\n", __func__, __LINE__, msgId->valuestring);

        // body验证
        if (!cJSON_IsObject(body)) {
            log_err("%s, %d: 'body' is not an object\n", __func__, __LINE__);
            cJSON_Delete(root);
            return;
        }

        // 获取action和id字段并验证
        cJSON *action_item = cJSON_GetObjectItem(body, "action");
        if (action_item == NULL || !cJSON_IsNumber(action_item)) {
            log_err("%s, %d: Invalid or missing 'action' field\n", __func__, __LINE__);
            cJSON_Delete(root);
            return;
        }
        cJSON *id_item = cJSON_GetObjectItem(body, "id");
        if (id_item == NULL || !cJSON_IsNumber(id_item)) {
            log_err("%s, %d: Invalid or missing 'id' field\n", __func__, __LINE__);
            cJSON_Delete(root);
            return;
        }
        int action = action_item->valueint;
        int id = id_item->valueint;
        log_info("%s, %d: action - %d, id - %d\n", __func__, __LINE__, action, id);

        if(action == 0) {// 0: 停止当前资源播放
            log_info("%s, %d: Stopping current AVI playback\n", __func__, __LINE__);
            media_app_lvgl_ctrl_avi(action);
        } else if(action == 1) {// 1：继续播放当前资源
            log_info("%s, %d: Resuming current AVI playback\n", __func__, __LINE__);
            media_app_lvgl_ctrl_avi(action);
        } else if(action == 2) {// 2：切换播放资源
            log_info("%s, %d: Switching AVI playback to ID %d\n", __func__, __LINE__, id);
            extern uint32_t lvgl_avi_dis_index;
            lvgl_avi_dis_index = id;
            media_app_lvgl_switch_avi(lvgl_avi_dis_index);
        } else {
            log_err("%s, %d: Unknown action: %d\n", __func__, __LINE__, action);
        }

    } else {
        log_err("%s, %d: Unknown msgId: %d\n", __func__, __LINE__, msgId->valueint);
    }


    // 清理JSON资源
    log_info("%s, %d: cJSON_Delete\n", __func__, __LINE__);
    cJSON_Delete(root);
    // 重置接收标志
    g_msg_received = false;
    memset(g_received_msg, 0, sizeof(g_received_msg));
}

// 消息接收回调函数（处理mqtt响应）
static void myMqtt_handler(void *context, void *client, iotx_mqtt_event_msg_t *msg) 
{
    log_info("%s, %d\n", __func__, __LINE__);

    // 区分私有主题和公共主题
    Topic_Type_E topic_type = (Topic_Type_E)context;
    if (topic_type == TOPIC_TYPE_PRIVATE) {
        log_info("%s, %d: Private Topic Message Received\n", __func__, __LINE__);
    } else if (topic_type == TOPIC_TYPE_PUBLIC) {
        log_info("%s, %d: Public Topic Message Received\n", __func__, __LINE__);
    } else {
        log_err("%s, %d: Unknown Topic Type: %d\n", __func__, __LINE__, topic_type);
        return;
    }

    // 1. 参数校验
    if (msg == NULL || msg->msg == NULL) {// 校验msg和msg->msg非NULL
        log_err("%s, %d: invalid msg or msg->msg\n", __func__, __LINE__);
        return;
    }
    if (msg->event_type != IOTX_MQTT_EVENT_PUBLISH_RECVEIVED) {// msg->event_type为IOTX_MQTT_EVENT_PUBLISH_RECVEIVED
        log_err("%s, %d: msg->event_type invalid - %d\n", __func__, __LINE__, msg->event_type);
        return;
    }
    uint32_t msg_addr = (uint32_t)msg->msg;// 校验msg->msg地址对齐性（以32位MCU的4字节对齐为例），若结构体要求4字节对齐，检测地址是否对齐
    if (msg_addr % 4 != 0) {
        log_err("%s, %d: msg->msg address unaligned - 0x%X\n", __func__, __LINE__, msg_addr);
        return;
    }
    iotx_mqtt_topic_info_t *topic_info = (iotx_mqtt_topic_info_t *)msg->msg;// 校验topic_info的关键成员有效性（避免协议栈返回异常值）
    if (topic_info->payload == NULL || topic_info->topic_len > MSG_LEN_MAX || topic_info->payload_len > MSG_LEN_MAX) {
        log_err("%s, %d: invalid topic_info - (topic_len=%d, payload_len=%d)\n",__func__, __LINE__, topic_info->topic_len, topic_info->payload_len);
        return;
    }

    // 2. 拷贝消息
    size_t copy_len = topic_info->payload_len;
    if (copy_len > sizeof(g_received_msg) - 1) {
        copy_len = sizeof(g_received_msg) - 1;
        log_warning("%s, %d: Message truncated to fit buffer\n", __func__, __LINE__);
    }
    memcpy(g_received_msg, topic_info->payload, copy_len);
    g_received_msg[copy_len] = '\0';
    g_msg_received = true;// 消息接收标志置位

    // 3. 打印日志（确保ptopic非NULL）
    if (topic_info->ptopic != NULL) {
        log_info("==== New Message Received ====\n");
        log_info("Topic: %.*s\n", topic_info->topic_len, topic_info->ptopic);
        log_info("Content: %s\n", g_received_msg);
        log_info("QoS: %d\n", topic_info->qos);
        log_info("=============================\n");
    }
}

// MQTT主线程（用于发布和解析数据，判断是否需要下载）
static void myMqtt_topic_handle_thread(void)
{
    log_info("%s, %d\n", __func__, __LINE__);

    int wait_count = 0;
    const int max_wait = 50; // 50 * 100ms = 5s
    char publish_topic[128] = {0};// 发布主题

    snprintf(publish_topic, sizeof(publish_topic) - 1, "%s%s", PUBLISH_TOPIC_PREFIX, "mqttx_5B0808");//adv_name
    char *request_data = malloc(64);
    if(request_data == NULL) {
        log_err("%s, %d: Memory allocation failed for request_data\n", __func__, __LINE__);
        return;
    }

    // 初始化资源列表请求标志（触发首次发布资源列表请求）
    g_myMqtt_resList_publish = true;

    // MQTT服务（发布请求，获取响应，处理响应）
    while (g_myMqtt_runing)
    {
        // 1.持续调用Yield处理MQTT事件 
        IOT_MQTT_Yield(myMqtt_client, 100);  // 每100ms处理一次，无论是否发布消息

        // 2.清空请求数据缓冲区
        memset(request_data, 0, 64);

        // 3.发布电池更新请求
        if(g_myMqtt_batLevel_publish) {
            log_info("%s, %d: Battery level update triggered\n", __func__, __LINE__);
            g_myMqtt_batLevel_publish = false;

            snprintf(request_data, 64, "{\"msgId\": 2000103, \"body\":{\"battery\":%d}}", batVal);
            myMqtt_publish_message(myMqtt_client, publish_topic, request_data);
        }

        // 4.发布资源列表请求
        if (g_myMqtt_resList_publish)
        {
            log_info("%s, %d: Resource list request triggered\n", __func__, __LINE__);
            g_myMqtt_resList_publish = false;
            
            wait_count = 0;
            g_msg_received = false;
            memset(g_received_msg, 0, sizeof(g_received_msg));
            
            snprintf(request_data, 64, "{\"msgId\": 2000102, \"body\": {}}");
            myMqtt_publish_message(myMqtt_client, publish_topic, request_data);
            
            // 等待消息回显（最多等待5秒）
            log_info("%s, %d: Waiting for message response...\n", __func__, __LINE__);
            while (wait_count < max_wait && !g_msg_received) {
                IOT_MQTT_Yield(myMqtt_client, 100);  // Process MQTT every 100ms
                wait_count++;
            }
            if(!g_msg_received) {
                log_err("%s, %d: No message received within 5 seconds\n", __func__, __LINE__);
            }
        }

        // 5.处理响应消息
        if(g_msg_received)
        {
            log_info("%s, %d: Response Data: %s\n", __func__, __LINE__, g_received_msg);
            myMqtt_parse_json();// 解析JSON数据，并对比id和版本号，决定是否下载
            g_msg_received = false;// 重置接收标志，准备下一次接收
        }

        rtos_delay_milliseconds(100);
    }

    // 线程退出前清理资源
    free(request_data);
}

// mqtt启动连接
static void myMqtt_start(void)
{
    log_info("%s, %d: Starting MQTT connection ...\n", __func__, __LINE__);

    // 生成设备名称
    bk_bd_addr_t current_addr = {0}, identity_addr = {0};
    extern void dm_ble_gap_get_identity_addr(uint8_t *addr);
    dm_ble_gap_get_identity_addr(identity_addr);
    os_memcpy(current_addr, identity_addr, sizeof(identity_addr));
    current_addr[5] |= 0xc0;
    current_addr[0]++;
    snprintf((char *)(adv_name), sizeof(adv_name) - 1, "mqttx_%02X%02X%02X", current_addr[2], current_addr[1], current_addr[0]);
    log_info("%s, %d: adv name %s \n", __func__, __LINE__, adv_name);

    // os_memcpy(adv_name, "mqttx_5b67b6e6", sizeof("mqttx_5b67b6e6"));// 测试固定名称，出货使用动态名称
    // log_info("%s, %d: adv name %s \n", __func__, __LINE__, adv_name);

    // 1. 初始化MQTT参数
    iotx_mqtt_param_t mqtt_params = {
        .host = "app.weilaiyl.cn",
        .port = 1883,
        .client_id = malloc(ADV_NAME_LEN),  // 先置NULL，不指向只读常量
        .username = "yingge001",
        .password = "iot123456",
        .pub_key = NULL,
        .clean_session = 1,
        .request_timeout_ms = 2000,
        .keepalive_interval_ms = 60000,
        .pwrite_buf = malloc(MSG_LEN_MAX),  // 分配写缓冲区
        .write_buf_size = MSG_LEN_MAX,
        .pread_buf = malloc(MSG_LEN_MAX),   // 分配读缓冲区
        .read_buf_size = MSG_LEN_MAX,
        .handle_event = {
            .h_fp = NULL,  // Not using global event handler
            .pcontext = NULL
        }
    };

    // 验证缓冲区分配
    if (!mqtt_params.pwrite_buf || !mqtt_params.pread_buf) {
        log_err("Memory allocation failed!\n");
        if (mqtt_params.client_id)  free(mqtt_params.client_id);
        if (mqtt_params.pwrite_buf) free(mqtt_params.pwrite_buf);
        if (mqtt_params.pread_buf)  free(mqtt_params.pread_buf);
        return;
    }

    strcpy(mqtt_params.client_id, adv_name);// 使用生成的设备名称作为client_id
    log_info("%s, %d: mqtt_params.client_id %s \n", __func__, __LINE__, adv_name);

    // 2. 创建MQTT客户端
    myMqtt_client = IOT_MQTT_Construct(&mqtt_params);
    if (!myMqtt_client) {
        log_err("MQTT client creation failed\n");
        free(mqtt_params.client_id);
        free(mqtt_params.pwrite_buf);
        free(mqtt_params.pread_buf);
        return;
    }
    log_info("%s, %d: MQTT client created successfully\n", __func__, __LINE__);
    g_myMqtt_runing = true;// mqtt运行标志置位

    // 启动MQTT线程
    bk_err_t ret = rtos_create_thread(&myMqtt_thread_hdl,
                             8,
                             "myMqtt",
                             (beken_thread_function_t)myMqtt_topic_handle_thread,
                             4 * 1024,
                             NULL);
    if (ret != kNoErr)
    {
        log_err("%s, %d, create myMqtt_topic_handle_thread fail, ret:%d\n", __func__, __LINE__, ret);
        myMqtt_thread_hdl = NULL;
    }
    log_info("%s, %d: create myMqtt_topic_handle_thread complete\n", __func__, __LINE__);

    // 3. 订阅私有主题 // "box/dev/subscribe/yingge001/1.0/mqttx_5B0808"
    static char subscribe_topic[128] = {0};// 使用静态缓冲区（避免栈变量销毁问题）
    snprintf(subscribe_topic, sizeof(subscribe_topic) - 1, "%s%s", SUBSCRIBE_TOPIC_PREFIX, adv_name);
    int rc = IOT_MQTT_Subscribe(myMqtt_client, subscribe_topic, IOTX_MQTT_QOS0, myMqtt_handler, (void *)TOPIC_TYPE_PRIVATE);
    if (rc < 0) {
        log_err("%s, %d: Topic subscription failed: %d", __func__, __LINE__, rc);
        IOT_MQTT_Destroy(&myMqtt_client);
        free(mqtt_params.client_id);
        free(mqtt_params.pwrite_buf);
        free(mqtt_params.pread_buf);
        return;
    }
    log_info("%s, %d: Subscribed to private topic: %s\n", __func__, __LINE__, subscribe_topic);

    // 4. 订阅公共主题 
    rc = IOT_MQTT_Subscribe(myMqtt_client, SUBSCRIBE_PUBLIC_TOPIC, IOTX_MQTT_QOS0, myMqtt_handler, (void *)TOPIC_TYPE_PUBLIC);
    if (rc < 0) {
        log_err("%s, %d: Public topic subscription failed: %d", __func__, __LINE__, rc);
        IOT_MQTT_Unsubscribe(myMqtt_client, subscribe_topic);// 先取消已订阅的私有主题
        IOT_MQTT_Destroy(&myMqtt_client);
        free(mqtt_params.client_id);
        free(mqtt_params.pwrite_buf);
        free(mqtt_params.pread_buf);
        return;
    }
    log_info("%s, %d: Subscribed to public topic: %s\n", __func__, __LINE__, SUBSCRIBE_PUBLIC_TOPIC);

    // 6. 清理资源
    // IOT_MQTT_Unsubscribe(myMqtt_client, subscribe_topic);
    // IOT_MQTT_Unsubscribe(myMqtt_client, SUBSCRIBE_PUBLIC_TOPIC);
    // IOT_MQTT_Destroy(&myMqtt_client);
    // free(mqtt_params.client_id);
    // free(mqtt_params.pwrite_buf);
    // free(mqtt_params.pread_buf);

    log_info("%s, %d: MQTT connection started successfully!\n", __func__, __LINE__);
}

static int myMqtt_wifi_event_cb(void *arg, event_module_t event_module, int event_id, void *event_data)
{
    wifi_event_sta_disconnected_t *sta_disconnected;
    wifi_event_sta_connected_t *sta_connected;

    switch (event_id)
    {
    case EVENT_WIFI_STA_CONNECTED:
        sta_connected = (wifi_event_sta_connected_t *)event_data;
        log_info("BK STA connected %s\n", sta_connected->ssid);
        g_myMqtt_wifi_flag = true;
        break;

    case EVENT_WIFI_STA_DISCONNECTED:
        sta_disconnected = (wifi_event_sta_disconnected_t *)event_data;
        log_info("BK STA disconnected, reason(%d)\n", sta_disconnected->disconnect_reason);
        g_myMqtt_wifi_flag = false;
        break;

    default:
        log_info("rx event <%d %d>\n", event_module, event_id);
        break;
    }

    return BK_OK;
}

static int myMqtt_netif_event_cb(void *arg, event_module_t event_module, int event_id, void *event_data)
{
    netif_event_got_ip4_t *got_ip;

    switch (event_id)
    {
    case EVENT_NETIF_GOT_IP4:
        got_ip = (netif_event_got_ip4_t *)event_data;
        log_info("myMqtt-netif_idx %d\r got ip\n", got_ip->netif_if);
        myMqtt_start();// MQTT服务启动
        break;
        
    default:
        log_info("myMqtt-rx event <%d %d>\n", event_module, event_id);
        break;
    }

    return BK_OK;
}

// mqtt服务初始化
bk_err_t myMqtt_service_init(void)
{
    log_info("%s, %d, myMqtt init start\n", __func__, __LINE__);

    // ret = rtos_init_semaphore(&myMqtt_sem, 1);
    // if (ret != BK_OK)
    // {
    //     log_err("%s, %d, create semaphore fail\n", __func__, __LINE__);
    //     return BK_FAIL;
    // }
    // rtos_get_semaphore(&myMqtt_sem, BEKEN_NEVER_TIMEOUT);// 等待信号量（等待配网成功）

    // mqtt联网回调注册
    bk_event_register_cb(EVENT_MOD_WIFI, EVENT_ID_ALL, myMqtt_wifi_event_cb, NULL);
    bk_event_register_cb(EVENT_MOD_NETIF, EVENT_ID_ALL, myMqtt_netif_event_cb, NULL);

    // int fd = bk_vfs_open("/res_list.txt", O_RDWR);
    // if (fd < 0) {
    //     log_err("%s, %d: file_content malloc failed: %d", __func__, __LINE__, fd);
    // }
    // log_info("%s, %d, file_content malloc success: %d\n", __func__, __LINE__, fd);

    // 初始化完成
    log_info("%s, %d, myMqtt init end\n", __func__, __LINE__);
    return BK_OK;

// fail:
//     if (myMqtt_sem)
//     {
//         rtos_deinit_semaphore(&myMqtt_sem);
//         myMqtt_sem = NULL;
//     }

//     log_info("%s, %d\n", __func__, __LINE__);
//     return BK_FAIL;
}






