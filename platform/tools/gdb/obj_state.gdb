# obj_state.gdb — dump de l'état OBJ (groupes + OAM monde) pour parks_audit.py.
# Sortie : /tmp/opencode/dumps/{groups.bin,oam.bin} + symboles fraîchis.
#   timeout 30 /opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb -batch \
#       -x platform/tools/gdb/obj_state.gdb build/pinball_port.elf
target remote 127.0.0.1:34567
# gMain : spriteGroups @ +0x2F8, 100 groupes × 0xB8
set $gm = (unsigned char *)&gMain
set $sg = $gm + 0x2F8
dump binary memory /tmp/opencode/dumps/groups.bin $sg $sg+0x47D0
set $oam = (unsigned char *)&gOamBuffer
dump binary memory /tmp/opencode/dumps/oam.bin $oam $oam+0x1000
set $vr = (unsigned char *)&gVram
dump binary memory /tmp/opencode/dumps/vram_obj.bin $vr+0x10000 $vr+0x18000
set $pcnt = (unsigned int *)&gPortSplitPoolCount
printf "selectedField=%u\n", (unsigned int)*(unsigned char *)($gm + 0x4)
printf "POOL=%u,%u REBUILD=%u OOM=%u RECAP=%u\n", *$pcnt, *($pcnt+1), (unsigned int)gPortSplitRebuilds, (unsigned int)gPortSplitPoolOom, (unsigned int)gPortSplitRecaptures
detach
quit
