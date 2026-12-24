# The standard headers of the POSIX layer. Only target sets have them on their include path: a host set would find them
# before those of the host. The SDK of an image with this component gets them through the export step.
kw_component(posix_headers
  SOURCES  kw_posix_abi.c
  INCLUDES include
  ENABLE   KW_CFG_POSIX
  TARGET_ONLY)
