# Generate the IC25 optimization from the pinned import.
set(rcc_original "${CMAKE_CURRENT_SOURCE_DIR}/third_party/88emu-rcc/rcc.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${rcc_original}")
file(SHA256 "${rcc_original}" rcc_sha)
if(NOT rcc_sha STREQUAL "b78789e4ba7a2a406ec85e11c944167eb5f5e24f7af4b7394d6fec858d6b9597")
    message(FATAL_ERROR "IC25 voice-product optimization requires the pinned RCC source")
endif()

file(READ "${rcc_original}" rcc_code)
set(old_multiply [=[const int64_t operand = int64_t(word) - ((word & 0x800000u) ? 0x1000000ll : 0ll);
		const int64_t coefficient = int64_t(_coefficient) - ((_coefficient & 0x80u) ? 256ll : 0ll);]=])
set(new_multiply [=[// The widest signed 24-bit by signed 8-bit product fits in int32_t.
		const int32_t operand = int32_t(word) - ((word & 0x800000u) ? 0x1000000 : 0);
		const int32_t coefficient = int32_t(_coefficient) - ((_coefficient & 0x80u) ? 256 : 0);]=])
string(REPLACE "${old_multiply}" "${new_multiply}" rcc_patched "${rcc_code}")
if(rcc_patched STREQUAL rcc_code)
    message(FATAL_ERROR "IC25 multiplier optimization did not apply")
endif()
set(voice_legs "// Voice 28 has only one multiplier leg in the normal program.")
string(REPLACE "${voice_legs}" "if (!sample) continue; // All products of a zero operand are zero.\n\t\t\t${voice_legs}"
    rcc_optimized "${rcc_patched}")
if(rcc_optimized STREQUAL rcc_patched)
    message(FATAL_ERROR "IC25 zero-product optimization did not apply")
endif()

# Sign-extend the 24-bit voice once for both multiplier legs. No cached
# products can survive a firmware coefficient write or a sign-mode change.
set(old_voice_product "alignProduct(multiply24x8(sample, gain.coefficient), gain.shiftFour)")
set(new_voice_product "alignProduct(static_cast<uint32_t>(signedSample * (int32_t(gain.coefficient) - ((gain.coefficient & 0x80u) ? 256 : 0))), gain.shiftFour)")
string(REPLACE "${voice_legs}" "const int32_t signedSample = int32_t(sample ^ 0x800000u) - 0x800000;\n\t\t\t${voice_legs}" rcc_signed "${rcc_optimized}")
string(REPLACE "${old_voice_product}" "${new_voice_product}" rcc_optimized "${rcc_signed}")
if(rcc_optimized STREQUAL rcc_signed)
    message(FATAL_ERROR "IC25 shared sign extension did not apply")
endif()

set(rcc_generated "${CMAKE_CURRENT_BINARY_DIR}/generated-rcc/rcc.cpp")
file(CONFIGURE OUTPUT "${rcc_generated}" CONTENT "${rcc_optimized}" @ONLY)
