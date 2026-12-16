cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(VitaLuna C CXX)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "VitaLuna")
set(VITA_TITLEID  "VLUN00001")
set(VITA_VERSION  "00.63")
add_compile_definitions(VL_VITA_TARGET=1)

set(DEPS_PREFIX "${CMAKE_SOURCE_DIR}/build/deps" CACHE PATH "Prebuilt libdatachannel install")

set(COMPAT_FLAGS "-isystem ${CMAKE_SOURCE_DIR}/compat -include ${CMAKE_SOURCE_DIR}/compat/vita_force.h -D_GNU_SOURCE -D__BSD_VISIBLE=1")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -Wall ${COMPAT_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O2 -Wall -std=gnu++17 ${COMPAT_FLAGS}")

add_executable(${PROJECT_NAME}
  src/main.cpp
  src/app_core.cpp
  src/app_account.cpp
  src/app_session.cpp
  src/app_library.cpp
  src/app_screens.cpp
  src/artwork_decode.c
  src/log.cpp
  src/config.cpp
  src/http.cpp
  src/auth.cpp
  src/luna_api.cpp
  src/proto.cpp
  src/stream.cpp
  src/video.cpp
  src/audio.cpp
  src/input.cpp
  src/secure_store.cpp
  compat/vita_compat.c
  third_party/qrcodegen/qrcodegen.c
)

target_include_directories(${PROJECT_NAME} PRIVATE
  src
  third_party
  third_party/qrcodegen
  ${DEPS_PREFIX}/include
)

target_link_directories(${PROJECT_NAME} PRIVATE ${DEPS_PREFIX}/lib)

target_link_libraries(${PROJECT_NAME}
  datachannel-static
  usrsctp
  srtp2
  juice-static
  vita2d
  png
  jpeg
  curl
  mbedtls
  mbedx509
  mbedcrypto
  everest
  p256m
  z
  opus
  SceVideodec_stub
  SceAudio_stub
  SceCtrl_stub
  SceTouch_stub
  SceDisplay_stub
  SceGxm_stub
  ScePgf_stub
  ScePvf_stub
  SceAppMgr_stub
  SceIme_stub
  SceCommonDialog_stub
  SceSysmodule_stub
  SceNet_stub
  SceNetCtl_stub
  ScePower_stub
  SceRtc_stub
  SceAppUtil_stub
  SceIofilemgr_stub
  SceKernelThreadMgr_stub
  SceLibKernel_stub
  SceProcessmgr_stub
  SceSysmem_stub
  -Wl,--whole-archive pthread -Wl,--no-whole-archive
  m
  c
)

# Reserve room for module/import metadata appended by vita-elf-create.
# VitaSDK 2026.08+ reads this symbol before aligning the RW segment.
target_link_options(${PROJECT_NAME} PRIVATE
  "-Wl,--defsym=__sce_headroom=0x4000"
  "-Wl,-Map,${CMAKE_BINARY_DIR}/VitaLuna.map")
vita_create_self(eboot.bin ${PROJECT_NAME})
vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  FILE data/cacert.pem data/cacert.pem
  FILE data/splash.png data/splash.png
  FILE data/ui-atlas.bin data/ui-atlas.bin
  FILE data/ui-atlas-provenance.txt data/ui-atlas-provenance.txt
  FILE data/licenses/adventor.txt data/licenses/adventor.txt
  FILE data/licenses/lppl.tex data/licenses/lppl.tex
)
