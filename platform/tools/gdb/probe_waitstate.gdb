# probe_waitstate.gdb — chaine de lancement : config, touches, actions, sous-état
target remote 127.0.0.1:34567
set $pg = *(unsigned int*)0x008104dc
set $gm = 0x008336f8
printf "boardSubState=%d portraitState=%d subOffset=%d modeFlags=%02x\n", (int)*(char*)($pg+0x17), (int)*(char*)($pg+0x6C4), (int)*(short*)($pg+0x6E0), (int)*(unsigned char*)($gm+0x0F)
printf "buttonConfigType=%d heldKeys=%04x newKeys=%04x\n", (int)*(unsigned char*)($gm+0x143), (unsigned int)*(unsigned short*)($gm+0x1C), (unsigned int)*(unsigned short*)($gm+0x18)
printf "cfg Lflip=(%04x,%04x) Rflip=(%04x,%04x) tiltL=(%04x,%04x) tiltR=(%04x,%04x) tiltU=(%04x,%04x)\n", (unsigned int)*(unsigned short*)($gm+0x60), (unsigned int)*(unsigned short*)($gm+0x62), (unsigned int)*(unsigned short*)($gm+0x64), (unsigned int)*(unsigned short*)($gm+0x66), (unsigned int)*(unsigned short*)($gm+0x68), (unsigned int)*(unsigned short*)($gm+0x6A), (unsigned int)*(unsigned short*)($gm+0x6C), (unsigned int)*(unsigned short*)($gm+0x6E), (unsigned int)*(unsigned short*)($gm+0x70), (unsigned int)*(unsigned short*)($gm+0x72)
printf "newActions=%02x%02x%02x%02x%02x heldActions=%02x%02x%02x%02x%02x\n", (int)*(unsigned char*)($pg+4), (int)*(unsigned char*)($pg+5), (int)*(unsigned char*)($pg+6), (int)*(unsigned char*)($pg+7), (int)*(unsigned char*)($pg+8), (int)*(unsigned char*)($pg+0x0E), (int)*(unsigned char*)($pg+0x0F), (int)*(unsigned char*)($pg+0x10), (int)*(unsigned char*)($pg+0x11), (int)*(unsigned char*)($pg+0x12)
printf "sysFrame=%u spin=%d period=%d frameIdx=%d\n", (unsigned int)*(unsigned int*)($gm+0x4C), (int)*(unsigned short*)($pg+0x6F4), (int)*(unsigned short*)($pg+0x6F2), (int)*(unsigned short*)($pg+0x6F0)
detach
quit