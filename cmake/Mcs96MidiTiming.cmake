# Mode 1 at the U-220's observed baud register takes 384 oscillator ticks per
# MIDI bit at 12 MHz. Keep other profiles on the imported fallback timing.
file(READ "${adc_generated}" source)
string(REPLACE "serial_send_timer = total_cycles_ + 9600;"
 "serial_send_timer = total_cycles_ + (((sp_con & 3) == 1 && baud_reg == 0x8005) ? u64(3840) : u64(9600));"
 patched "${source}")
if(patched STREQUAL source)
 message(FATAL_ERROR "MCS96 MIDI timing patch failed")
endif()
file(WRITE "${adc_generated}" "${patched}")
