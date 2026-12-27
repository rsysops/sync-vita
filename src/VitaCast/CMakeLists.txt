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
# The release version (VERSION file at the top of the repository, through
# build-cast.sh: version.sh), e.g. 1.0 or 1.0-dev. The app shows it
# (idle screen) and passes it to the plugin; param.sfo's
# APP_VER takes MAJOR.MINOR as NN.NN (1.0 -> 01.00).
if(NOT VSC_VERSION)
  message(FATAL_ERROR "VSC_VERSION not set: build with ./build-cast.sh")
endif()
if(NOT VSC_VERSION MATCHES "^([0-9]+)\\.([0-9]+)(-dev)?$")
  message(FATAL_ERROR "VSC_VERSION '${VSC_VERSION}' is not MAJOR.MINOR or MAJOR.MINOR-dev")
endif()
math(EXPR VSC_MAJOR "${CMAKE_MATCH_1}")
math(EXPR VSC_MINOR "${CMAKE_MATCH_2}")
if(VSC_MAJOR GREATER 99 OR VSC_MINOR GREATER 99)
  message(FATAL_ERROR "APP_VER needs MAJOR and MINOR under 100")
endif()
if(VSC_MAJOR LESS 10)
  set(VSC_MAJOR "0${VSC_MAJOR}")
endif()
if(VSC_MINOR LESS 10)
  set(VSC_MINOR "0${VSC_MINOR}")
endif()
set(VITA_VERSION  "${VSC_MAJOR}.${VSC_MINOR}")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2 -std=gnu11")
# Test only (build-cast.sh LOG=1): the app's log (src/log.h). The two test
# builds below write to it too.
if(LOG OR TIMING OR NETPROBE)
  add_compile_definitions(APP_LOG)
endif()
if(LOG)
  set(VSC_VERSION "${VSC_VERSION}+log")
endif()
# Test only (build-cast.sh TIMING=1): where each picture's time goes, in the
# app's log (src/timing.h).
if(TIMING)
  set(VSC_VERSION "${VSC_VERSION}+timing")
  add_compile_definitions(TIMING_PROBE)
endif()
# Test only (build-cast.sh NETPROBE=1): measures the Wi-Fi with
# testing/wifi_probe.py instead of casting (src/netprobe.c).
if(NETPROBE)
  set(VSC_VERSION "${VSC_VERSION}+netprobe")
  add_compile_definitions(NETPROBE)
endif()
add_compile_definitions(APP_VERSION="${VSC_VERSION}")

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
  src/soundbuf.c
  src/input.c
  src/video.c
  src/kbd.c
  src/menu.c
  src/zones.c
  src/meter.c
  src/screen.c
  src/draw.c
  src/font_data.c
  src/timing.c
  src/netprobe.c
  src/net.c
  src/link.c
  src/netrx.c
  src/netsec.c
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
  SceMotion_stub
  ScePower_stub
  SceGxm_stub
  SceCommonDialog_stub
  SceAppUtil_stub
  SceAppMgr_stub
  SceShellSvc_stub
  SceNet_stub
  SceNetCtl_stub
  sodium
  m
)

vita_create_self(eboot.bin VitaSyncCast)
vita_create_vpk(VitaSyncCast.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
)
