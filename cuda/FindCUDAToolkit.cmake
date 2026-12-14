list(LENGTH CMAKE_CUDA_ARCHITECTURES _arch_count)

if(_arch_count EQUAL 0)
    return()
endif()

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
    set(_CUDAToolkit_win_search_dirs "lib/x64")
    set(_CUDAToolkit_win_stub_search_dirs "lib/x64/stubs")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    set(_CUDAToolkit_win_search_dirs "lib/arm64")
    set(_CUDAToolkit_win_stub_search_dirs "lib/arm64/stubs")
endif()

include("${CMAKE_ROOT}/Modules/FindCUDAToolkit.cmake")

if(NOT CUDAToolkit_FOUND OR WIN32 OR LLAMA_INSTALL_PROBE OR NOT _arch_count EQUAL 1)
    return()
endif()

find_program(_CUDA_NVPRUNE nvprune HINTS ${CUDAToolkit_BIN_DIR})
find_program(_CUDA_CUOBJDUMP cuobjdump HINTS ${CUDAToolkit_BIN_DIR})

if(NOT _CUDA_NVPRUNE OR NOT _CUDA_CUOBJDUMP)
    message(STATUS "nvprune or cuobjdump not found; skipping CUDA static-lib pruning")
    return()
endif()

string(REGEX MATCH "^[0-9]+" _arch "${CMAKE_CUDA_ARCHITECTURES}")
math(EXPR _major "${_arch} / 10")

set(_pruned_dir "${CMAKE_CURRENT_BINARY_DIR}/pruned_libs")
file(MAKE_DIRECTORY ${_pruned_dir})

foreach(_lib cublas cublasLt)
    get_target_property(_loc CUDA::${_lib}_static IMPORTED_LOCATION)
    if(NOT _loc OR _loc MATCHES "/pruned_libs/")
        continue() # already pruned (re-entrant find_package call)
    endif()

    execute_process(
        COMMAND ${_CUDA_CUOBJDUMP} --list-elf "${_loc}"
        OUTPUT_VARIABLE _dump
        RESULT_VARIABLE _rc
        ERROR_QUIET
    )
    if(_rc OR NOT _dump MATCHES "sm_[0-9]+[af]?[.]cubin")
        message(WARNING "Cannot detect ${_lib} architectures; skipping CUDA static-lib pruning")
        continue()
    endif()

    # cuBLAS needs earlier minors, and a shared build can also run on later minors.
    string(REGEX MATCHALL "sm_${_major}[0-9]f?[.]cubin" _codes "${_dump}")
    if(NOT _codes)
        message(FATAL_ERROR "No SM ${_major}.x images found in ${_lib}")
    endif()
    list(TRANSFORM _codes REPLACE "[.]cubin$" "")

    # CUDA 12.9 cuobjdump lists sm_120f as sm_120. nvprune distinguishes the two.
    if(CUDAToolkit_VERSION VERSION_GREATER_EQUAL "12.9" AND "sm_120" IN_LIST _codes)
        list(APPEND _codes sm_120f)
    endif()
    list(REMOVE_DUPLICATES _codes)

    set(_prune_args "")
    foreach(_code IN LISTS _codes)
        list(APPEND _prune_args -gencode code=${_code})
    endforeach()

    set(_dst "${_pruned_dir}/lib${_lib}_sm${_arch}.a")
    message(STATUS "Pruning ${_lib} for architectures ${_codes}...")
    execute_process(
        COMMAND ${_CUDA_NVPRUNE} ${_prune_args} -o "${_dst}" "${_loc}"
        OUTPUT_QUIET
        COMMAND_ERROR_IS_FATAL ANY
    )
    set_target_properties(CUDA::${_lib}_static PROPERTIES IMPORTED_LOCATION "${_dst}")
endforeach()
