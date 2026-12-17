//! Minimal base64 encoder (for images in tool results).

/// The base64 alphabet.
const CHARS: &[u8; 64] =
  b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/// Encode bytes as standard base64 (with padding).
pub fn encode(data: &[u8]) -> String {
  let mut out = String::with_capacity(data.len().div_ceil(3) * 4);
  for chunk in data.chunks(3) {
    let b = [
      chunk[0],
      *chunk.get(1).unwrap_or(&0),
      *chunk.get(2).unwrap_or(&0),
    ];
    let n = (u32::from(b[0]) << 16) | (u32::from(b[1]) << 8) | u32::from(b[2]);
    for i in 0..4 {
      if i <= chunk.len() {
        out.push(CHARS[((n >> (18 - 6 * i)) & 63) as usize] as char);
      } else {
        out.push('=');
      }
    }
  }
  out
}

#[cfg(test)]
mod tests {
  #[test]
  fn test_encode() {
    assert_eq!(super::encode(b""), "");
    assert_eq!(super::encode(b"f"), "Zg==");
    assert_eq!(super::encode(b"fo"), "Zm8="); // notypo
    assert_eq!(super::encode(b"foo"), "Zm9v");
    assert_eq!(super::encode(b"foobar"), "Zm9vYmFy");
  }
}
