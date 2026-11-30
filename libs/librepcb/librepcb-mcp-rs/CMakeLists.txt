# Determine Cargo features
set(CARGO_FEATURES)
list(APPEND CARGO_FEATURES ffi)
if(BUILD_DISALLOW_WARNINGS)
  list(APPEND CARGO_FEATURES fail-on-warnings)
endif()

# Import Rust crate (only linked into librepcb-cli)
corrosion_import_crate(MANIFEST_PATH Cargo.toml FEATURES ${CARGO_FEATURES})

# Alias to namespaced variant
add_library(LibrePCB::Mcp ALIAS librepcb_mcp)
