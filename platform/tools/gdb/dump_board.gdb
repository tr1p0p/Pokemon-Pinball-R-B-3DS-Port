# dump_board.gdb — dump des entrées de la chaîne split BG pour validation
# hors-ligne (check_board_data.py). Sortie : $BOARD_DUMP (défaut
# /tmp/opencode/dumps). Nécessite le stub GDB (Azahar) + build à jour.
#
#   timeout 30 /opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb -batch \
#       -x platform/tools/gdb/dump_board.gdb build/pinball_port.elf
target remote 127.0.0.1:34567
set $dir = (char *)"/tmp/opencode/dumps/"
set $v = (unsigned char *)&gVram
dump binary memory /tmp/opencode/dumps/vram.bin $v $v+0x18000
set $pl = (unsigned char *)&gPltt
dump binary memory /tmp/opencode/dumps/pltt.bin $pl $pl+0x400
set $o3 = (unsigned char *)&sOrig3
dump binary memory /tmp/opencode/dumps/orig3.bin $o3 $o3+0x1000
set $o1 = (unsigned char *)&sOrig1
dump binary memory /tmp/opencode/dumps/orig1.bin $o1 $o1+0x1000
set $m3 = (unsigned char *)&sMap3
dump binary memory /tmp/opencode/dumps/map3.bin $m3 $m3+0x2000
set $m1 = (unsigned char *)&sMap1
dump binary memory /tmp/opencode/dumps/map1.bin $m1 $m1+0x2000
set $sp = (unsigned char *)&sPage
dump binary memory /tmp/opencode/dumps/page.bin $sp $sp+0x1FEC0
set $bb = (unsigned char *)&gBoardBGTileBuffer
dump binary memory /tmp/opencode/dumps/bbuf.bin $bb $bb+0x8000
set $ba = (unsigned char *)&gBoardBGTileBufferAlt
dump binary memory /tmp/opencode/dumps/balt.bin $ba $ba+0x8000
set $bg1 = (unsigned char *)&sBg1Src
dump binary memory /tmp/opencode/dumps/bg1src.bin $bg1 $bg1+0x2800
printf "POOL count: "
x/2wd &gPortSplitPoolCount
printf "OOM=%u RECAP=%u REBUILD=%u\n", (unsigned int)gPortSplitPoolOom, (unsigned int)gPortSplitRecaptures, (unsigned int)gPortSplitRebuilds
detach
quit
