# probe_state.gdb — état du jeu SANS toucher à rien (lecture seule).
# Usage : timeout 30 arm-none-eabi-gdb -batch -x probe_state.gdb build/pinball_port.elf
target remote 127.0.0.1:34567
# gMain @0x008326f8 (ELF nm), gCurrentPinballGame (pointeur) @0x0080f4dc
set $gm = 0x008326f8
set $g = *(unsigned int*)0x0080f4dc
printf "mainState=%d subState=%d selectedField=%d\n", (int)*(unsigned char*)($gm+0), (int)*(unsigned char*)($gm+1), (int)*(unsigned char*)($gm+2)
# field select data : offsets à confirmer (0x24 ballSpeed etc.) — dump brut 32 o
printf "gFieldSelectData[0..15] ="
set $i = 0
while $i < 16
  printf " %02x", (int)*(unsigned char*)(0x0080f4dc + $i)
  set $i = $i + 1
end
printf "\n"
detach
quit
