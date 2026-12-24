# mako-sim

A virtual Mako for testing its software on a Linux PC. It runs the unit's own
ARM release files, unchanged, in QEMU, and an Android emulator can pair with it
through the real phone app.

Not a speed test: a PC is not a T113.

## What is real and what is not

| Part | In the simulator |
|---|---|
| System, master, logger, GUI | The release's own files |
| Disk | Same partitions, slots and RAUC records |
| Kernel | Same version and configuration, plus drivers for the virtual machine |
| Bootloader | Its slot rules, rewritten in `bootstage/slots.c`. awboot itself does not run |
| Bluetooth, Wi-Fi | Virtual radios with the real protocols and pairing |
| Four buttons | Sent with `tools/unit press` |
| Management MCU, LED bar, motion sensor, GPS, CAN | Not there yet |

The kernel a release installs is checked, but the simulator starts its own.
So a release with a broken kernel still starts here.

## Needs

Linux, QEMU 10.2 or later (`qemu-system-arm`), `arm-linux-gnueabihf-gcc`, the
usual kernel build tools, `squashfs-tools`, `e2fsprogs`, `dpkg-deb`, `cpio`,
`zstd`, `unzip`, `curl`, `gh`.

For the phone: KVM, and an Android SDK with `platform-tools` and the image
`system-images;android-36;google_apis;x86_64`. The emulator itself is
downloaded by `tools/phone`. No admin rights are needed.

## Start the unit

```sh
kernel/build.sh               # once
bootstage/build.sh            # once
tools/mkdisk 0.1.0-rc.62      # a public release, or a folder with local images
tools/unit start
tools/unit wait               # until master answers
tools/unit shot screen.png    # the screen, as it is mounted: portrait
tools/unit press 1            # buttons 1 to 4; add seconds to hold, p is the power key
tools/unit ssh rauc status
tools/unit stop               # cuts the power
```

Master's HTTP port is `127.0.0.1:18000` and the message broker is
`127.0.0.1:11883`. Everything the simulator makes is in `build/`. The disk
`build/emmc.img` holds the unit's name, pairings and recordings.

`tools/mkdisk` can also put your own master in a release, or keep the data of an
older disk. Its first lines explain how.

## Connect the phone

The radios must be there before the unit starts, so the order matters:

```sh
tools/unit start && tools/unit wait
tools/unit identity           # the unit's Wi-Fi name and password, needed once
tools/unit stop
tools/phone start
tools/unit start && tools/unit wait
tools/phone adb install app.apk
```

Restart the unit after every restart of the phone, or it has no Bluetooth.

The app's source is not public yet. Use an x86_64 build of it. Then pair, join the unit's Wi-Fi and update as
on a real phone. `tools/radio-log` shows what the two say to each other.

> If the PC is on a real Mako's Wi-Fi, `192.168.46.1` typed on the PC or in
> `adb shell` reaches **that** unit. The app itself reaches the virtual one.

## Updates from the phone

The app installs releases on the virtual unit. Tried so far: a full release over
Wi-Fi, and the GUI alone over Bluetooth. Both need the app and master from
after 24 December 2026: release 0.1.0-rc.62 loses parts of long answers over
Bluetooth. RAUC
checks the signature, writes the spare slot, and the next start uses it. A slot
that fails to confirm three starts is left for the other one. Start counters
survive a restart and are lost with `tools/unit stop`, as without a battery.

## Licence

GPL 3. See `LICENSE`.
