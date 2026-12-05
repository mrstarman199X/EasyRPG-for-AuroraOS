# Cross-toolchain for AuroraOS C SDK apps (ARM946E-S / ARMv5TE).
# AURORA_PORTLIBS must contain static dependencies built with the same flags:
# liblcf, Pixman, libpng/zlib and fmt.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm946e-s)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(NOT DEFINED ENV{DEVKITPRO})
  message(FATAL_ERROR "DEVKITPRO must point to your devkitPro installation")
endif()
set(DEVKITPRO "$ENV{DEVKITPRO}")
set(DEVKITARM "$ENV{DEVKITPRO}/devkitARM")

set(CMAKE_C_COMPILER   "${DEVKITARM}/bin/arm-none-eabi-gcc")
set(CMAKE_CXX_COMPILER "${DEVKITARM}/bin/arm-none-eabi-g++")
set(CMAKE_ASM_COMPILER "${DEVKITARM}/bin/arm-none-eabi-gcc")
set(CMAKE_AR           "${DEVKITARM}/bin/arm-none-eabi-ar")
set(CMAKE_RANLIB       "${DEVKITARM}/bin/arm-none-eabi-ranlib")
set(CMAKE_NM           "${DEVKITARM}/bin/arm-none-eabi-nm")
set(CMAKE_OBJCOPY      "${DEVKITARM}/bin/arm-none-eabi-objcopy")

set(AURORA_ARCH_FLAGS
  "-mcpu=arm946e-s -march=armv5te -marm -mthumb-interwork -mno-unaligned-access -ffunction-sections -fdata-sections"
)
set(CMAKE_C_FLAGS_INIT "${AURORA_ARCH_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${AURORA_ARCH_FLAGS} -std=gnu++17")
string(APPEND CMAKE_CXX_FLAGS_INIT " -fno-exceptions -fno-rtti")
string(APPEND CMAKE_CXX_FLAGS_INIT " -fno-unwind-tables -fno-asynchronous-unwind-tables")
set(CMAKE_ASM_FLAGS_INIT "-mcpu=arm946e-s -march=armv5te -marm -mthumb-interwork")

# Do not try to run target programs during configuration.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

if(DEFINED AURORA_PORTLIBS)
  list(PREPEND CMAKE_PREFIX_PATH "${AURORA_PORTLIBS}")
  list(PREPEND CMAKE_FIND_ROOT_PATH "${AURORA_PORTLIBS}")
  set(ENV{PKG_CONFIG_PATH} "${AURORA_PORTLIBS}/lib/pkgconfig:${AURORA_PORTLIBS}/share/pkgconfig")
  set(ENV{PKG_CONFIG_LIBDIR} "${AURORA_PORTLIBS}/lib/pkgconfig:${AURORA_PORTLIBS}/share/pkgconfig")
endif()

set(CMAKE_EXECUTABLE_SUFFIX ".elf")
