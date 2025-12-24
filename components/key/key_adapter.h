/*
 * @Author: MB 790220273@qq.com
 * @Date: 2025-07-28 18:24:52
 * @LastEditors: MB 790220273@qq.com
 * @LastEditTime: 2025-09-26 15:33:58
 * @FilePath: /bk_aidk/bk_avdk/bk_idk/components/key/key_adapter.h
 * @Description: 这是默认设置,请设置`customMade`, 打开koroFileHeader查看配置 进行设置: https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE
 */
/*************************************************************
 *
 * This is a part of the key Framework Library.
 * Copyright (C) 2021 Agora IO
 * All rights reserved.
 *
 *************************************************************/
#ifndef __KEY_ADAPTER_H__
#define __KEY_ADAPTER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <driver/hal/hal_gpio_types.h>

// #define KEY_GPIO_13   GPIO_13
// #define KEY_GPIO_12   GPIO_12
// #define KEY_GPIO_8    GPIO_8

#define KEY_GPIO_28   GPIO_28   // VOLUME_DOWN  KEY1
#define KEY_GPIO_29   GPIO_29   // VOLUME_UP    KEY2
#define KEY_GPIO_33   GPIO_33   // NEXT_VIDEO   KEY3
#define KEY_GPIO_34   GPIO_34   // PREV_VIDEO   KEY4
#define KEY_GPIO_12   GPIO_12   // POWER_ON     KEY5

#define LONG_RRESS_TIMR 3000  //long press wake up time

typedef enum {
    EVENT_NONE = 0,
    VOLUME_UP,
    VOLUME_DOWN,
    SHUT_DOWN,
    POWER_ON,
    IR_MODE_SWITCH,	//image recognition mode switch
    CONFIG_NETWORK,
    BRIGHTNESS_ADD,
    AI_AGENT_CONFIG,
    FACTORY_RESET,
    AUDIO_BUF_APPEND,
    AUDIO_BUF_COMMIT,

    NEXT_VIDEO,// MB 20250909
    PREV_VIDEO,
    PLAY_MODE_SWITCH,
} key_event_t;

typedef enum{
    SHORT_PRESS = 0,
    DOUBLE_PRESS = 1,
    LONG_PRESS =2,
    LONG_PRESS_UP =3
} key_action_t;

typedef struct {
    uint8_t gpio_id;
    uint8_t active_level;
    key_event_t short_event;   // 短按对应业务事件
    key_event_t double_event;  // 双按对应业务事件
    key_event_t long_event;    // 长按对应业务事件
    key_event_t long_press_up_event;      //长按松手对应业务事件
} KeyConfig_t;

typedef struct
{
    uint8_t gpio_id;
    key_action_t action;
} KeyEventMsg_t;

typedef void (*key_handler_t)(key_event_t event);


// 初始化驱动
void bk_key_driver_init(KeyConfig_t* configs, uint8_t num_keys);

void bk_key_driver_deinit(KeyConfig_t* configs, uint8_t num_keys);
// 注册全局事件处理器（业务层实现）
void register_event_handler(key_handler_t handler);


#ifdef __cplusplus
}
#endif
#endif 