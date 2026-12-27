# The kernel-side system call bridge, kodi_cdm.skprx, which goes in Kodi's VPK
# at app0:kodi_cdm.skprx. Build this directory with VitaSDK, or add it to
# Kodi's build with add_subdirectory(). The rest of the runtime is built into
# InputStream Adaptive (sources.cmake).
cmake_minimum_required(VERSION 3.10)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VITASDK})
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
endif()
project(kodi_vita_cdm C ASM)
if(NOT VITA)
  message(FATAL_ERROR "This needs VitaSDK. For the tests on Linux see tests/run.sh")
endif()
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

add_executable(kodi_cdm_kernel runtime/svc_bridge_kernel.c runtime/svc_bridge_kernel.S)
set_target_properties(kodi_cdm_kernel PROPERTIES LINK_FLAGS "-nostdlib")
target_compile_options(kodi_cdm_kernel PRIVATE
  -O2 -Wall -Wextra -fno-builtin -fno-stack-protector -fno-optimize-sibling-calls)
target_link_libraries(kodi_cdm_kernel PRIVATE
  taihenModuleUtils_stub SceThreadmgrForDriver_stub SceProcEventForDriver_stub)
vita_create_self(kodi_cdm.skprx kodi_cdm_kernel
  CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/runtime/svc_bridge_kernel.yml UNSAFE)
