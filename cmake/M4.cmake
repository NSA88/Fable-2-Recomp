# M4 relies on reviewed guest bodies and on the same per-TU codegen layout.
# Only the address -> compilation unit assignment is tracked, never guest code.
option(FABLE2_M4_HASWELL "Build the measured Windows x64 M4 profile (requires Haswell ISA)" OFF)
set(m4_gen "${CMAKE_CURRENT_SOURCE_DIR}/generated/default")
set(m4_tools "${CMAKE_CURRENT_SOURCE_DIR}/tools")
set(m4_dir "${CMAKE_CURRENT_BINARY_DIR}/m4")
if(FABLE2_M4_HASWELL AND "$ENV{FABLE2_RECOMP_PATCHES}" STREQUAL "0")
    message(FATAL_ERROR "The M4 build requires the verified guest passes")
endif()
if(FABLE2_M4_HASWELL AND (NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang"
                          OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8))
    message(FATAL_ERROR "M4 measurement requires Windows x64 Clang and the reviewed guest passes")
endif()

# Seed *before* rexglue runs, including the first configure in an empty checkout.
# Discard only disposable build stamps when switching from an old partition.
if(EXISTS "${m4_gen}/codegen.partition.json")
    file(SHA256 "${m4_gen}/codegen.partition.json" current_layout)
    file(SHA256 "${m4_tools}/m4-layout.json" wanted_layout)
    if(NOT current_layout STREQUAL wanted_layout)
        file(REMOVE "${m4_gen}/codegen.stamp" "${m4_gen}/codegen.build.stamp"
                    "${m4_gen}/recomp_patches.stamp" "${m4_gen}/sources.cmake")
    endif()
endif()
configure_file("${m4_tools}/m4-layout.json" "${m4_gen}/codegen.partition.json" COPYONLY)

function(m4_attach)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/M4Aliases.cmake")
    if(FABLE2_M4_HASWELL)
        set_source_files_properties(src/main.cpp PROPERTIES COMPILE_DEFINITIONS FABLE2_M3_MEASUREMENT=1)
        target_compile_options(fable_2 PRIVATE -march=haswell -mtune=haswell -ffp-contract=off)
        add_custom_command(TARGET fable_2 POST_BUILD
            COMMAND "${Python3_EXECUTABLE}" "${m4_tools}/m4_link.py"
                    "${m4_gen}/fable_2_register.cpp" "${CMAKE_CURRENT_BINARY_DIR}/fable_2.map"
            COMMAND "${Python3_EXECUTABLE}" "${m4_tools}/m4_profile.py" "${CMAKE_CURRENT_BINARY_DIR}"
            COMMENT "Preparing the separate M4 test profile" VERBATIM)
        set_property(TARGET fable_2 APPEND PROPERTY LINK_DEPENDS "${m4_tools}/m4_profile.py" "${m4_tools}/m4_link.py")
        target_link_options(fable_2 PRIVATE "LINKER:/MAP:${CMAKE_CURRENT_BINARY_DIR}/fable_2.map")
    endif()
    if(NOT TARGET fable_2_recomp OR "$ENV{FABLE2_RECOMP_PATCHES}" STREQUAL "0")
        return()
    endif()

    # Replace sources on the object library only. Keep the original file list
    # on the codegen rule, so Ninja has exactly one producer for each output.
    get_target_property(sources fable_2_recomp SOURCES)
    set(outputs "${m4_dir}/registers.cpp")
    foreach(idx IN ITEMS 11 23 29 34 40 67 82 100 118 129 135 157 165 170 222 285 286)
        set(name "fable_2_recomp.${idx}.cpp")
        if(NOT "${m4_gen}/${name}" IN_LIST sources)
            message(FATAL_ERROR "Missing M4 translation unit ${name}. Regenerate from the supported disc.")
        endif()
        list(REMOVE_ITEM sources "${m4_gen}/${name}")
        list(APPEND outputs "${m4_dir}/${name}")
    endforeach()
    add_custom_command(
        OUTPUT ${outputs}
        COMMAND "${Python3_EXECUTABLE}" "${m4_tools}/m4_build.py" "${m4_gen}" "${m4_dir}"
        DEPENDS "${m4_gen}/recomp_patches.stamp" ${REXGLUE_ENTRYPOINT_GENERATED_SOURCES} "${m4_tools}/m4_build.py"
                "${m4_tools}/m4-units.json"
                "${m4_tools}/m4-layout.json" "${m4_tools}/m2_scene.py"
                "${m4_tools}/m3_commands.py" "${m4_tools}/n8_native.py"
        COMMENT "Validating and compiling the M4 scene, command and register paths"
        VERBATIM)
    set_source_files_properties(${outputs} PROPERTIES COMPILE_OPTIONS "${REXGLUE_RECOMP_OPTIONS}")
    set_property(TARGET fable_2_recomp PROPERTY SOURCES "${sources};${outputs}")
    target_include_directories(fable_2_recomp PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core/hotfunc/render"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostics/m4")
    if(FABLE2_M4_HASWELL)
        target_compile_options(fable_2_recomp PRIVATE -march=haswell -mtune=haswell -ffp-contract=off)
        target_compile_definitions(fable_2_recomp PRIVATE FABLE2_M4_TRACE=1)
    endif()
endfunction()
