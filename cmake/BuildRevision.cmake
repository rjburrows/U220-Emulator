# Refresh on incremental builds too. Source archives may have no Git metadata.
set(revision "unversioned")
if(EXISTS "${ROOT}/.git")
    execute_process(COMMAND git rev-parse --short=12 HEAD WORKING_DIRECTORY "${ROOT}"
        OUTPUT_VARIABLE sha OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE status)
    if(status EQUAL 0 AND sha MATCHES "^[0-9a-f]+$")
        set(revision "${sha}")
    endif()
endif()
file(CONFIGURE OUTPUT "${HEADER}" CONTENT "#define U220_BUILD_REVISION \"@revision@\"\n" @ONLY)
