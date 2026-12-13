# Expose the already-decoded opcode to the existing post-fetch observer.
set(opcode_header "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mcs96/mcs96_cpu.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${opcode_header}")
file(READ "${CMAKE_CURRENT_BINARY_DIR}/generated/mcs96_cpu.h" opcode_source)
set(opcode_before "std::function<void(u16 pc)> onFetch;")
set(opcode_after "${opcode_before}\n\t// Valid inside onFetch, before instruction dispatch.\n\tunsigned decodedOpcode() const noexcept { return unsigned(inst_state); }")
string(REPLACE "${opcode_before}" "${opcode_after}" opcode_patched "${opcode_source}")
if(opcode_source STREQUAL opcode_patched)
    message(FATAL_ERROR "Could not expose the decoded MCS-96 opcode")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/mcs96_cpu.h"
    CONTENT "@opcode_patched@" @ONLY)
