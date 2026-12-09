# macOS Raspberry Pi Pico Build/Debug Setup:

## Prerequisites

* Recursively clone all submodules of parent repo
* Install `brew` package manager
* Install VSCode and `Cortex-Debug` extension

## Build OpenOCD

```
cd openocd
brew install libtool automake libusb wget pkg-config gcc texinfo libftdi hidapi
export PATH="/usr/local/opt/texinfo/bin:$PATH"
./bootstrap
./configure --enable-picoprobe --disable-werror --without-capstone
make -j4
```
You should now have an openocd binary in the openocd/src/ folder. Pico projects in repo reference this executable in their workspace JSON file under the key `cortex-debug.openocdPath` to enable VSCode debugging.

See: [Digikey Article - RPi Pico Debugging with VSCode](https://www.digikey.ca/en/maker/projects/raspberry-pi-pico-and-rp2040-cc-part-2-debugging-with-vs-code/470abc7efb07432b82c95f6f67f184c0)
