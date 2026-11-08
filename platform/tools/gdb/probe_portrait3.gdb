# probe_portrait3.gdb — dumps adresses literals (parseur dump sans variables)
target remote 127.0.0.1:34567
dump binary memory /tmp/opencode/portrait0_vram.bin 0x0087450c 0x0087480c
dump binary memory /tmp/opencode/portrait1_vram.bin 0x0087480c 0x00874b0c
dump binary memory /tmp/opencode/loc_portraits_rom.bin 0x005ddc24 0x005e0324
dump binary memory /tmp/opencode/loc_pals_rom.bin 0x0031067c 0x0031087c
dump binary memory /tmp/opencode/objpal.bin 0x0087ba6c 0x0087bc6c
detach
quit