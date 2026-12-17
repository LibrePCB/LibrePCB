//! FFI for [rpc_server][crate::rpc_server].
//!
//! This module is the only place where the msgpack world meets the C++
//! world: Command params cross the FFI as `QVariant` trees (built from
//! msgpack values), and responses/notifications cross back as `QVariant`
//! trees (read back into msgpack values). The conversion only accepts the
//! protocol's restricted value domain (nil, bool, int (i64 and u64), f64,
//! string, bytearray, list, map with string keys) — values outside that
//! domain (non-string map keys, invalid UTF-8, ext values) are rejected
//! as payload-level errors.

use super::cpp_ffi::*;
use crate::rpc_server::{
  CancelFn, DispatchFn, RpcError, RpcErrorCode, RpcServer,
};
use std::ffi::c_void;
use std::sync::Arc;

use rmpv::Value;

/// Callback which dispatches a command request from the Rust server to C++.
///
/// It is invoked on the connection's reader thread. The C++ implementation
/// marshals the request to the GUI thread (it must never block the calling
/// thread!) and must answer it exactly once with `ffi_rpc_server_reply()`
/// (from any thread), unless `msgid` is 0 (no response desired). It may
/// send notifications (e.g. progress) with `ffi_rpc_server_notify()` in
/// the meantime.
pub type RpcOnRequestCallback = extern "C" fn(
  ctx: *mut c_void,
  conn_id: u32,
  msgid: u32,
  method: &QString,
  params: &QVariant,
);

/// Callback which is invoked when a client cancels a pending request.
///
/// It is invoked on the connection's reader thread. The request must still
/// be answered exactly once (typically with a "cancelled" error, or with
/// the normal result if the work already completed). When a connection was
/// closed (except by stopping the server), it is invoked with `msgid` 0 to
/// cancel all requests of that connection.
pub type RpcOnCancelCallback =
  extern "C" fn(ctx: *mut c_void, conn_id: u32, msgid: u32);

/// A C++ callback (function pointer + context).
///
/// <div class="warning">
/// A raw function pointer is not [Send]/[Sync] if its signature contains
/// raw pointers, so we wrap both the callback and its context in a newtype.
/// The C++ side guarantees that they stay valid until the server is stopped
/// (and the server never invokes callbacks after stopping, even if
/// connection threads are still running), thus it is safe to share them
/// between the connection threads.
/// </div>
struct CppCallback<F> {
  /// The callback function.
  f: F,
  /// The context pointer passed to the callback.
  ctx: *mut c_void,
}

// Copy allows the closures to capture the whole struct.
impl<F: Copy> Copy for CppCallback<F> {}
impl<F: Copy> Clone for CppCallback<F> {
  fn clone(&self) -> Self {
    *self
  }
}

// SAFETY: See the warning on [CppCallback].
unsafe impl<F> Send for CppCallback<F> {}
// SAFETY: See the warning on [CppCallback].
unsafe impl<F> Sync for CppCallback<F> {}

/// Build a QVariant tree from a msgpack value (recursively). The returned
/// object must be freed with [qvariant_delete].
///
/// Values outside the protocol's value domain (see the module
/// documentation) are rejected.
fn qvariant_from_msgpack(value: &Value) -> Result<*mut QVariant, ()> {
  let obj = qvariant_new();
  assert!(!obj.is_null());
  if build_variant(obj, value).is_err() {
    qvariant_delete(obj);
    return Err(());
  }
  Ok(obj)
}

/// Recursively fill a QVariant with a msgpack value.
fn build_variant(obj: *mut QVariant, value: &Value) -> Result<(), ()> {
  unsafe {
    match value {
      Value::Nil => ffi_qvariant_set_nil(&mut *obj),
      Value::Boolean(b) => ffi_qvariant_set_bool(&mut *obj, *b),
      Value::Integer(i) => {
        if let Some(v) = i.as_i64() {
          ffi_qvariant_set_i64(&mut *obj, v);
        } else if let Some(v) = i.as_u64() {
          ffi_qvariant_set_u64(&mut *obj, v);
        } else {
          return Err(()); // Unreachable: integers are i64 or u64.
        }
      }
      Value::F32(f) => ffi_qvariant_set_f64(&mut *obj, *f as f64), // Widened exactly.
      Value::F64(f) => ffi_qvariant_set_f64(&mut *obj, *f),
      Value::String(s) => {
        let s = s.as_str().ok_or(())?; // Invalid UTF-8 is rejected.
        ffi_qvariant_set_str(&mut *obj, s.as_ptr().cast(), s.len());
      }
      Value::Binary(b) => {
        ffi_qvariant_set_bytearray(&mut *obj, b.as_ptr(), b.len())
      }
      Value::Array(items) => {
        ffi_qvariant_set_empty_list(&mut *obj);
        for item in items {
          let child = qvariant_from_msgpack(item)?;
          ffi_qvariant_list_append(&mut *obj, &*child);
          qvariant_delete(child);
        }
      }
      Value::Map(pairs) => {
        ffi_qvariant_set_empty_map(&mut *obj);
        for (key, item) in pairs {
          let key = key.as_str().ok_or(())?; // Non-string keys are rejected.
          let child = qvariant_from_msgpack(item)?;
          ffi_qvariant_map_insert(
            &mut *obj,
            key.as_ptr().cast(),
            key.len(),
            &*child,
          );
          qvariant_delete(child);
        }
      }
      Value::Ext(..) => {
        return Err(()); // Ext values are not used.
      }
    }
  }
  Ok(())
}

