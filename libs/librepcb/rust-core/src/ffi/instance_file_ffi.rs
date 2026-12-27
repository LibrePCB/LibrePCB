//! FFI for [crate::instance_file]

use super::cpp_ffi::*;
use crate::instance_file::InstanceFile;
use std::path::Path;

/// Create a new [InstanceFile] object (see [InstanceFile::new])
///
/// Returns `nullptr` on error, with the error message written to `err`.
#[no_mangle]
extern "C" fn ffi_instance_file_new(
  dir: &QString,
  name: &QString,
  content: &QByteArray,
  err: &mut QString,
) -> *mut InstanceFile {
  let dir = from_qstring(dir);
  match InstanceFile::new(
    Path::new(&dir),
    &from_qstring(name),
    qbytearray_to_slice(content),
  ) {
    Ok(obj) => Box::into_raw(Box::new(obj)),
    Err(e) => {
      qstring_set(err, &e.to_string());
      std::ptr::null_mut()
    }
  }
}

/// Delete [InstanceFile] object (removes the files)
#[no_mangle]
extern "C" fn ffi_instance_file_delete(obj: *mut InstanceFile) {
  assert!(!obj.is_null());
  unsafe { drop(Box::from_raw(obj)) };
}

/// Replace the content of an [InstanceFile] (see [InstanceFile::update])
#[no_mangle]
extern "C" fn ffi_instance_file_update(
  obj: &InstanceFile,
  content: &QByteArray,
  err: &mut QString,
) -> bool {
  match obj.update(qbytearray_to_slice(content)) {
    Ok(()) => true,
    Err(e) => {
      qstring_set(err, &e.to_string());
      false
    }
  }
}
