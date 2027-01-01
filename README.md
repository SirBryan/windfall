# Windfall

[![CI](https://github.com/geerlingguy/windfall/actions/workflows/ci.yml/badge.svg)](https://github.com/geerlingguy/windfall/actions/workflows/ci.yml)

A modern Metal AMD/Nvidia driver for macOS on Arm.

<p align="center">
  <img src="docs/images/amd-gpu-raspberry-pi.jpg" alt="A Raspberry Pi 5 next to a Sapphire AMD Radeon graphics card" width="600">
</p>

## Compatibility

| | RX 460 | RX 580 | Radeon Pro W5500 | RX 6700 XT | PRO W7700 | RX 9070 XT | RTX 3060 | RTX A2000 | RTX A4000 | RTX 3080 Ti | RTX PRO 6000 Blackwell |
|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| Raspberry Pi 5 | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | Untested |
| Ampere Altra | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | Untested | ✅ |
| M4 Mac mini | ✅ | ✅ | ➖ | ✅ | ✅ | ✅ | ✅ | ✅ | Untested | ✅ | ✅ |

All cards, tested or not: [AMD](amdgpu/README.md#compatibility), [Nvidia](nvidia/README.md#compatibility). Yours isn't supported? [Add a GPU](docs/porting.md).

## Supported features

<table>
  <thead>
    <tr>
      <th></th>
      <th>RX 460</th>
      <th>RX 580</th>
      <th>Radeon Pro W5500</th>
      <th>RX 6700 XT</th>
      <th>PRO W7700</th>
      <th>RX 9070 XT</th>
      <th>RTX 3060</th>
      <th>RTX A2000</th>
      <th>RTX A4000</th>
      <th>RTX 3080 Ti</th>
      <th>RTX PRO 6000 Blackwell</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <th colspan="12" align="left">Displays</th>
    </tr>
    <tr align="center">
      <td align="left">HDMI</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅ <sup>1</sup></td>
      <td>✅</td>
      <td>✅ <sup>1</sup></td>
      <td>✅</td>
      <td>✅</td>
      <td>✅ <sup>1</sup></td>
      <td>✅ <sup>1</sup></td>
      <td>✅</td>
      <td>✅ <sup>1</sup></td>
    </tr>
    <tr align="center">
      <td align="left">DisplayPort</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">DVI</td>
      <td>Untested</td>
      <td>Untested</td>
      <td></td>
      <td></td>
      <td></td>
      <td></td>
      <td></td>
      <td></td>
      <td></td>
      <td></td>
      <td></td>
    </tr>
    <tr align="center">
      <td align="left">Changing resolution in macOS</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Multi-display <sup>7</sup></td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>➖</td>
    </tr>
    <tr align="center">
      <td align="left">Mirroring <sup>2</sup></td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>➖</td>
    </tr>
    <tr align="center">
      <td align="left">Sound over HDMI and DisplayPort <sup>6</sup></td>
      <td>➖</td>
      <td>➖</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr>
      <th colspan="12" align="left">Graphics and compute</th>
    </tr>
    <tr align="center">
      <td align="left">Desktop drawn by the card</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Metal compute</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Metal textures</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Metal graphics in apps <sup>3</sup></td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Metal ray tracing in apps <sup>4</sup></td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
    </tr>
    <tr align="center">
      <td align="left">Metal ray tracing on the card's ray tracing hardware <sup>9</sup></td>
      <td></td>
      <td></td>
      <td></td>
      <td>➖</td>
      <td>➖</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Metal mesh shaders in apps</td>
      <td></td>
      <td></td>
      <td></td>
      <td>Untested</td>
      <td>✅</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
    </tr>
    <tr align="center">
      <td align="left">Blender's Cycles <sup>10</sup></td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">WebGL in Safari <sup>11</sup></td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
      <td>Untested</td>
    </tr>
    <tr>
      <th colspan="12" align="left">Video</th>
    </tr>
    <tr align="center">
      <td align="left">Hardware video encoder <sup>5</sup></td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>➖</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr align="center">
      <td align="left">Hardware video decoder <sup>5</sup></td>
      <td>Untested</td>
      <td>✅</td>
      <td>✅</td>
      <td>➖</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
    <tr>
      <th colspan="12" align="left">Power</th>
    </tr>
    <tr align="center">
      <td align="left">Clock, power and fan control</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅ <sup>8</sup></td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
      <td>✅</td>
    </tr>
  </tbody>
</table>

✅ works, ➖ not working yet. An empty cell means the card doesn't have it.

<details>
<summary>View Footnotes</summary>

<sup>1</sup> The Radeon Pro W5500, the PRO W7700, the RTX A2000, the RTX A4000 and the RTX PRO 6000 have only DisplayPort connectors. An HDMI monitor needs a passive adapter.<br>
<sup>2</sup> On the Raspberry Pi 5, and with HDMI and DisplayPort at 1920x1080 on the Ampere Altra.<br>
<sup>3</sup> On the Ampere Altra. On the Raspberry Pi 5, the Pi's own GPU draws apps' Metal graphics, except in apps named with [`windfall apps`](package/README.md#apps-drawn-by-the-card) (tested with Maps on the PRO W7700 and with games on an RX 580, a Radeon Pro W5500, an RTX 3060, an RTX A2000, an RTX A4000 and an RTX 3080 Ti).<br>
<sup>4</sup> Intersectors and ray queries over triangles, bounding boxes and instances. The shader follows the ray itself, so it needs no ray tracing hardware and uses none. Not supported: motion and curves.<br>
<sup>5</sup> H.264 and HEVC, in programs started with [`windfall video`](package/README.md#video-encoding-and-decoding). The RX 580, the Radeon Pro W5500, the PRO W7700, the RTX 3060 and the RTX 3080 Ti on the Raspberry Pi 5, the RX 9070 XT and the RTX PRO 6000 on the Ampere Altra, the RTX A2000 and the RTX A4000 on both. On the M4 Mac mini, the RX 9070 XT, the PRO W7700 and the RTX 3080 Ti, with [`windfall-mac video`](hosts/mac/README.md#video-encoding-and-decoding). The encoder is VCE on Polaris, VCN on newer AMD cards and NVENC on Nvidia. The decoder is UVD on Polaris, VCN on newer AMD cards and NVDEC on Nvidia.<br>
<sup>6</sup> On the Raspberry Pi 5. The RTX PRO 6000 on the Ampere Altra, over DisplayPort, and the RTX A2000 and the RTX A4000 on both.<br>
<sup>7</sup> A desktop of its own on every port. Up to six displays on the Raspberry Pi 5: four on the card and two on the Pi's own HDMI ports, all drawn by the card. Arrange or mirror them in System Settings, and plug them in and out while macOS runs. Needs a Pectin that has a display for each monitor ([details](nvidia/README.md)). Tested with four at once: three on the card, one of them at 144 Hz, and one on the Pi's own HDMI port. The RTX 3080 Ti, the RX 580 and the Radeon Pro W5500 ran two on the card and one on the Pi's own port. On the Ampere Altra, the Radeon Pro W5500 and the RX 9070 XT ran two. The other AMD cards use the same code ([details](amdgpu/README.md#several-monitors-at-once)).<br>
<sup>8</sup> The Radeon Pro W5500 starts with 750 mV as its lowest engine voltage instead of its own table's 700, which one card needs ([details](amdgpu/README.md#navi-14-radeon-pro-w5500)).<br>
<sup>9</sup> In kernels, on Windfall's compute-only Metal device, for Blender's Cycles for example. Curves and motion work, ray queries don't ([details](metal/README.md)).<br>
<sup>10</sup> [Results](https://windfall.jeffgeerling.com/). Blender 4.2 needs the settings and the changed kernel source that [`blender-bench.sh`](docs/charts/blender-bench.sh) applies. Blender's own window works on the RX 9070 XT and the RTX A4000, EEVEE on the RTX A4000.<br>
<sup>11</sup> On the Ampere Altra. On the Raspberry Pi 5, the Pi's own GPU draws Safari.

</details>

### Apple silicon Macs

macOS has no AMD or Nvidia driver on Apple silicon. With the card in a Thunderbolt or USB4 dock, Windfall's [driver extension](hosts/mac) gives the Mac Metal compute on it ([how to install it](#apple-silicon-mac-thunderbolt-or-usb4-dock)). Tested on an M4 Mac mini.

| | RX 460 | RX 580 | RX 6700 XT | PRO W7700 | RX 9070 XT | RTX 3060 | RTX A2000 | RTX PRO 6000 Blackwell |
|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| Metal compute | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| llama.cpp <sup>1</sup> | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Geekbench 7 <sup>1</sup> | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Multi-GPU acceleration <sup>2</sup> | Untested | Untested | Untested | Untested | ✅ | Untested | ✅ | Untested |
| 3D apps <sup>3</sup> | ➖ | ➖ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Hardware video encoding and decoding <sup>4</sup> | ➖ | ➖ | ➖ | ✅ | ✅ | ➖ | ➖ | ➖ |
| Blender's Cycles | Untested | Untested | Untested | ✅ | ✅ | Untested | Untested | ✅ |
| Listed as a GPU in apps <sup>5</sup> | Untested | Untested | Untested | Untested | Untested | Untested | ✅ | Untested |
| Mac GPU display on eGPU port | Untested | Untested | Untested | ✅ | ✅ | ✅ | ✅ | ✅ |
| Desktop drawn by the card <sup>6</sup> | ➖ | ➖ | ➖ | ➖ | ➖ | Trial | Trial | Trial |
| eGPU hotplug | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Sleep <sup>7</sup> | Untested | Untested | Untested | Untested | Untested | Untested | ➖ | Untested |
| Works with SIP on <sup>8</sup> | Untested | Untested | Untested | Untested | Untested | Untested | Untested | ✅ |

✅ works, ➖ not working yet.

<details>
<summary>View Footnotes</summary>

<sup>1</sup> Started with `windfall-mac run`.<br>
<sup>2</sup> llama.cpp on the card and the Mac's own GPU together ([details](metal/llama.cpp#multi-gpu-acceleration)).<br>
<sup>3</sup> One at a time, started with `windfall-mac draw`. Tested with vkQuake and Godot, on the RX 6700 XT only with Godot.<br>
<sup>4</sup> H.264 and HEVC, in programs started with `windfall-mac video` ([details](hosts/mac#video-encoding-and-decoding)).<br>
<sup>5</sup> For compute only ([details](hosts/mac#the-card-in-the-list-of-every-app)).<br>
<sup>6</sup> [How to try it](hosts/mac-desktop).<br>
<sup>7</sup> The RTX A2000 comes back after a few seconds of sleep, but not after about 35 seconds or more. Windfall keeps the Mac awake while the card is started.<br>
<sup>8</sup> With a driver that you sign with your own paid Apple Developer account, and not for everything above ([how, and what works](hosts/mac#with-sip-on)). The released package needs SIP off.

</details>

## Install

### Apple silicon Mac (Thunderbolt or USB4 dock)

<p align="center">
  <img src="docs/images/mac-menu.png" alt="Windfall's open menu in the Mac's menu bar: the PRO W7700 is connected, with its load and temperature" width="360">
</p>

You need:

- An Apple silicon Mac with macOS 26 or later (tested on an M4 Mac mini and an M4 MacBook Air with macOS 27.2.1)
- A card from [the Mac table](#apple-silicon-macs)
- A Thunderbolt or USB4 dock that passes PCIe through, such as the ADT-UT3G, with a power supply that is enough for the card

Apple hasn't signed the driver, so macOS loads it only with System Integrity Protection (SIP) off. That makes the whole Mac less secure. With a paid Apple Developer account you can [sign the driver yourself and leave SIP on](hosts/mac/README.md#with-sip-on).

#### 1. Turn SIP off

1. Shut the Mac down, then hold the power button until the startup options appear.
2. Open Options, then Utilities > Terminal.
3. Run `csrutil disable`, then restart.

#### 2. Install Windfall

Download the [latest release](https://github.com/geerlingguy/windfall/releases/latest) (or [build the package yourself](#build-the-mac-package)) and install it. Windfall keeps using this folder, so put it where it can stay:

```sh
cd ~
curl -LO https://github.com/geerlingguy/windfall/releases/latest/download/windfall-mac.tar.gz
tar xf windfall-mac.tar.gz
cd windfall-mac
./windfall-mac install
```

macOS asks you to allow the driver. Turn Windfall on in System Settings > General > Login Items & Extensions > Driver Extensions.

#### 3. Connect the card

Windfall's icon, a fan in a box, is now in the menu bar. It first asks if it should connect the card automatically. If you agree, it opens at login and connects the card whenever it's in the dock.

<p align="center">
  <img src="docs/images/mac-automatic.png" alt="Windfall asks: Connect the graphics card automatically?" width="300">
</p>

Switch the dock's power on and plug it into the Mac. If you chose to connect by hand, click the icon, then **Connect**.

- **Nvidia cards** download their firmware at the first start, so the Mac has to be online.
- **Some AMD cards** require a VBIOS to be manually selected. Windfall asks for it if so: [how to get the file](#save-the-cards-vbios).

The box in the menu bar is filled while the card is connected, and the menu shows how busy the card is and its temperature. Check that everything works:

```sh
./windfall-mac test
```

**Before you unplug the dock or switch it off, click Disconnect.** Programs that still use the card then can lose work. The Mac doesn't go to sleep by itself while the card is connected.

#### 4. Use the card

Apps don't see the card by themselves. Start them through `windfall-mac`, or let every app list it with `list on`. Run these in the `windfall-mac` folder:

| To | Run |
|:---|:---|
| Run a Metal compute program on the card, such as llama.cpp with [Windfall's patch](metal/llama.cpp) | `WINDFALL_DEFAULT_DEVICE=1 ./windfall-mac run llama-bench -m MODEL -ngl 99` |
| Have apps list the card however they are started, [for computing only](hosts/mac#the-card-in-the-list-of-every-app). It asks for your password | `./windfall-mac list on`, and `./windfall-mac list off` to end it |
| Let the card draw one program's 3D (not on an RX 460 or RX 580) | `WINDFALL_DEFAULT_DEVICE=1 ./windfall-mac draw PROGRAM` |
| Use a monitor on an Nvidia card as a second display | `./windfall-mac stop`, `./windfall-mac start --monitor any`, then `./windfall-mac desktop` |
| The same on a PRO W7700 or RX 9070 XT | [Two commands](hosts/mac/README.md#a-display-on-the-card) |
| Connect or disconnect the card in Terminal, for example over SSH | `./windfall-mac start`, `./windfall-mac stop` |
| See what is going on | `./windfall-mac status` |
| Update Windfall | Disconnect, run `install` from the new package, then restart the Mac. If you use `list on`, run it again |
| Remove Windfall | Disconnect, `./windfall-mac uninstall`, then `csrutil enable` the same way as in step 1 |

#### If it doesn't work

- **A warning triangle in the menu bar:** open the menu and click **What Went Wrong…**.
- **The menu says "No graphics card in the dock":** check the dock's power and cable, then that Windfall is turned on under Driver Extensions.
- **The card doesn't start on the second try, or doesn't come back after sleep:** switch the dock's power off and on.
- **"Restart the Mac to finish Windfall's update":** macOS still runs the driver from before the update.

[hosts/mac/README.md](hosts/mac/README.md) has the details.

#### Save the card's VBIOS

Skip this unless Windfall asks for the file.

The VBIOS is a small chip on the card with the card's own settings, such as its power limits and ports. Windfall reads it from the card. If that fails, it needs a copy, which you can save on a Linux computer with the card in it:

1. Find the card's address, such as `0000:03:00.0`:

   ```sh
   lspci -D | grep -i vga
   ```

2. As root, save the VBIOS:

   ```sh
   cd /sys/bus/pci/devices/0000:03:00.0    # your card's address
   echo 1 > rom
   cat rom > /root/vbios.bin
   echo 0 > rom
   ```

3. Copy `vbios.bin` to the Mac, click **Connect** in Windfall's menu, then **Choose File…**. Windfall keeps a copy, so it asks only once for each card.

Use the file of your own card: another model's can have the wrong settings.

#### Build the Mac package

On an Apple silicon Mac with Xcode (the Command Line Tools aren't enough):

```sh
brew install llvm lld meson ninja rust bindgen cbindgen    # the last three only for Nvidia cards
python3 -m pip install --user --break-system-packages mako pyyaml packaging
hosts/mac/package.sh        # build/windfall-mac.tar.gz
```

This leaves out `draw`. `hosts/mac/package.sh --3d` includes it and needs [more tools](hosts/mac/package.sh).

### Raspberry Pi 5 (Pectin or Malum)

You need:

- A Polaris card, a Radeon Pro W5500, an RX 6700 XT, a PRO W7700, an RX 9070 XT, an RTX 3060, an RTX A2000, an RTX A4000 or an RTX 3080 Ti ([Nvidia setup](package/README.md#nvidia-cards))
- macOS 27.2.1 (26B131) on a Pectin or Malum main branch from Dec 22, 2026 or later
- For the desktop, a monitor or HDMI dummy plug in the Pi's own HDMI port. With Pectin's main branch from Dec 24, 2026 or later the port can stay empty, and the desktop takes the resolution of the monitor on the card ([details](amdgpu/README.md#mirroring-the-pis-desktop))

Build the package on an Apple silicon Mac (Command Line Tools, and `brew install llvm lld meson ninja`; for an Nvidia card also `rust bindgen cbindgen`):

```sh
package/build.sh        # build/windfall-pi5.tar.gz
scp build/windfall-pi5.tar.gz PI:
```

On the Pi, with internet for the card's firmware:

```sh
tar xf windfall-pi5.tar.gz
sudo windfall-pi5/windfall install    # if an RX 580 drops out under load: add --gfx-init "--power-limit 110 --sclk-max 1100"
sudo reboot
```

Metal compute apps can now use the card. Check it with `/usr/local/windfall/windfall-metal-test --system`.

Windfall's icon, a fan in a box, is in the menu bar after the restart. The box is filled while the card runs, and the menu shows the card's name, how busy it is and its temperature.

| To | Run |
|:---|:---|
| See what is installed | `sudo windfall status` |
| Update Windfall | `install` from the new package, then restart |
| Put it back after a Pectin or Malum update | `sudo windfall install`, then restart |
| Show the desktop on the card's HDMI port | `sudo windfall mirror on` |
| Let the card draw the desktop (needs a [recording](#card-recording); keep the mirror on) | `sudo windfall desktop card.rec pipelines.bin`, then restart |
| The same on a Radeon Pro W5500, RX 6700 XT, PRO W7700 or RX 9070 XT, which need no recording | `sudo windfall desktop on`, then restart |
| Let the card draw an app, such as Maps | `sudo windfall apps Maps`, then open it again |
| Encode video on an RX 580, Radeon Pro W5500, PRO W7700, RX 9070 XT, RTX 3060, RTX A2000, RTX A4000, RTX 3080 Ti or RTX PRO 6000 | `windfall video ffmpeg -i in.mp4 -c:v hevc_videotoolbox -b:v 8M out.mp4` |
| The same, decoding on the card too | `windfall video ffmpeg -hwaccel videotoolbox -i in.mp4 -c:v hevc_videotoolbox -b:v 8M out.mp4` |
| Go back to the Pi's GPU for the desktop | `sudo windfall desktop off`, then restart |
| Remove everything | `sudo windfall uninstall`, then restart |

If macOS doesn't start, add `windfall=0` to `cmdline.txt` on the BOOT volume from another computer. [package/README.md](package/README.md) has the details: how the package works, switching the desktop, and starting with the card powered off.

### Ampere Altra (Malum)

Start from an Altra that already boots macOS with [macos-on-ampere](https://github.com/geerlingguy/macos-on-ampere). From the control machine, with the Altra running Linux and `amdgpu` loaded:

```sh
git submodule update --init malum/windfall
harness/astra-machine NAME SERIAL USB GPU    # adds the card's PCI address and BARs to the machine's config
harness/astra-gpu                            # the renderer without the card (llvmpipe) and the toolchain
harness/astra-polaris record                 # the card's recording, once per card (Polaris only)
harness/astra-polaris build                  # everything from Windfall, and the firmware from linux-firmware
harness/astra-pack --macos --desktop         # a boot payload that trusts the new Metal bundle
```

Boot that payload, then with macOS running:

```sh
harness/astra-polaris install
harness/astra-polaris start                       # once per boot: post and start the card
harness/astra-polaris boot MALUM_GPU_SCANOUT=16   # or: at every boot, with the desktop on its HDMI and the VGA
```

Add `MALUM_GPU_SCANOUT_ONLY=1` to `boot` for HDMI only. `harness/astra-polaris boot-off` goes back to drawing with the CPU.

### Card recording

To draw the desktop on a Polaris card, Windfall needs answers recorded once from Linux's amdgpu with the same card model. `harness/astra-polaris record` in macos-on-ampere writes `build/polaris/DEVICE-REV.rec`, which works on both hosts. RDNA cards need none. Don't commit recordings, firmware or VBIOS dumps.

## Benchmarks

All results are in the [benchmark charts](https://windfall.jeffgeerling.com/), for every card and computer tested, next to each computer's built-in CPU or GPU.

| Benchmark | What it runs |
|:---|:---|
| Geekbench 7 | The Metal GPU test |
| Llama 3.2 3B and 1B | `llama-bench` with [Windfall's patch for llama.cpp](metal/llama.cpp), a 512-token prompt and 128 generated tokens, all on the card |
| Qwen4 35B and Qwen3-Next 80B | The same with larger models, which can also use the CPU or the Mac's own GPU |
| Blender | Cycles renders [our own scene](renderer/test/blender/scene.py) at 1920x1080 with 128 samples. A longer run renders 70 frames of a shot from ["Sprite Fright"](https://studio.blender.org/films/sprite-fright/) by the Blender Studio ([CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/)) |
| Godot | The third-person shooter demo in a 1280x720 window |
| vkQuake | `timedemo demo1` at 1920x1080, full screen |
| Video | ffmpeg encodes and decodes 4K H.264 and HEVC |

The charts' README has [the commands and settings](docs/charts/README.md#settings), and [how to add a result](docs/charts/README.md#add-or-update-a-result). Logs of the Ampere Altra's runs are in macos-on-ampere's [BENCHMARKS.md](https://github.com/geerlingguy/macos-on-ampere/blob/master/docs/BENCHMARKS.md).

## Architecture

- **Desktop:** [radeonsi](radeonsi/), Mesa's OpenGL driver for AMD cards, draws WindowServer's frames in its own process ([renderer/](renderer/)).
- **Metal compute:** a separate Metal device ([metal/](metal/)) compiles kernels with ACO, Mesa's shader compiler.
- **Kernel driver:** [kernel/](kernel/) owns the card's ring and memory. [hosts/](hosts/README.md) has what differs between the Pi and the Altra.
- **Card setup:** [amdgpu/](amdgpu/README.md) starts an AMD card and handles firmware, power management and displays. [nvidia/](nvidia/README.md) does the same for Nvidia cards.

## Build

```sh
amdgpu/build.sh            # windfall-amdgpu (macos on a Mac, linux elsewhere, malum with ZIG=zig)
aco/build.sh               # windfall-aco and libpaco.a; needs LLVM 21+, meson, ninja, mako
package/build.sh           # the Pi 5 package on a Mac: everything here and the kernel module
metal/build.sh             # WindfallMetal.bundle on a Mac (metal/build-zig.sh without Apple's SDK)
ci/kernel/build.sh         # the kernel module for every host configuration, against stub KPIs
ci/pm_sim.sh [ROM]         # power management against a simulated register file and a VBIOS dump
ci/gfx10_sim.sh            # Navi 22 and Navi 14 bring-up against simulated cards
ci/gfx11_sim.sh            # the same for Navi 32 and Navi 33
ci/gfx12_sim.sh            # the same for Navi 48
ci/video_stream.sh         # what the video decoder reads from a stream's headers
radeonsi/build.sh linux    # radeonsi for Linux, run against a stand-in for the Navi 22 card
```

On a pull request, GitHub runs only the parts that its files can affect (`ci/changed.sh`), and the Mac package waits until the pull request is ready for review, unless it changes `hosts/mac`. After a merge, `master` runs everything.

[radeonsi/README.md](radeonsi/README.md#changes-to-mesa-we-carry) lists our changes to Mesa.

## Why "Windfall"

Windfall apples are apples that fell out of a tree. Since this driver might let people use their older, unused GPUs and Pis together to run cleanly on Apple's OS, I thought that was a fun name.

## License

The repository is GPL-3.0-or-later (`LICENSE`). Code that is linked into Apple's kernel or processes (the kernel module, the Metal bundle, the radeonsi winsys and the headers they share) is MIT (`LICENSE-MIT`), marked with SPDX lines.

See `ACKNOWLEDGMENTS.md` for the projects Windfall learns from or downloads.

<a href="https://www.vecteezy.com/free-vector/equipment">Fan graphic by Vecteezy</a>

## See also

- **[Pectin](https://github.com/Cosmo/pectin)**: macOS on the Raspberry Pi 5, and where Windfall began
- **[Project Malum](https://github.com/Cam396/ProjectMalum)**: macOS 27 on the Raspberry Pi 5, and Pectin's sister project
- **[macOS on Ampere](https://github.com/geerlingguy/macos-on-ampere)**: macOS on the Ampere Altra, built on Project Malum
- **[AMDRadeonRDNA4](https://github.com/RX4Darwin/AMDRadeonRDNA4)**: a macOS driver for RDNA4 cards on x86 Hackintoshes
