# probe_bd.gdb — board state (post-run B3)
target remote 127.0.0.1:34567
set $gm = 0x008326f8
printf "mainState=%d subState=%d selectedField=%d\n", (int)*(unsigned char*)($gm+0), (int)*(unsigned char*)($gm+1), (int)*(unsigned char*)($gm+2)
printf "band0=%08x band1=%08x native=%d\n", *(unsigned int*)0x00a90134, *(unsigned int*)0x00a90130, (int)gPortNativeGpu
printf "tick=%u frame_us=%u\n", *(unsigned int*)0x00861bb0, *(unsigned int*)&gPortPerfFrameUs
detach
quit
