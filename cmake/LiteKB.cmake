# The user supplies an exact trusted kb_text_shape.h revision locally.
option(ESC_LITE_KB "Experimental isolated-grapheme KB shaping" OFF)
set(ESC_KB_INCLUDE_DIR "" CACHE PATH "Directory containing kb_text_shape.h")
function(escapade_lite_kb target root)
    if(ESC_LITE_KB)
        if(NOT EXISTS "${ESC_KB_INCLUDE_DIR}/kb_text_shape.h")
            message(FATAL_ERROR "ESC_LITE_KB requires ESC_KB_INCLUDE_DIR with kb_text_shape.h")
        endif()
        target_sources(${target} PRIVATE "${root}/src/font_kb.c" "${root}/src/font_kb_impl.c")
        # GCC diagnoses upstream tail-array idioms and potential null derefs
        # when inlining. Retain warnings; only demote them in upstream TU.
        if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
            set_source_files_properties("${root}/src/font_kb_impl.c" PROPERTIES COMPILE_OPTIONS "-Wno-error=stringop-overflow;-Wno-error=null-dereference")
        endif()
        target_include_directories(${target} SYSTEM PRIVATE "${ESC_KB_INCLUDE_DIR}")
        target_compile_definitions(${target} PUBLIC ESC_LITE_KB=1)
    endif()
endfunction()
