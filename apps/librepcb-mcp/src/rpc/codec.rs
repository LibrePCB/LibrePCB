//! MessagePack stream framing (see `dev/doxygen/pages/rpc_interface.md`).
//!
//! Messages are msgpack values decoded directly from the stream, without
//! length prefix. Deliberately duplicated from the server implementation in
//! `rust-core` (this application must not depend on it).

use std::io::{self, BufRead, Read};

use rmpv::Value;

/// Maximum accepted size of a single message (32 MiB).
pub const MAX_MESSAGE_SIZE: usize = 32 * 1024 * 1024;

/// Read a single message from `reader`.
///
/// Returns `Ok(None)` on a clean EOF between messages, and an error on
/// invalid, truncated or too large messages (the stream is broken then).
pub fn read_message(reader: &mut impl BufRead) -> io::Result<Option<Value>> {
  if reader.fill_buf()?.is_empty() {
    return Ok(None);
  }
  let mut counting = CountingReader {
    inner: reader,
    consumed: 0,
  };
  rmpv::decode::read_value(&mut counting)
    .map(Some)
    .map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e.to_string()))
}

/// Encode a message to bytes.
pub fn encode_message(value: &Value) -> Vec<u8> {
  let mut buffer = Vec::new();
  // Writing into a Vec cannot fail.
  let _ = rmpv::encode::write_value(&mut buffer, value);
  buffer
}

/// A reader which errors once more than [MAX_MESSAGE_SIZE] bytes were
/// consumed for a single message.
struct CountingReader<'a, R: BufRead + ?Sized> {
  /// The underlying reader.
  inner: &'a mut R,
  /// Bytes consumed so far.
  consumed: usize,
}

impl<R: BufRead + ?Sized> Read for CountingReader<'_, R> {
  fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
    let available = self.inner.fill_buf()?;
    let n = buf.len().min(available.len());
    buf[..n].copy_from_slice(&available[..n]);
    self.inner.consume(n);
    self.consumed += n;
    if self.consumed > MAX_MESSAGE_SIZE {
      return Err(io::Error::new(
        io::ErrorKind::InvalidData,
        "message exceeds the maximum size",
      ));
    }
    Ok(n)
  }
}

#[cfg(test)]
mod tests {
  use super::*;
  use std::io::Cursor;

  #[test]
  fn test_roundtrip() {
    let value = Value::Array(vec![
      Value::from(0),
      Value::from(1),
      Value::from("Foo/bar"),
      Value::Map(vec![(Value::from("a"), Value::Binary(vec![1, 2]))]),
    ]);
    let mut cursor = Cursor::new(encode_message(&value));
    assert_eq!(read_message(&mut cursor).unwrap(), Some(value));
    assert_eq!(read_message(&mut cursor).unwrap(), None);
  }

  #[test]
  fn test_truncated() {
    let bytes = encode_message(&Value::from("hello world"));
    let mut cursor = Cursor::new(bytes[..4].to_vec());
    assert!(read_message(&mut cursor).is_err());
  }

  #[test]
  fn test_max_size() {
    // A bin32 value has a 5 bytes header, so this message has exactly
    // MAX_MESSAGE_SIZE bytes and is still accepted.
    let value = Value::Binary(vec![0; MAX_MESSAGE_SIZE - 5]);
    let bytes = encode_message(&value);
    assert_eq!(bytes.len(), MAX_MESSAGE_SIZE);
    let mut cursor = Cursor::new(bytes);
    assert_eq!(read_message(&mut cursor).unwrap(), Some(value));

    // One byte more is rejected by the size limit (not due to EOF since
    // the message is complete).
    let value = Value::Binary(vec![0; MAX_MESSAGE_SIZE - 4]);
    let bytes = encode_message(&value);
    assert_eq!(bytes.len(), MAX_MESSAGE_SIZE + 1);
    let mut cursor = Cursor::new(bytes);
    let err = read_message(&mut cursor).unwrap_err();
    assert!(err.to_string().contains("maximum size"), "{err}");
  }
}
