include(CMakePackageConfigHelpers)

set(tessel_cmake_dir "${CMAKE_INSTALL_LIBDIR}/cmake/CocktailTessel")
set(tessel_data_dir "${CMAKE_INSTALL_DATADIR}/CocktailTessel")
set(tessel_targets tessel_graph tessel_flow tessel_fast)
set(tessel_tools flow_cpp search_list tessel-fast)
set(tessel_headers
    include/tessel/fast.hpp include/tessel/graph.h include/tessel/flow.hpp include/tessel/graph.hpp
    include/tessel/column.hpp include/tessel/boxes.hpp include/tessel/counter_panel.hpp include/tessel/model_position.hpp
    include/tessel/paint.hpp include/tessel/recording.hpp include/tessel/search_panel.hpp include/tessel/tessel.h)
set(tessel_needs_systemd OFF)
if(NOT CMAKE_INSTALL_DEFAULT_COMPONENT_NAME)
    set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME Unspecified)
endif()

add_library(Tessel::fast ALIAS tessel_fast)
set_target_properties(tessel_fast PROPERTIES EXPORT_NAME fast)
add_library(Tessel::graph ALIAS tessel_graph)
add_library(Tessel::flow ALIAS tessel_flow)
set_target_properties(tessel_graph PROPERTIES EXPORT_NAME graph)
set_target_properties(tessel_flow PROPERTIES EXPORT_NAME flow)
if(TARGET flow_c23)
    list(APPEND tessel_tools flow_c23)
endif()
if(TESSEL_BUILD_GUI)
    add_library(Tessel::gui ALIAS tessel)
    add_library(Tessel::ui ALIAS tessel_ui)
    set_target_properties(tessel PROPERTIES EXPORT_NAME gui)
    set_target_properties(tessel_ui PROPERTIES EXPORT_NAME ui)
    list(APPEND tessel_targets tessel)
    list(APPEND tessel_headers include/tessel/fast_native.hpp include/tessel/native.hpp include/tessel/layout.hpp include/tessel/tessel.hpp)
    if(TESSEL_ATSPI AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TESSEL_SYSTEMD)
        set(tessel_needs_systemd ON)
    endif()
    # Only the static native bridge needs SDL and possibly sd-bus at consumer link time.
    install(TARGETS tessel_ui EXPORT CocktailTesselUiTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(EXPORT CocktailTesselUiTargets NAMESPACE Tessel:: DESTINATION "${tessel_cmake_dir}")
endif()

# Flow needs its sibling GUI library even when loaded by an external C or Rust executable.
if(UNIX)
    set(tessel_origin "$ORIGIN")
    if(APPLE)
        set(tessel_origin "@loader_path")
    endif()
    if(TESSEL_BUILD_GUI)
        set_property(TARGET tessel_flow APPEND PROPERTY INSTALL_RPATH "${tessel_origin}")
    endif()
    file(RELATIVE_PATH tessel_lib_from_tools "${CMAKE_INSTALL_FULL_BINDIR}/tessel" "${CMAKE_INSTALL_FULL_LIBDIR}")
    set_property(TARGET ${tessel_tools} APPEND PROPERTY INSTALL_RPATH "${tessel_origin}/${tessel_lib_from_tools}")
endif()

install(TARGETS ${tessel_targets} EXPORT CocktailTesselTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(TARGETS ${tessel_tools} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}/tessel")
install(DIRECTORY examples/fast/ DESTINATION "${tessel_data_dir}/fast" FILES_MATCHING PATTERN "*.fast")
install(FILES ${tessel_headers} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/tessel")
# Cargo packages only files under rust/. Ship the same notices in both layouts.
install(FILES LICENSE NOTICE DESTINATION "${tessel_data_dir}")
# The installed Cargo crate follows the moved prefix, including lib64 layouts.
file(RELATIVE_PATH tessel_lib_from_crate "${CMAKE_INSTALL_FULL_DATADIR}/CocktailTessel/rust" "${CMAKE_INSTALL_FULL_LIBDIR}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/tessel-libdir.txt" CONTENT "${tessel_lib_from_crate}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/tessel-libdir.txt" DESTINATION "${tessel_data_dir}/rust")
install(FILES rust/Cargo.toml rust/Cargo.lock rust/build.rs rust/LICENSE rust/NOTICE DESTINATION "${tessel_data_dir}/rust")
install(DIRECTORY rust/src rust/examples DESTINATION "${tessel_data_dir}/rust" FILES_MATCHING PATTERN "*.rs")

configure_package_config_file("${CMAKE_CURRENT_LIST_DIR}/CocktailTesselConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/CocktailTesselConfig.cmake" INSTALL_DESTINATION "${tessel_cmake_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/CocktailTesselConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
install(EXPORT CocktailTesselTargets NAMESPACE Tessel:: DESTINATION "${tessel_cmake_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/CocktailTesselConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/CocktailTesselConfigVersion.cmake" DESTINATION "${tessel_cmake_dir}")

# This test stages a private prefix. Never install a parent project or write to
# an absolute destination outside the staging tree.
if(BUILD_TESTING AND Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING
   AND CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR
   AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_BINDIR}" AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}"
   AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}" AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_DATADIR}")
    add_test(NAME installed_sdk COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/install.py"
        "${CMAKE_COMMAND}" "${CMAKE_CURRENT_BINARY_DIR}" "$<CONFIG>"
        "${CMAKE_INSTALL_BINDIR}" "${CMAKE_INSTALL_LIBDIR}" "${CMAKE_INSTALL_DATADIR}" "${CMAKE_INSTALL_INCLUDEDIR}"
        "$<BOOL:${TESSEL_BUILD_GUI}>" "$<BOOL:${TESSEL_BUILD_C23}>" "${TESSEL_CARGO}"
        "${CMAKE_INSTALL_DEFAULT_COMPONENT_NAME}")
endif()
