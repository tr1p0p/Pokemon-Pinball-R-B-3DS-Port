# probe_pond.gdb — étang bumpers (62/63) + grotte/cyndaquil (48/51/52) + roulette portraits
# Adresses ELF du build courant (nm). Lecture seule, finit par detach.
target remote 127.0.0.1:34567
set $pg = *(unsigned int*)0x0080f4dc
set $gm = 0x008326f8
set $oam = 0x008d5664
printf "pg=%08x mainState=%d sysFrame=%u modeFlags=%02x\n", $pg, (int)*(unsigned char*)($gm+2), (unsigned int)*(unsigned int*)($gm+0x4C), (int)*(unsigned char*)($gm+0x0F)
printf "YV=%d pondState=%d changing=%d changeTimer=%u forceW=%d shouldW=%d\n", (int)*(short*)($pg+0x68), (int)*(char*)($pg+0x16C), (int)*(char*)($pg+0x16F), (unsigned int)*(unsigned short*)($pg+0x174), (int)*(char*)($pg+0x162), (int)*(char*)($pg+0x2A4)
printf "bumperStates=%d,%d,%d\n", (int)*(char*)($pg+0x170), (int)*(char*)($pg+0x171), (int)*(char*)($pg+0x172)
printf "logicPos=(%d,%d) (%d,%d) (%d,%d)\n", (int)*(short*)($pg+0x178), (int)*(short*)($pg+0x17A), (int)*(short*)($pg+0x17C), (int)*(short*)($pg+0x17E), (int)*(short*)($pg+0x180), (int)*(short*)($pg+0x182)
printf "collPos=(%d,%d) (%d,%d) (%d,%d)\n", (int)*(short*)($pg+0x184), (int)*(short*)($pg+0x186), (int)*(short*)($pg+0x188), (int)*(short*)($pg+0x18A), (int)*(short*)($pg+0x18C), (int)*(short*)($pg+0x18E)
set $ball = *(unsigned int*)($pg+0x132C)
printf "ball=%08x pos=(%d,%d) vel=(%d,%d)\n", $ball, (int)*(short*)($ball+0x10), (int)*(short*)($ball+0x12), (int)*(short*)($ball+0x30), (int)*(short*)($ball+0x32)
printf "eggPhase=%d eggFrame=%d prevEgg=%d cyndaquilPos=%d cyndaquilFrame=%d\n", (int)*(char*)($pg+0x1EC), (int)*(char*)($pg+0x1ED), (int)*(char*)($pg+0x1EE), (int)*(char*)($pg+0x2DA), (int)*(unsigned char*)($pg+0x746)
printf "portraitState=%d roulette=(%d,%d)\n", (int)*(char*)($pg+0x6C4), (int)*(short*)($pg+0x6E4), (int)*(short*)($pg+0x6E6)
set $n = 0
while $n < 5
  if $n == 0
    set $gi = 48
  end
  if $n == 1
    set $gi = 51
  end
  if $n == 2
    set $gi = 52
  end
  if $n == 3
    set $gi = 62
  end
  if $n == 4
    set $gi = 63
  end
  set $grp = $gm + 0x2F8 + $gi * 0xB8
  printf "grp %d: active=%d baseX=%d baseY=%d ids:", $gi, (int)*(unsigned char*)$grp, (int)*(short*)($grp+2), (int)*(short*)($grp+4)
  set $j = 0
  while $j < 6
    set $id = (int)*(unsigned short*)($grp+0x10+$j*8)
    printf " %d", $id
    set $j = $j + 1
  end
  printf "\n"
  set $j = 0
  while $j < 6
    set $id = (int)*(unsigned short*)($grp+0x10+$j*8)
    if $id < 512
      printf "   oam[%d]: y=%3d x=%3d\n", $id, (int)*(unsigned char*)($oam + $id * 8), (int)*(unsigned short*)($oam + $id * 8 + 2) & 0x1FF
    end
    set $j = $j + 1
  end
  set $n = $n + 1
end
detach
quit