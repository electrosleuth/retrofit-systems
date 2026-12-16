# Electrosleuth Audio Retrofit Systems

[![Firmware build](https://github.com/electrosleuth/retrofit-systems/actions/workflows/firmware-build.yml/badge.svg)](https://github.com/electrosleuth/retrofit-systems/actions/workflows/firmware-build.yml)

Hardware and firmware for the Electrosleuth RS-1 platform used to retrofit Bluetooth into vintage automotive radios.

## Continuous integration

GitHub Actions builds the ESP32 and RP2040 firmware on every push and pull request. The workflow checks out all recursive submodules, uses each repository-pinned SDK, and reports a separate pass/fail result for each application. The build uses GitHub-hosted Ubuntu runners.