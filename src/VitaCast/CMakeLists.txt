cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(VitaSyncCast C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "VitaSync Cast")
set(VITA_TITLEID  "VSCT00001")
set(VITA_VERSION  "01.03")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2 -std=gnu11")
# The version, written once: the log's first line and the idle screen.
add_compile_definitions(APP_VERSION="${VITA_VERSION}")

# The plugin's cast syscalls: a stub library made from its export table
# (VitaSyncCast_imports.yml, written by vita-elf-export from the plugin's
# ELF and VitaSync.yml). Weak: without the plugin the app still starts.
set(VSC_STUBS ${CMAKE_CURRENT_BINARY_DIR}/vsc_stubs)
add_custom_command(
  OUTPUT ${VSC_STUBS}/libVitaSync_stub_weak.a
  COMMAND ${VITA_LIBS_GEN} ${CMAKE_CURRENT_SOURCE_DIR}/VitaSyncCast_imports.yml ${VSC_STUBS}
  COMMAND make -C ${VSC_STUBS}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/VitaSyncCast_imports.yml
  COMMENT "Building the VitaSyncCast syscall stubs"
)
add_custom_target(vsc_stubs DEPENDS ${VSC_STUBS}/libVitaSync_stub_weak.a)

add_executable(VitaSyncCast
  src/main.c
  src/live.c
  src/audio.c
  src/input.c
  src/video.c
  src/kbd.c
  src/screen.c
  src/draw.c
  src/font_data.c
)
add_dependencies(VitaSyncCast vsc_stubs)
target_include_directories(VitaSyncCast PRIVATE ../VitaSync/include)

# Room for vita-elf-create's tables after the code: see sce_gap.ld.
target_link_options(VitaSyncCast PRIVATE -Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/sce_gap.ld)

target_link_libraries(VitaSyncCast
  ${VSC_STUBS}/libVitaSync_stub_weak.a
  SceVideodec_stub
  SceAudio_stub
  SceSysmodule_stub
  SceDisplay_stub
  SceCtrl_stub
  SceTouch_stub
  ScePower_stub
  SceGxm_stub
  SceCommonDialog_stub
  SceAppUtil_stub
  SceShellSvc_stub
  m
)

vita_create_self(eboot.bin VitaSyncCast)
vita_create_vpk(VitaSyncCast.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
)
