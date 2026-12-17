#![forbid(unsafe_code)]

/// Byte count for tightly packed YUY2, with two pixels per four-byte group.
/// 紧密排列的 YUY2 帧字节数，每两个像素共用四字节。
pub fn yuy2_frame_bytes(width: u16, height: u16) -> Option<u32> {
    if width == 0 || width % 2 != 0 || height == 0 {
        return None;
    }
    (u32::from(width) * u32::from(height)).checked_mul(2)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn packed_pairs() {
        assert_eq!(yuy2_frame_bytes(2, 1), Some(4));
        assert_eq!(yuy2_frame_bytes(1920, 1080), Some(4_147_200));
    }

    #[test]
    fn invalid_or_oversized() {
        for (w, h) in [(0, 1), (2, 0), (3, 1), (65534, 65535)] {
            assert_eq!(yuy2_frame_bytes(w, h), None);
        }
    }
}
