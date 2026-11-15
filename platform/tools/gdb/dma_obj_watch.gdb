# dma_obj_watch.gdb — logs every DMA whose destination is OBJ VRAM.
#
# Usage (Azahar launched with the GDB stub, up-to-date build/pinball_port.elf):
#   timeout 30 /opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb -batch \
#       -x platform/tools/gdb/dma_obj_watch.gdb build/pinball_port.elf
#
# Goal: inventory the writers of [0x06010000,0x06018000) during a scene
# (SAVE/CATCH panels, bumpers) — "mix of other terrains" /
# alias FX_BASE (HANDOFF §3, Step 3). The dst/cloned src/ra identify
# the writer; cross-check against the OBJ_VRAM_ADDR_* of mem_layout.
target remote 127.0.0.1:34567
break port_DmaTransfer if dest_addr >= 0x06010000 && dest_addr < 0x06018000
commands
silent
printf "DMAOBJ dst=0x%08x src=0x%08x units=%u ra=0x%08x\n", (unsigned int)dest_addr, (unsigned int)src_addr, (unsigned int)(control & 0xFFFF), (unsigned int)$lr
continue
end
continue
