# Apply after the multiply correction so the vendored opcode source stays pinned.
file(READ "${multiply_generated}" divide_patched)

function(replace_divide_code before after expected)
 string(LENGTH "${divide_patched}" old_length)
 string(LENGTH "${before}" match_length)
 string(REPLACE "${before}" "" remainder "${divide_patched}")
 string(LENGTH "${remainder}" new_length)
 math(EXPR matches "(${old_length} - ${new_length}) / ${match_length}")
 if(NOT matches EQUAL expected)
  message(FATAL_ERROR "MCS96 divide correction expected ${expected} matches of '${before}', found ${matches}")
 endif()
 string(REPLACE "${before}" "${after}" result "${divide_patched}")
 set(divide_patched "${result}" PARENT_SCOPE)
endfunction()

replace_divide_code("TMP |= reg_r16(OP2+2);" "TMP |= uint32_t(reg_r16(OP2+2)) << 16;" 8)
# Widen signed division to handle INT32_MIN / -1 without host overflow.
replace_divide_code("int32_t TMP2 = int32_t(TMP) /" "int64_t TMP2 = int64_t(int32_t(TMP)) /" 4)
replace_divide_code("TMP = TMP % int16_t(OP1);" "TMP = int64_t(int32_t(TMP)) % int16_t(OP1);" 2)
# Indirect and indexed signed DIV previously used an unsigned remainder.
replace_divide_code([=[if(TMP2 > 32767 || TMP2 < -32768)
			PSW |= F_V|F_VT;
		TMP = TMP % d;]=] [=[if(TMP2 > 32767 || TMP2 < -32768)
			PSW |= F_V|F_VT;
		TMP = int64_t(int32_t(TMP)) % d;]=] 2)
file(WRITE "${multiply_generated}" "${divide_patched}")
