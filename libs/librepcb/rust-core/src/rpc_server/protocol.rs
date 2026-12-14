//! Message envelope for the RPC server.
//!
//! The protocol is a custom, MessagePack-RPC-inspired design, see Doxygen
//! documentation for details. This module implements the classification of
//! incoming messages and the serialization of outgoing messages. It does not
//! do any framing (see [codec]) and it does not validate the message *content*
//! (e.g. the structure of `params`), which is up to the command handlers.

use super::rpc_api::RpcErrorCode;
use rmpv::Value;

/// The message type of a request (both directions).
const MESSAGE_TYPE_REQUEST: i64 = 0;
/// The message type of a response (both directions).
const MESSAGE_TYPE_RESPONSE: i64 = 1;
/// The message type of a notification (callee → caller).
const MESSAGE_TYPE_NOTIFICATION: i64 = 2;
/// The message type of a cancel request (caller → callee).
const MESSAGE_TYPE_CANCEL: i64 = 3;

/// An RPC error, as sent in a response.
#[derive(Debug)]
pub struct RpcError {
  /// Numeric error code (see [ErrorCode]).
  code: RpcErrorCode,
  /// Human-readable error message.
  message: String,
  /// Optional additional data, e.g. error details.
  data: Option<Value>,
}

impl RpcError {
  /// Create an error with a code.
  pub fn new(code: RpcErrorCode) -> Self {
    Self {
      code,
      message: format!("{}.", code.message()),
      data: None,
    }
  }

  /// Append an application-specific message to the error. The message sent
  /// on the wire is the generic message of the error code, followed by
  /// the custom message (if non-empty), separated by a colon.
  pub fn with_message(mut self, message: &str) -> Self {
    if !message.is_empty() {
      self.message = format!("{}: {message}", self.code.message());
    }
    self
  }

  /// Attach additional data to the error.
  pub fn with_data(mut self, data: Value) -> Self {
    self.data = Some(data);
    self
  }

  /// Get the error code.
  pub fn code(&self) -> RpcErrorCode {
    self.code
  }

  /// Get the error message.
  pub fn message(&self) -> &str {
    &self.message
  }

  /// Get the response payload, i.e. a map with the message (plus optional
  /// data). The error code is not part of it, since it is sent as the
  /// status of the response.
  pub fn to_payload(&self) -> Value {
    let mut values =
      vec![(Value::from("message"), Value::from(self.message.as_str()))];
    if let Some(data) = &self.data {
      values.push((Value::from("data"), data.clone()));
    }
    Value::Map(values)
  }
}

/// A received RPC message, classified by its envelope.
#[derive(Debug)]
pub enum RpcRxMessage {
  /// A request: `[0, msgid, method, params]`.
  Request {
    /// The request ID. The value `0` means that no response is desired.
    msgid: u32,
    /// The method name, e.g. "Project/list".
    method: String,
    /// The params (a map, possibly empty).
    params: Value,
  },
  /// A cancel request: `[3, msgid]`.
  Cancel {
    /// The ID of the request to cancel.
    msgid: u32,
  },
  /// A message to be ignored: A message type which is not handled in this
  /// direction (1 and 2, until the server sends requests), or an unknown
  /// message type (forward compatibility).
  Ignored,
  /// A message which doesn't conform to the envelope (e.g. the method is
  /// not a string, the params are not a map or the msgid is not a valid
  /// u32). The stream is still in sync, so the connection stays open.
  Invalid {
    /// The request ID, if one could be extracted.
    msgid: Option<u32>,
  },
}

