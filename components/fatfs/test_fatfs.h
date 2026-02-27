/*
 * @Author: MB 790220273@qq.com
 * @Date: 2025-12-24 17:24:29
 * @LastEditors: MB 790220273@qq.com
 * @LastEditTime: 2026-02-26 15:41:25
 * @FilePath: /bk_aidk/bk_avdk/bk_idk/components/fatfs/test_fatfs.h
 * @Description: 这是默认设置,请设置`customMade`, 打开koroFileHeader查看配置 进行设置: https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE
 */
/*************************************************************
 * @file        test_fatfs.h
 * @brief       Header file of test_fatfs.c
 * @author      GuWenFu
 * @version     V1.0
 * @date        2016-09-29
 * @par
 * @attention
 *
 * @history     2016-09-29 gwf    create this file
 */

#ifndef __TEST_FATFS_H__

#define __TEST_FATFS_H__


#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */


#include "diskio.h"

extern void test_mount(DISK_NUMBER number);
extern void test_unmount(DISK_NUMBER number);
extern void test_getfree(DISK_NUMBER number);
extern void scan_file_system(DISK_NUMBER number);
extern void test_fatfs(DISK_NUMBER number);
extern void test_fatfs_format(DISK_NUMBER number);
extern void test_fatfs_read(DISK_NUMBER number, char *filename, uint64_t len);
extern void test_fatfs_append_write(DISK_NUMBER number, char *filename, char *content, uint32_t len);
extern void test_fatfs_dump(DISK_NUMBER number, char *filename, uint32_t start_addr, uint32_t dump_len);
extern void test_fatfs_auto_test(DISK_NUMBER number, char *filename, uint32_t len, uint32_t test_count, uint32_t start_addr);
extern void test_fatfs_concurrency(DISK_NUMBER number, uint32_t task_count, uint32_t file_size);

extern int fatfs_ipc_callback(uint8_t *data, uint32_t size, void *param);

#ifdef __cplusplus
}
#endif  /* __cplusplus */


#endif      /* __TEST_FATFS_H__ */
