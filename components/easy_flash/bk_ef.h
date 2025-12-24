/*
 * @Author: MB 790220273@qq.com
 * @Date: 2025-09-09 11:00:19
 * @LastEditors: MB 790220273@qq.com
 * @LastEditTime: 2025-10-27 16:28:00
 * @FilePath: /bk_aidk/bk_avdk/bk_idk/components/easy_flash/bk_ef.h
 * @Description: 这是默认设置,请设置`customMade`, 打开koroFileHeader查看配置 进行设置: https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE
 */
#ifndef _BK_EASY_FLASH_H_
#define _BK_EASY_FLASH_H_

#include "easyflash.h"

#if CONFIG_EASY_FLASH

#define EF_KEY_MYMQTT_RES        "mymqtt_res"
#define EF_MAX_MYMQTT_DATA_NUM   32
typedef struct{
    int id;
    char version[32];
}myMqtt_data_t;
extern myMqtt_data_t g_ef_myMqtt_res[EF_MAX_MYMQTT_DATA_NUM];

#if !CONFIG_EASY_FLASH_V4
#error "you shold config CONFIG_EASY_FLASH_V4"
#endif

#if CONFIG_EASY_FLASH_V4
//!!!new api, Strongly recommended to use
EfErrCode bk_set_env_enhance(const char *key, const void *value, int value_len);
int bk_get_env_enhance(const char *key, void *value, int value_len);
#endif

EfErrCode bk_save_env(void);
char *bk_get_env(const char *key);
EfErrCode bk_set_env(const char *key, const char *value);
EfErrCode bk_set_buf_env(const char *key, const char *buf, int len);
EfErrCode bk_get_buf_env(const char *key, const char *buf, int len);

void myMqtt_easyflash_cmd(char *cmd);
#endif // CONFIG_EASY_FLASH

#endif // _BK_EASY_FLASH_H_
// eof