/// Parse a received message (which was already decoded as msgpack).
///
/// The envelope must be an array whose first element is an integer message
/// type, the msgid must fit into u32, the method (for requests) must be a
/// string and the params must be a map or nil (normalized to an empty map).
pub fn parse_message(value: &Value) -> RpcRxMessage {
  let items = match value {
    Value::Array(items) if !items.is_empty() => items,
    _ => return RpcRxMessage::Invalid { msgid: None },
  };
  let msg_type = match items.first().and_then(Value::as_i64) {
    Some(msg_type) => msg_type,
    None => return RpcRxMessage::Invalid { msgid: None },
  };
  let extract_msgid = || -> Option<u32> {
    let msgid = items.get(1)?.as_u64()?;
    u32::try_from(msgid).ok()
  };
  match msg_type {
    MESSAGE_TYPE_REQUEST => {
      let msgid = match extract_msgid() {
        Some(msgid) => msgid,
        _ => return RpcRxMessage::Invalid { msgid: None },
      };
      let method = match items.get(2).and_then(Value::as_str) {
        Some(method) => method.to_string(),
        None => return RpcRxMessage::Invalid { msgid: Some(msgid) },
      };
      let params = match items.get(3) {
        Some(Value::Nil) => Value::Map(Vec::new()),
        Some(value @ Value::Map(_)) => value.clone(),
        _ => return RpcRxMessage::Invalid { msgid: Some(msgid) },
      };
      RpcRxMessage::Request {
        msgid,
        method,
        params,
      }
    }
    MESSAGE_TYPE_CANCEL => match extract_msgid() {
      Some(msgid) if msgid > 0 => RpcRxMessage::Cancel { msgid },
      _ => RpcRxMessage::Invalid { msgid: None },
    },
    _ => RpcRxMessage::Ignored,
  }
}

/// Serialize a response: `[1, msgid, status, payload]`.
pub fn build_response(msgid: u32, status: u32, payload: &Value) -> Value {
  Value::Array(vec![
    Value::from(MESSAGE_TYPE_RESPONSE),
    Value::from(msgid),
    Value::from(status),
    payload.clone(),
  ])
}

/// Serialize a notification: `[2, msgid, payload]`.
pub fn build_notification(msgid: u32, payload: &Value) -> Value {
  Value::Array(vec![
    Value::from(MESSAGE_TYPE_NOTIFICATION),
    Value::from(msgid),
    payload.clone(),
  ])
}

#[cfg(test)]
mod tests {
  use super::*;

