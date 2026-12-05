# Determine Cargo features
set(CARGO_FEATURES)
if(BUILD_DISALLOW_WARNINGS)
  list(APPEND CARGO_FEATURES fail-on-warnings)
endif()

# Import Rust crate (creates the executable target "librepcb-mcp")
corrosion_import_crate(MANIFEST_PATH Cargo.toml FEATURES ${CARGO_FEATURES})

# Pass the application version
corrosion_set_env_vars(
  librepcb-mcp "LIBREPCB_APP_VERSION=${LIBREPCB_APP_VERSION}"
)

# Install target (install(TARGETS) doesn't work for imported targets)
install(
  PROGRAMS $<TARGET_FILE:librepcb-mcp>
  DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
