# [ps5 port] What the SSX 3 PS5 build needs before the toolkit is configured:
# the Vulkan headers (from the RADV install) and the generated entry points
# that forward to RADV (there is no loader on the PS5). No SDL3 and no glslang:
# input is read straight from scePad (ps5/src/input_ps5.c) and the renderer
# pre-compiles its shaders with the host glslc at build time.
if(NOT SSX3_PS5_VULKAN)
  set(SSX3_PS5_VULKAN "$ENV{SSX3_PS5_VULKAN}")
endif()
if(NOT SSX3_PS5_VULKAN OR NOT EXISTS "${SSX3_PS5_VULKAN}/include/vulkan/vulkan_core.h")
  message(FATAL_ERROR "Set SSX3_PS5_VULKAN to the RADV install (it has include/vulkan/vulkan_core.h)")
endif()
set(SSX3_PS5_DIR "${CMAKE_CURRENT_LIST_DIR}/..")

# No separate libm on the PS5 (the maths is in libc): a target named m makes
# the toolkit's "m" link to nothing.
add_library(m INTERFACE)

# Vulkan: headers, and the entry points generated from the renderer's sources
# so every vk* command it calls has a definition that resolves through RADV's
# vk_icdGetInstanceProcAddr.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_vk_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk/vkr.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk/vkr_backend.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk/vkr_ps5.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk/vkr_hdtex.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk/vkr_probe.c")
set(_vk_loader "${CMAKE_BINARY_DIR}/vk_ps5_loader.c")
add_custom_command(
  OUTPUT "${_vk_loader}"
  COMMAND Python3::Interpreter "${SSX3_PS5_DIR}/tools/gen_vk_loader.py"
          "${SSX3_PS5_VULKAN}/include/vulkan/vulkan_core.h" "${_vk_loader}" ${_vk_sources}
  DEPENDS "${SSX3_PS5_DIR}/tools/gen_vk_loader.py" ${_vk_sources}
  COMMENT "[ps5 port] Vulkan entry points for RADV")
add_library(ssx3_vk_ps5 STATIC "${_vk_loader}")
target_include_directories(ssx3_vk_ps5 PUBLIC "${SSX3_PS5_VULKAN}/include")
add_library(Vulkan::Vulkan ALIAS ssx3_vk_ps5)
set(Vulkan_FOUND TRUE)
set(Vulkan_INCLUDE_DIRS "${SSX3_PS5_VULKAN}/include")
set(Vulkan_LIBRARY "")

# Every C file: a flush of stdout or stderr does nothing (the port's flush
# thread writes them once a second), so no game thread waits on the file
# system for a log line. See ps5/include/ps5_quiet_fflush.h.
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-include${SSX3_PS5_DIR}/include/ps5_quiet_fflush.h>")
