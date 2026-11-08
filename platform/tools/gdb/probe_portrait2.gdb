# probe_portrait2.gdb — contenu roulette : etat + dumps VRAM portraits vs ROM source
target remote 127.0.0.1:34567
set $pg = *(unsigned int*)0x008104dc
set $gm = 0x008336f8
set $vram = 0x0086386c
set $objpltt = 0x0087ba6c
set $gfxbase = 0x005ddc24
set $palbase = 0x00686b18
set $gi0 = (int)*(unsigned char*)($pg+0x749)
set $gi1 = (int)*(unsigned char*)($pg+0x74A)
set $ps0 = (int)*(unsigned short*)($palbase)
set $ps1 = (int)*(unsigned short*)($palbase+2)
printf "portraitState=%d renderMode=%d,%d gfxIdx=%d,%d areaIdx=%d,%d cycle=%u palSlots=%d,%d subOffset=%d\n", (int)*(char*)($pg+0x6C4), (int)*(unsigned char*)($pg+0x747), (int)*(unsigned char*)($pg+0x748), $gi0, $gi1, (int)*(char*)($pg+0x6D9), (int)*(char*)($pg+0x6DA), (unsigned int)*(unsigned int*)($pg+0x708), $ps0, $ps1, (int)*(short*)($pg+0x6E0)
set $ob = $vram + 0x10000
set $src0 = $gfxbase + $gi0 * 768
set $src1 = $gfxbase + $gi1 * 768
printf "src0=%08x src1=%08x\n", $src0, $src1
dump binary memory /tmp/opencode/portrait0_vram.bin ($ob + 3232) ($ob + 4000)
dump binary memory /tmp/opencode/portrait0_rom.bin $src0 ($src0 + 768)
dump binary memory /tmp/opencode/portrait1_vram.bin ($ob + 4000) ($ob + 4768)
dump binary memory /tmp/opencode/portrait1_rom.bin $src1 ($src1 + 768)
dump binary memory /tmp/opencode/objpal.bin $objpltt ($objpltt + 512)
dump binary memory /tmp/opencode/locpal0.bin (0x0031067c + (int)*(char*)($pg+0x6D9) * 32) (0x0031067c + (int)*(char*)($pg+0x6D9) * 32 + 32)
detach
quit