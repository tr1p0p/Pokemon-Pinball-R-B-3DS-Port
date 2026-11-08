# probe_sprites.gdb — OAM des groupes HatchEgg(48)/Cave(52)/Chikorita(53)
target remote 127.0.0.1:34567
set $oam = 0x008d5664
set $gm = 0x008326f8
set $n = 0
while $n < 3
  set $gi = 48 + $n * 4
  if $n == 1
    set $gi = 52
  end
  if $n == 2
    set $gi = 53
  end
  set $grp = $gm + 0x2F8 + $gi * 0xB8
  printf "grp %d: active=%d baseX=%d baseY=%d oamIds:", $gi, (int)*(unsigned char*)$grp, (int)*(short*)($grp+2), (int)*(short*)($grp+4)
  set $j = 0
  while $j < 4
    set $id = (int)*(unsigned short*)($grp+0x10+$j*8)
    printf " [%d]", $id
    set $j = $j + 1
  end
  printf "\n"
  set $j = 0
  while $j < 4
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
