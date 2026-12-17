#![forbid(unsafe_code)]

/// Size one packed YUY2 frame slot before starting a session.
/// 启动会话前计算单个紧密排列的 YUY2 帧槽大小。
pub fn yuy2_slot_bytes(width: u16, height: u16) -> Option<u32> {
    uvc_core::yuy2_frame_bytes(width, height)
}
