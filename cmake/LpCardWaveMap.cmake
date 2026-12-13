# Retarget the LP wave store on a media change without resetting its registers.
# Generate from the pinned import so the vendor files remain byte-identical.
set(lp_import "${CMAKE_CURRENT_SOURCE_DIR}/third_party/88emu-lp")
set(lp_generated "${CMAKE_CURRENT_BINARY_DIR}/generated-lp")
function(check_lp_file source expected)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${lp_import}/${source}")
  file(SHA256 "${lp_import}/${source}" actual)
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "PCM card support requires the pinned LP file ${source}")
  endif()
endfunction()
check_lp_file(lp/lp.h 785782a949ef648cfa48111f3ce55a903645fd1eb62ebd92f9be68341cb148a8)
check_lp_file(lp/lp.cpp c5e5e1d6d0a5d088f41f82cac21ee26d14d0befa763b8a9ac38b17d9017a74aa)
file(READ "${lp_import}/lp/lp.h" lp_header)
file(READ "${lp_import}/lp/lp.cpp" lp_source)
string(REPLACE "void reset();" "void reset();
\t\tvoid setWaveBanks(const std::array<const uint8_t*, 8>& banks) noexcept { m_waveBanks = banks; }" lp_header "${lp_header}")
string(REPLACE "const std::vector<uint8_t>& m_rom;" "const std::vector<uint8_t>& m_rom;
\t\tstd::array<const uint8_t*, 8> m_waveBanks{};" lp_header "${lp_header}")
string(REPLACE "return _address < m_rom.size() ? m_rom[_address] : 0xff;"
  "if (m_waveBanks[0] && _address < 0x400000) return m_waveBanks[_address >> 19][_address & 0x7ffff];
\t\treturn _address < m_rom.size() ? m_rom[_address] : 0xff;" lp_source "${lp_source}")
file(CONFIGURE OUTPUT "${lp_generated}/lp/lp.h" CONTENT "${lp_header}" @ONLY)
file(CONFIGURE OUTPUT "${lp_generated}/lp/lp.cpp" CONTENT "${lp_source}" @ONLY)
configure_file("${lp_import}/pcmInterpolation.h" "${lp_generated}/pcmInterpolation.h" COPYONLY)