/// Read a QVariant tree into a msgpack value (recursively). Fails if the
/// QVariant contains a metatype outside the protocol's value domain (e.g.
/// a type the C++ side forgot to normalize).
fn qvariant_to_msgpack(obj: &QVariant) -> Result<Value, ()> {
  unsafe {
    Ok(match ffi_qvariant_type(obj) {
      qmetatype::UNKNOWN => Value::Nil,
      qmetatype::BOOL => Value::from(ffi_qvariant_get_bool(obj)),
      qmetatype::INT => Value::from(ffi_qvariant_get_i64(obj)),
      qmetatype::UINT => Value::from(ffi_qvariant_get_u64(obj)),
      qmetatype::LONGLONG => Value::from(ffi_qvariant_get_i64(obj)),
      qmetatype::ULONGLONG => Value::from(ffi_qvariant_get_u64(obj)),
      qmetatype::FLOAT => Value::from(ffi_qvariant_get_f64(obj) as f32),
      qmetatype::DOUBLE => Value::from(ffi_qvariant_get_f64(obj)),
      qmetatype::QSTRING => {
        let out = qstring_new();
        assert!(!out.is_null());
        ffi_qvariant_get_str(obj, &mut *out);
        let s = from_qstring(&*out);
        qstring_delete(out);
        Value::from(s)
      }
      qmetatype::QBYTEARRAY => {
        let len = ffi_qvariant_get_bytearray_len(obj);
        let mut buf = vec![0u8; len];
        ffi_qvariant_get_bytearray_data(obj, buf.as_mut_ptr());
        Value::Binary(buf)
      }
      qmetatype::QVARIANTLIST => {
        let len = ffi_qvariant_list_len(obj);
        let mut items = Vec::with_capacity(len);
        for index in 0..len {
          let child = qvariant_new();
          assert!(!child.is_null());
          ffi_qvariant_list_at(obj, index, &mut *child);
          let value = qvariant_to_msgpack(&*child);
          qvariant_delete(child);
          items.push(value?);
        }
        Value::Array(items)
      }
      qmetatype::QVARIANTMAP => {
        let len = ffi_qvariant_map_len(obj);
        let mut pairs = Vec::with_capacity(len);
        for index in 0..len {
          let key_q = qstring_new();
          assert!(!key_q.is_null());
          let child = qvariant_new();
          assert!(!child.is_null());
          ffi_qvariant_map_at(obj, index, &mut *key_q, &mut *child);
          let key = from_qstring(&*key_q);
          qstring_delete(key_q);
          let value = qvariant_to_msgpack(&*child);
          qvariant_delete(child);
          pairs.push((Value::from(key), value?));
        }
        Value::Map(pairs)
      }
      // Any other metatype is not part of the protocol's value domain.
      _ => return Err(()),
    })
  }
}

/// Look up a field of a msgpack map value.
fn map_field<'a>(value: &'a Value, key: &str) -> Option<&'a Value> {
  value
    .as_map()?
    .iter()
    .find(|(k, _)| k.as_str() == Some(key))
    .map(|(_, v)| v)
}

