# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" FILESYSTEM_VERSION LIMIT_COUNT 1)
project(FilesystemXFS4 VERSION ${FILESYSTEM_VERSION} LANGUAGES C)
include(CTest)
include(FetchContent)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(INFILTRATR_COMMON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(INFILTRATR_COMMON_BUILD_SHARED OFF CACHE BOOL "" FORCE)
FetchContent_Declare(infiltratr_common
 GIT_REPOSITORY https://github.com/Infiltrator-Projects/Libraries.git
 GIT_TAG 2ae380271b60df3b68f12fec36ec495ef4c0abb9)
FetchContent_MakeAvailable(infiltratr_common)
set_property(DIRECTORY "${infiltratr_common_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/version.h" "#define LD_VERSION \"${PROJECT_VERSION}\"\n")

add_library(xfs-driver SHARED native/xfs_disk.c native/xfs_reader.c module/xfs_v2_probe.c)
set_target_properties(xfs-driver PROPERTIES
 PREFIX "" OUTPUT_NAME "XFS4" SUFFIX ".so" C_VISIBILITY_PRESET hidden)
target_compile_definitions(xfs-driver PRIVATE _GNU_SOURCE _FILE_OFFSET_BITS=64)
target_compile_options(xfs-driver PRIVATE
 -Wall -Wextra -Wpedantic -Werror -ffunction-sections -fdata-sections)
target_link_options(xfs-driver PRIVATE
 -Wl,-z,defs -Wl,--gc-sections
 "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/module/v2-only.map")
target_include_directories(xfs-driver PRIVATE
 "${CMAKE_CURRENT_SOURCE_DIR}/native"
 "${CMAKE_CURRENT_SOURCE_DIR}/compat"
 "${infiltratr_common_SOURCE_DIR}/include")
# One standalone Common V2 ELF. Boot supplies a read-only host at run time.
target_sources(xfs-driver PRIVATE module/standalone.c)
set_source_files_properties(module/standalone.c PROPERTIES COMPILE_OPTIONS "-fno-lto")
set_target_properties(xfs-driver PROPERTIES NO_SONAME TRUE)
target_include_directories(xfs-driver PRIVATE "${infiltratr_common_SOURCE_DIR}/include")
target_compile_options(xfs-driver PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden
  -ffreestanding -fno-builtin -fno-stack-protector -fno-tree-loop-distribute-patterns -mno-red-zone -mgeneral-regs-only -fcf-protection=none -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0)
if("${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_RELEASE} ${CMAKE_SHARED_LINKER_FLAGS}" MATCHES "-f(profile-generate|sanitize)")
  target_link_options(xfs-driver PRIVATE -Wl,-Bsymbolic)
  install(CODE [[message(FATAL_ERROR "Instrumented test output cannot be installed")]])
else()
target_link_options(xfs-driver PRIVATE
  -ffreestanding -fno-builtin -fno-stack-protector -fno-tree-loop-distribute-patterns -mno-red-zone -mgeneral-regs-only -fcf-protection=none -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0
  -nostdlib -Wl,-Bsymbolic,-z,defs,-z,noexecstack,-z,relro,-z,now,-z,nopack-relative-relocs,-z,max-page-size=4096 -Wl,--gc-sections)
add_custom_command(TARGET xfs-driver POST_BUILD
  COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check-single-driver.sh" "$<TARGET_FILE:xfs-driver>"
  VERBATIM)
endif()
if(BUILD_TESTING)
 add_executable(xfs-native-format-test tests/test_format.c)
 target_include_directories(xfs-native-format-test PRIVATE "${infiltratr_common_SOURCE_DIR}/include")
 target_link_libraries(xfs-native-format-test PRIVATE ${CMAKE_DL_LIBS})
 target_compile_options(xfs-native-format-test PRIVATE -Wall -Wextra -Wpedantic -Werror)
 add_test(NAME xfs-native-format COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/format_media.sh" "$<TARGET_FILE:xfs-native-format-test>" "$<TARGET_FILE:xfs-driver>")
 add_executable(xfs-module-test tests/test_module.c)
 target_include_directories(xfs-module-test PRIVATE
   "${infiltratr_common_SOURCE_DIR}/include")
 target_link_libraries(xfs-module-test PRIVATE xfs-driver InfiltratrCommon::Common)
 add_test(NAME xfs-module-contract COMMAND xfs-module-test)
 add_executable(xfs-namespace-media tests/test_namespace_media.c)
 target_include_directories(xfs-namespace-media PRIVATE "${infiltratr_common_SOURCE_DIR}/include")
 target_compile_options(xfs-namespace-media PRIVATE -Wall -Wextra -Wpedantic -Werror)
 target_link_libraries(xfs-namespace-media PRIVATE ${CMAKE_DL_LIBS})
 add_test(NAME xfs-real-namespace-media
   COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/namespace-media.sh"
     "$<TARGET_FILE:xfs-namespace-media>" "$<TARGET_FILE:xfs-driver>" "$<TARGET_FILE:xfs-driver>")
 add_executable(xfs-v2-probe-test tests/test_xfs_v2_probe.c)
 target_include_directories(xfs-v2-probe-test PRIVATE
   "${infiltratr_common_SOURCE_DIR}/include")
 target_link_libraries(xfs-v2-probe-test PRIVATE
   xfs-driver InfiltratrCommon::Common)
 target_compile_options(xfs-v2-probe-test PRIVATE
   -Wall -Wextra -Wpedantic -Werror)
 add_test(NAME xfs-common-v2-probe COMMAND xfs-v2-probe-test)
 add_test(NAME xfs-v2-only-dynamic-export
   COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_v2_exports.sh"
     "$<TARGET_FILE:xfs-driver>")
 add_executable(xfs-lifecycle tests/test_lifecycle.c)
 target_include_directories(xfs-lifecycle PRIVATE "${infiltratr_common_SOURCE_DIR}/include")
 target_link_libraries(xfs-lifecycle PRIVATE ${CMAKE_DL_LIBS})
 foreach(sector IN ITEMS 512 4096)
   add_test(NAME xfs4-lifecycle-${sector} COMMAND xfs-lifecycle "$<TARGET_FILE:xfs-driver>" xfs4 ${sector})
 endforeach()
 set_tests_properties(xfs-module-contract xfs-common-v2-probe
   xfs-v2-only-dynamic-export PROPERTIES LABELS "install-smoke" TIMEOUT 30)
endif()

# Generate the same versioned PDF as the standalone native source installer.
set(XFS_GENERATED_PDF "${CMAKE_CURRENT_BINARY_DIR}/Filesystem-XFS4.pdf")
add_custom_command(
 OUTPUT "${XFS_GENERATED_PDF}"
 COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/standalone/generate_manual.py"
         "${CMAKE_CURRENT_SOURCE_DIR}/VERSION"
         "${CMAKE_CURRENT_SOURCE_DIR}/docs/XFS4.pdfstreams"
         "${XFS_GENERATED_PDF}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION"
         "${CMAKE_CURRENT_SOURCE_DIR}/docs/XFS4.pdfstreams"
         "${CMAKE_CURRENT_SOURCE_DIR}/standalone/manual.py"
         "${CMAKE_CURRENT_SOURCE_DIR}/standalone/generate_manual.py"
 VERBATIM)
add_custom_target(xfs-manual ALL DEPENDS "${XFS_GENERATED_PDF}")
install(TARGETS xfs-driver LIBRARY DESTINATION /System/Filesystems)
install(FILES "${XFS_GENERATED_PDF}"
        DESTINATION /System/Resources/Documentation)
