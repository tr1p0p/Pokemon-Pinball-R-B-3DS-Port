# probe_portrait.gdb — roulette portraits (centre) + grotte, adresses ELF courantes
target remote 127.0.0.1:34567
set $pg = *(unsigned int*)0x008104dc
set $gm = 0x008336f8
set $oam = 0x008d6e64
set $vram = 0x0086386c
set $objpltt = 0x0087ba6c
set $sgbase = $gm + 0x2F8
printf "mainState=%d sysFrame=%u modeFlags=%02x\n", (int)*(unsigned char*)($gm+2), (unsigned int)*(unsigned int*)($gm+0x4C), (int)*(unsigned char*)($gm+0x0F)
printf "portraitState=%d subOffset=%d base=(%d,%d) stop=%d level=%d slotMax=%d cursor=%d frameIdx=%u prize=%d\n", (int)*(char*)($pg+0x6C4), (int)*(short*)($pg+0x6E0), (int)*(short*)($pg+0x6E4), (int)*(short*)($pg+0x6E6), (int)*(char*)($pg+0x6E8), (int)*(char*)($pg+0x6E9), (int)*(char*)($pg+0x6EA), (int)*(char*)($pg+0x6EB), (unsigned int)*(unsigned short*)($pg+0x6F0), (int)*(char*)($pg+0x6DC)
set $fsg = *(unsigned int*)($gm+0x44)
printf "fsg table=%08x eggPhase=%d eggFrame=%d\n", $fsg, (int)*(char*)($pg+0x1EC), (int)*(char*)($pg+0x1ED)
set $n = 19
while $n < 24
  set $gp = *(unsigned int*)($fsg + $n * 4)
  if $gp > $sgbase
    set $gi = ($gp - $sgbase) / 0xB8
    printf "fsg %d -> grp %d: active=%d baseX=%d baseY=%d ids:", $n, $gi, (int)*(unsigned char*)$gp, (int)*(short*)($gp+2), (int)*(short*)($gp+4)
    set $j = 0
    while $j < 6
      set $id = (int)*(unsigned short*)($gp+0x10+$j*8)
      printf " %d", $id
      set $j = $j + 1
    end
    printf "\n"
    set $j = 0
    while $j < 6
      set $id = (int)*(unsigned short*)($gp+0x10+$j*8)
      if $id < 512
        set $w0 = (unsigned int)*(unsigned short*)($oam+$id*8)
        set $w1 = (unsigned int)*(unsigned short*)($oam+$id*8+2)
        set $w2 = (unsigned int)*(unsigned short*)($oam+$id*8+4)
        printf "   oam[%d]: y=%3d x=%3d tile=%3d pal=%2d prio=%d\n", $id, $w0 & 0xFF, $w1 & 0x1FF, $w2 & 0x3FF, ($w2 >> 12) & 0xF, ($w2 >> 10) & 3
      end
      set $j = $j + 1
    end
  end
  if $gp <= $sgbase
    printf "fsg %d -> NULL\n", $n
  end
  set $n = $n + 1
end
set $grp52 = $sgbase + 52 * 0xB8
printf "cave grp52: active=%d baseX=%d baseY=%d\n", (int)*(unsigned char*)$grp52, (int)*(short*)($grp52+2), (int)*(short*)($grp52+4)
set $j = 0
while $j < 4
  set $id = (int)*(unsigned short*)($grp52+0x10+$j*8)
  if $id < 512
    set $w0 = (unsigned int)*(unsigned short*)($oam+$id*8)
    set $w1 = (unsigned int)*(unsigned short*)($oam+$id*8+2)
    set $w2 = (unsigned int)*(unsigned short*)($oam+$id*8+4)
    printf "   cave oam[%d]: y=%3d x=%3d tile=%3d pal=%2d prio=%d\n", $id, $w0 & 0xFF, $w1 & 0x1FF, $w2 & 0x3FF, ($w2 >> 12) & 0xF, ($w2 >> 10) & 3
  end
  set $j = $j + 1
end
set $ob = $vram + 0x10000
dump binary memory /tmp/opencode/portrait0.bin $ob + 3232 $ob + 4000
dump binary memory /tmp/opencode/portrait1.bin $ob + 4000 $ob + 4768
dump binary memory /tmp/opencode/objpal.bin $objpltt $objpltt + 512
dump binary memory /tmp/opencode/cave_tiles.bin $ob + 8864 $ob + 10016
detach
quit