/// Create a new [RpcServer] object, starting the server.
///
/// Returns null if the server could not be started (binding or thread
/// spawning failed).
#[no_mangle]
extern "C" fn ffi_rpc_server_new(
  on_request: RpcOnRequestCallback,
  on_cancel: RpcOnCancelCallback,
  ctx: *mut c_void,
  port: &mut u16,
) -> *mut RpcServer {
  let dispatch_callback = CppCallback { f: on_request, ctx };
  let dispatch: DispatchFn = Box::new(
    move |conn_id: u32, msgid: u32, method: &str, params: &Value| {
      let callback = dispatch_callback;
      let method_str = qstring_new();
      assert!(!method_str.is_null());
      unsafe { qstring_set(&mut *method_str, method) };
      let params_var = match qvariant_from_msgpack(params) {
        Ok(params_var) => params_var,
        Err(()) => {
          qstring_delete(method_str);
          eprintln!(
            "RPC: Rejecting params of '{method}': outside the value domain"
          );
          return Err(RpcError::new(RpcErrorCode::InvalidArgs));
        }
      };
      unsafe {
        (callback.f)(callback.ctx, conn_id, msgid, &*method_str, &*params_var)
      };
      qstring_delete(method_str);
      qvariant_delete(params_var);
      Ok(())
    },
  );
  let cancel_callback = CppCallback { f: on_cancel, ctx };
  let cancel: CancelFn = Box::new(move |conn_id: u32, msgid: u32| {
    let callback = cancel_callback;
    (callback.f)(callback.ctx, conn_id, msgid)
  });
  match RpcServer::new(dispatch, cancel) {
    Ok(server) => {
      *port = server.port;
      Arc::into_raw(server).cast_mut()
    }
    Err(e) => {
      eprintln!("RPC: Failed to start the server: {e}");
      std::ptr::null_mut()
    }
  }
}

/// Stop and delete [RpcServer] object.
///
/// Blocks until callbacks currently being invoked have returned (no
/// callbacks are invoked afterwards), and waits (with a timeout of a few
/// seconds) for the connection threads to finish. See [RpcServer::stop].
#[no_mangle]
extern "C" fn ffi_rpc_server_delete(s: *mut RpcServer) {
  assert!(!s.is_null());
  unsafe { Arc::from_raw(s) }.stop();
}

/// Close a connection (never blocks). The cancel callback is invoked with
/// `msgid` 0 once it is closed.
#[no_mangle]
extern "C" fn ffi_rpc_server_close(s: &RpcServer, conn_id: u32) {
  s.close(conn_id);
}

/// Send a notification for a pending request.
#[no_mangle]
extern "C" fn ffi_rpc_server_notify(
  s: &RpcServer,
  conn_id: u32,
  msgid: u32,
  payload: &QVariant,
) {
  let Ok(payload) = qvariant_to_msgpack(payload) else {
    eprintln!("RPC: Ignoring notification with invalid payload.");
    let error = RpcError::new(RpcErrorCode::InternalError)
      .with_message("The command returned an unsupported value type");
    s.reply_error(conn_id, msgid, &error);
    return;
  };
  s.notify(conn_id, msgid, &payload);
}

/// Send the response of a pending request.
#[no_mangle]
extern "C" fn ffi_rpc_server_reply(
  s: &RpcServer,
  conn_id: u32,
  msgid: u32,
  status: u32,
  payload: &QVariant,
) {
  let Ok(payload) = qvariant_to_msgpack(payload) else {
    eprintln!("RPC: A command returned an unsupported value type.");
    let error = RpcError::new(RpcErrorCode::InternalError)
      .with_message("The command returned an unsupported value type");
    s.reply_error(conn_id, msgid, &error);
    return;
  };
  if status == 0 {
    s.reply_success(conn_id, msgid, &payload);
    return;
  }
  let code = match RpcErrorCode::try_from(status) {
    Ok(code) => code,
    Err(()) => {
      eprintln!("RPC: A command returned an unknown error code.");
      let error = RpcError::new(RpcErrorCode::InternalError)
        .with_message("The command returned an unknown error code");
      s.reply_error(conn_id, msgid, &error);
      return;
    }
  };
  let detail = map_field(&payload, "message").and_then(Value::as_str);
  let Some(detail) = detail else {
    eprintln!("RPC: A command returned an invalid error object.");
    let error = RpcError::new(RpcErrorCode::InternalError)
      .with_message("The command returned an invalid error object");
    s.reply_error(conn_id, msgid, &error);
    return;
  };
  let message = if detail.is_empty() {
    format!("{}.", code.message())
  } else {
    format!("{}: {detail}", code.message())
  };
  let pairs = match &payload {
    Value::Map(pairs) => pairs
      .iter()
      .map(|(key, value)| {
        if key.as_str() == Some("message") {
          (key.clone(), Value::from(message.as_str()))
        } else {
          (key.clone(), value.clone())
        }
      })
      .collect(),
    _ => unreachable!("validated above"),
  };
  s.respond(conn_id, msgid, status, &Value::Map(pairs));
}
