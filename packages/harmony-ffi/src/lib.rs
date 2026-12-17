#![deny(unsafe_op_in_unsafe_fn)]

/// Return the slot size in bytes, or zero for invalid dimensions or overflow.
/// 返回帧槽字节数，尺寸无效或溢出时返回零。
// SAFETY: One definition of this project-prefixed symbol, with a fixed C signature.
// 安全前提为项目专属符号只有一个定义，并与 C 头文件签名一致。
#[unsafe(no_mangle)]
pub extern "C" fn fold_uvc_yuy2_slot_bytes(width: u16, height: u16) -> u32 {
    engine::yuy2_slot_bytes(width, height).unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn abi_preserves_sizes_and_maps_errors_to_zero() {
        assert_eq!(fold_uvc_yuy2_slot_bytes(1280, 720), 1_843_200);
        assert_eq!(fold_uvc_yuy2_slot_bytes(1, 720), 0);
    }
}
