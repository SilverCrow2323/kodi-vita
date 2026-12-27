# The Widevine runtime's sources, for the target that has media::CdmAdapter:
# InputStream Adaptive's cdm_library, with ENABLE_VITA_CDM (see README.md).
# Sets VITA_CDM_SOURCES, VITA_CDM_INCLUDE_DIRS and VITA_CDM_LIBRARIES.
set(VITA_CDM_ROOT ${CMAKE_CURRENT_LIST_DIR})
enable_language(C)

set(VITA_CDM_SOURCES
  ${VITA_CDM_ROOT}/adapter/cdm_get.cc
  ${VITA_CDM_ROOT}/adapter/cdm_service.cc
  ${VITA_CDM_ROOT}/adapter/vita_cdm_adapter.cc
  ${VITA_CDM_ROOT}/runtime/cdm_fetch.c
  ${VITA_CDM_ROOT}/runtime/cdm_log.c
  ${VITA_CDM_ROOT}/runtime/elf_arm.c
  ${VITA_CDM_ROOT}/runtime/glibc_shim.c
  ${VITA_CDM_ROOT}/runtime/vproc.c
)
set(VITA_CDM_INCLUDE_DIRS ${VITA_CDM_ROOT}/adapter ${VITA_CDM_ROOT}/runtime)
# the download's; Kodi has both. A static curl needs its TLS library as well
set(VITA_CDM_LIBRARIES curl z)

if(VITA)
  enable_language(ASM)
  list(APPEND VITA_CDM_SOURCES
    ${VITA_CDM_ROOT}/adapter/cdm_reserve.c
    ${VITA_CDM_ROOT}/runtime/svc_bridge_user.S
  )
  # weak: Kodi starts without kubridge, and only Widevine is missing then
  list(APPEND VITA_CDM_LIBRARIES kubridge_stub_weak taihen_stub_weak
    SceLibKernel_stub SceAppMgr_stub)
  # the names the runtime has for "this build has the stubs"
  set(VITA_CDM_DATA "ux0:data/kodi/cdm" CACHE STRING "the directory the module is in on the Vita")
  set_source_files_properties(
    ${VITA_CDM_ROOT}/runtime/elf_arm.c
    ${VITA_CDM_ROOT}/runtime/glibc_shim.c
    PROPERTIES COMPILE_DEFINITIONS
    "VITASURF_KUBRIDGE=1;VITASURF_TAIHEN=1;SVC_BRIDGE_UX_PATH=\"${VITA_CDM_DATA}/kodi_cdm.skprx\"")
endif()
