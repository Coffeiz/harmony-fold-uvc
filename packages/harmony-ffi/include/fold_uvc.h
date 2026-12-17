#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Packed YUY2 bytes per slot, or zero on invalid input or overflow.
// 紧密排列的 YUY2 帧槽字节数，输入无效或溢出时返回零。
uint32_t fold_uvc_yuy2_slot_bytes(uint16_t width, uint16_t height);

#ifdef __cplusplus
}
#endif
