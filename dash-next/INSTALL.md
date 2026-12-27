# First trial beside the present firmware

The present firmware stays in `ota_0`. dash-next goes into `ota_1` and starts **once**. Any restart, including key-off,
returns to `ota_0`. No step here has been run yet. Only the user or the coordinator runs them.

**Risks**
- Never run `idf.py flash`: it writes `ota_0` and `otadata`.
- Never write the bootloader, 0x10000 (table), 0x11000 (`nvs`) or 0x40000 (`ota_0`).
- The fallback needs a bootloader with rollback. The bootloader on the board is the old one. Step 6 proves it.
  Do step 6 on the bench, not on the bike.
- dash-next needs chip revision 3.1 or later and 64 kB memory pages. The old bootloader may refuse it. Then `ota_0` starts.
- A crash of dash-next overwrites the old crash dump. Step 1 saves it.

Set these first. `PORT` is the board's serial device.
```sh
export PORT=/dev/ttyACM0
export SAVE=~/dash-backup-$(date +%Y%m%d-%H%M)
mkdir "$SAVE"
```

1. Save what the board holds now. Continue only if both commands succeed. Each command restarts the board.
   ```sh
   esptool --chip esp32p4 -p $PORT read-flash 0x10000 0x30000 "$SAVE/table-nvs-otadata-coredump.bin"
   esptool --chip esp32p4 -p $PORT read-flash 0x40000 0x600000 "$SAVE/ota_0.bin"
   ```
   The files contain the settings and the odometer. Keep them private.
2. Cut out `nvs` and `otadata`, and check the present selection.
   ```sh
   dd if="$SAVE/table-nvs-otadata-coredump.bin" of="$SAVE/nvs.bin" bs=4096 skip=1 count=16
   dd if="$SAVE/table-nvs-otadata-coredump.bin" of="$SAVE/otadata.bin" bs=4096 skip=17 count=2
   python3 tools/otadata.py show "$SAVE/otadata.bin"
   ```
   The last line must be `starts: ota_0`. If it is not, stop.
3. Check the image. It must be smaller than 0x600000 bytes.
   ```sh
   esptool --chip esp32p4 image-info build/dash_next.bin
   ```
4. Write the image into `ota_1` only. The old firmware still starts after this step.
   ```sh
   esptool --chip esp32p4 -p $PORT write-flash 0x640000 build/dash_next.bin
   ```
5. Select `ota_1` for one start. The state must be `NEW`: the bootloader itself turns it into *pending verify*.
   ```sh
   python3 tools/otadata.py try-ota1 "$SAVE/otadata.bin" "$SAVE/otadata-try.bin"
   esptool --chip esp32p4 -p $PORT write-flash 0x21000 "$SAVE/otadata-try.bin"
   ```
   The board restarts into dash-next. Check it with the console command `stat`.
6. Prove the fallback. Run the console command `crash`. The old firmware must start. Then check the selection.
   ```sh
   esptool --chip esp32p4 -p $PORT read-flash 0x21000 0x2000 "$SAVE/otadata-after.bin"
   python3 tools/otadata.py show "$SAVE/otadata-after.bin"
   ```
   The `ota_1` entry must be `ABORTED`. The last line must be `starts: ota_0`.
7. For the next trial, read `otadata` again as in step 6. Then repeat steps 4 and 5 with that file.

**If the old firmware does not start**, write the saved selection back. No step changed `ota_0`.
```sh
esptool --chip esp32p4 -p $PORT write-flash 0x21000 "$SAVE/otadata.bin"
```
**If the old settings are damaged**, write `nvs.bin` to 0x11000. This also returns both odometers to the time of the backup.