  /// Get a field of a map value (msgpack maps are ordered lists of pairs,
  /// not lookup structures, so we search linearly — like a decoder which
  /// doesn't know the key order).
  fn field<'a>(value: &'a Value, key: &str) -> Option<&'a Value> {
    let pairs = value.as_map()?;
    pairs
      .iter()
      .find(|(k, _)| k.as_str() == Some(key))
      .map(|(_, v)| v)
  }

  #[test]
  fn test_classify_request() {
    let value = Value::Array(vec![
      Value::from(0),
      Value::from(42u32),
      Value::from("Project/list"),
      Value::Map(vec![(Value::from("x"), Value::from(1))]),
    ]);
    match parse_message(&value) {
      RpcRxMessage::Request {
        msgid,
        method,
        params,
      } => {
        assert_eq!(msgid, 42);
        assert_eq!(method, "Project/list");
        assert_eq!(field(&params, "x"), Some(&Value::from(1)));
      }
      _ => panic!("expected a request"),
    }
  }

  #[test]
  fn test_classify_request_with_nil_params() {
    let value = Value::Array(vec![
      Value::from(0),
      Value::from(1),
      Value::from("Project/list"),
      Value::Nil,
    ]);
    match parse_message(&value) {
      RpcRxMessage::Request { params, .. } => {
        assert_eq!(params, Value::Map(Vec::new())); // Normalized to empty map.
      }
      _ => panic!("expected a request"),
    }
  }

  #[test]
  fn test_classify_cancel() {
    let value = Value::Array(vec![Value::from(3), Value::from(7)]);
    match parse_message(&value) {
      RpcRxMessage::Cancel { msgid } => assert_eq!(msgid, 7),
      _ => panic!("expected a cancel"),
    }
  }

  #[test]
  fn test_classify_ignored() {
    // Types which cannot be handled in this direction (client sent a
    // response / request-scoped message; until the protocol actually
    // uses both directions):
    for msg_type in [1, 2] {
      let value = Value::Array(vec![Value::from(msg_type), Value::from(1)]);
      assert!(matches!(parse_message(&value), RpcRxMessage::Ignored));
    }
    // Unknown message types are ignored, too (forward compatibility).
    let value = Value::Array(vec![Value::from(99), Value::from(1)]);
    assert!(matches!(parse_message(&value), RpcRxMessage::Ignored));
  }

  #[test]
  fn test_classify_invalid() {
    // Not an array.
    assert!(matches!(
      parse_message(&Value::from(42)),
      RpcRxMessage::Invalid { msgid: None }
    ));
    // Empty array.
    assert!(matches!(
      parse_message(&Value::Array(Vec::new())),
      RpcRxMessage::Invalid { msgid: None }
    ));
    // Message type not an integer.
    assert!(matches!(
      parse_message(&Value::Array(vec![Value::from("0")])),
      RpcRxMessage::Invalid { msgid: None }
    ));
    // Request with an invalid msgid (u64 > u32::MAX).
    let value = Value::Array(vec![
      Value::from(0),
      Value::from(u32::MAX as u64 + 1),
      Value::from("m"),
      Value::Nil,
    ]);
    assert!(matches!(
      parse_message(&value),
      RpcRxMessage::Invalid { msgid: None }
    ));
    // Request with a non-string method, but the msgid is echoed.
    let value =
      Value::Array(vec![Value::from(0), Value::from(9), Value::from(42)]);
    assert!(matches!(
      parse_message(&value),
      RpcRxMessage::Invalid { msgid: Some(9) }
    ));
    // Request with non-map params.
    let value = Value::Array(vec![
      Value::from(0),
      Value::from(9),
      Value::from("m"),
      Value::from("params"),
    ]);
    assert!(matches!(
      parse_message(&value),
      RpcRxMessage::Invalid { msgid: Some(9) }
    ));
  }

  #[test]
  fn test_error_to_payload() {
    let error = RpcError::new(RpcErrorCode::CommandFailed).with_message("boom");
    let value = error.to_payload();
    assert_eq!(field(&value, "code"), None); // Sent as the status instead.
    assert_eq!(
      field(&value, "message"),
      Some(&Value::from("Command failed: boom"))
    );
    assert_eq!(field(&value, "data"), None);
    let error = error.with_data(Value::from(7));
    let value = error.to_payload();
    assert_eq!(field(&value, "data"), Some(&Value::from(7)));
  }

  #[test]
  fn test_build_response_success() {
    let response = build_response(5, 0, &Value::from(true));
    let items = response.as_array().unwrap();
    assert_eq!(items[0], Value::from(1));
    assert_eq!(items[1], Value::from(5));
    assert_eq!(items[2], Value::from(0)); // Status: success.
    assert_eq!(items[3], Value::from(true)); // The payload.
  }

  #[test]
  fn test_build_response_error() {
    let error = RpcError::new(RpcErrorCode::InvalidHandle).with_message("nope");
    let response = build_response(5, error.code() as u32, &error.to_payload());
    let items = response.as_array().unwrap();
    assert_eq!(items[0], Value::from(1));
    assert_eq!(items[1], Value::from(5));
    assert_eq!(items[2], Value::from(RpcErrorCode::InvalidHandle as u32)); // Status: the error code.
    assert_eq!(
      field(&items[3], "message"),
      Some(&Value::from("Invalid object handle: nope"))
    ); // The payload.
  }

  #[test]
  fn test_build_notification() {
    let message = build_notification(
      3,
      &Value::Map(vec![(Value::from("percent"), Value::from(50))]),
    );
    let items = message.as_array().unwrap();
    assert_eq!(items[0], Value::from(2));
    assert_eq!(items[1], Value::from(3));
    assert_eq!(field(&items[2], "percent"), Some(&Value::from(50)));
  }
}
