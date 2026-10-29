# dma_obj_watch.gdb — logge tout DMA dont la destination est la VRAM OBJ.
#
# Usage (Azahar lancé avec le stub GDB, build/pinball_port.elf à jour) :
#   timeout 30 /opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb -batch \
#       -x platform/tools/gdb/dma_obj_watch.gdb build/pinball_port.elf
#
# But : inventaire des écrivains de [0x06010000,0x06018000) pendant une
# scène (panneaux SAVE/CATCH, bumpers) — « mix d'autres terrains » /
# alias FX_BASE (HANDOFF §3, Étape 3). Le dst/cloned src/ra identifient
# l'écrivain ; croiser avec les OBJ_VRAM_ADDR_* des mem_layout.
target remote 127.0.0.1:34567
break port_DmaTransfer if dest_addr >= 0x06010000 && dest_addr < 0x06018000
commands
silent
printf "DMAOBJ dst=0x%08x src=0x%08x units=%u ra=0x%08x\n", (unsigned int)dest_addr, (unsigned int)src_addr, (unsigned int)(control & 0xFFFF), (unsigned int)$lr
continue
end
continue
