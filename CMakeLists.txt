cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(psvcal C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

option(PSVCAL_ENABLE_LOG "Enable debug logging to ur0:data/vitacal.log" ON)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11 -Wl,-q -Wall -Wextra -O2 -nostdlib -fno-builtin")

add_executable(${PROJECT_NAME}
  src/main.c
  src/config.c
  src/url_rewrite.c
  src/log.c
)

if(PSVCAL_ENABLE_LOG)
  target_compile_definitions(${PROJECT_NAME} PRIVATE PSVCAL_ENABLE_LOG=1)
else()
  target_compile_definitions(${PROJECT_NAME} PRIVATE PSVCAL_ENABLE_LOG=0)
endif()

target_link_libraries(${PROJECT_NAME}
  taihen_stub
  SceLibKernel_stub
  SceIofilemgr_stub
  SceSysmodule_stub
  gcc
)

set_target_properties(${PROJECT_NAME} PROPERTIES LINK_FLAGS "-nostdlib")

vita_create_self(${PROJECT_NAME}.suprx ${PROJECT_NAME}
  CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/exports.yml
  UNSAFE
)
