include(FetchContent)

function(codelabe_setup_qlementine target_name)
    if(NOT CODELABE_USE_QLEMENTINE)
        message(STATUS "CodeLabe: Qlementine disabled (using Fusion + modern QSS theme engine)")
        return()
    endif()

    find_package(qlementine CONFIG QUIET)
    if(NOT qlementine_FOUND)
        message(STATUS "CodeLabe: Fetching oclero/qlementine (MIT modern Qt 6 QStyle)...")
        set(QLEMENTINE_BUILD_SANDBOX OFF CACHE BOOL "" FORCE)
        set(QLEMENTINE_BUILD_SHOWCASE OFF CACHE BOOL "" FORCE)
        set(QLEMENTINE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            qlementine
            GIT_REPOSITORY https://github.com/oclero/qlementine.git
            GIT_TAG v1.6.0
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(qlementine)
    endif()

    if(TARGET oclero::qlementine)
        target_link_libraries(${target_name} PRIVATE oclero::qlementine)
        target_compile_definitions(${target_name} PRIVATE CODELABE_HAS_QLEMENTINE=1)
    elseif(TARGET qlementine)
        target_link_libraries(${target_name} PRIVATE qlementine)
        target_compile_definitions(${target_name} PRIVATE CODELABE_HAS_QLEMENTINE=1)
    else()
        message(WARNING "CodeLabe: Qlementine target not found; falling back to Fusion + QSS.")
    endif()
endfunction()
