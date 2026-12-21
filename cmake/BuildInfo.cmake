# Writes build_info.hpp at build time, so the recorded git commit is the one actually built.
execute_process(COMMAND git rev-parse --short=12 HEAD
    WORKING_DIRECTORY ${SOURCE_DIR} OUTPUT_VARIABLE GIT_SHA
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE GIT_RESULT)
if(NOT GIT_RESULT EQUAL 0)
    set(GIT_SHA "unknown")
endif()
execute_process(COMMAND git status --porcelain --untracked-files=no
    WORKING_DIRECTORY ${SOURCE_DIR} OUTPUT_VARIABLE GIT_STATUS
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(GIT_STATUS)
    set(GIT_DIRTY true)
else()
    set(GIT_DIRTY false)
endif()

set(CONTENT "#pragma once

namespace cachelab::build_info {
inline constexpr const char* compiler = \"${COMPILER_ID} ${COMPILER_VERSION}\";
inline constexpr const char* flags = \"${FLAGS}\";
inline constexpr const char* variant = \"${VARIANT}\";
inline constexpr const char* build_type = \"${BUILD_TYPE}\";
inline constexpr const char* git_sha = \"${GIT_SHA}\";
inline constexpr bool git_dirty = ${GIT_DIRTY};
}  // namespace cachelab::build_info
")
file(CONFIGURE OUTPUT ${OUT}.tmp CONTENT "${CONTENT}")
file(COPY_FILE ${OUT}.tmp ${OUT} ONLY_IF_DIFFERENT)
file(REMOVE ${OUT}.tmp)
