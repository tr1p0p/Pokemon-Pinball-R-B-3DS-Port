# probe_templates.gdb — templates ROM (gFieldSpriteSets) vs OAM live, groupes portrait 30-34
target remote 127.0.0.1:34567
set $gm = 0x008336f8
set $oam = 0x008d6e64
set $sgbase = $gm + 0x2F8
set $sel = (int)*(unsigned char*)($gm+4)
set $sets = *(unsigned int*)(0x0068a8dc + $sel * 8)
printf "selectedField=%d setsTable=%08x\n", $sel, $sets
set $n = 30
while $n < 35
  set $sp = *(unsigned int*)($sets + $n * 4)
  set $cnt = (int)*(unsigned short*)$sp
  printf "set %d @%08x count=%d tmpl:", $n, $sp, $cnt
  set $j = 0
  while $j < $cnt
    set $a2 = (unsigned int)*(unsigned short*)($sp + 2 + $j * 8 + 4)
    printf " %d", $a2 & 0x3FF
    set $j = $j + 1
  end
  printf "\n"
  set $grp = $sgbase + $n * 0xB8
  printf "   live : active=%d base=(%d,%d) ids+tile:", (int)*(unsigned char*)$grp, (int)*(short*)($grp+2), (int)*(short*)($grp+4)
  set $j = 0
  while $j < $cnt
    set $id = (int)*(unsigned short*)($grp+0x08+$j*8)
    if $id < 512
      set $w2 = (unsigned int)*(unsigned short*)($oam+$id*8+4)
      printf " %d(pal%d)", $w2 & 0x3FF, ($w2 >> 12) & 0xF
    end
    if $id >= 512
      printf " ERR%d", $id
    end
    set $j = $j + 1
  end
  printf "\n"
  set $n = $n + 1
end
detach
quit