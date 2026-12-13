# 88emu RCC

The Usual Suspects' Toshiba TC23SC140AF-007 implementation from
dsp56300/gearmulator commit 62f6a687af7f9b336d4df69e75fc688bccc35023.
Files come from source/ronaldo/custom_chips/rcc. The original Git blob IDs are:
- rcc.cpp: e92b1435bdc2bfa57d0c2af8729901e039722701
- rcc.h: 419190016fba4d0737f7e58c31599d5a9cb163db
- rccBus.cpp: 3cb09bdf6652b5dac6abe5fe917a53eb7505fef0

U-220 changes in rcc.cpp and rcc.h latch both voice-31 RAM addresses
in the frame that produces the two pending sums. This corrects a one-sample
transient when the firmware changes the right destination between frames.
The upstream GNU General Public License version 3 is retained in LICENSE.md.

https://github.com/dsp56300/gearmulator/tree/62f6a687af7f9b336d4df69e75fc688bccc35023/source/ronaldo/custom_chips/rcc
