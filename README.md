# Electrosleuth Audio Retrofit Systems

[![Firmware build](https://github.com/electrosleuth/retrofit-systems/actions/workflows/firmware-build.yml/badge.svg)](https://github.com/electrosleuth/retrofit-systems/actions/workflows/firmware-build.yml)
[![Desktop app](https://github.com/electrosleuth/retrofit-systems/actions/workflows/desktop-app.yml/badge.svg)](https://github.com/electrosleuth/retrofit-systems/actions/workflows/desktop-app.yml)

Hardware and firmware for the Electrosleuth RS-1 platform used to retrofit Bluetooth into vintage automotive radios.

## Glossary of Terms

| Term | Expanded |  Description |
|--------|---------|-------------|
| RS-1 | Retrofit System 1 | A small module that adds Bluetooth audio and control to a host device |
| Host | - | The device in which the RS-1 is installed, typically an automotive radio |
| RIC | Retrofit Integration Controller | The main microcontroller responsible for integrating into a specific host. This is an RP2040 microcontroller |
| BARB | Bluetooth Audio Retrofit Bridge | The microcontroller responsible for Bluetooth audio streaming, interaction with host audio, audio DSP, OTA updates, and remote settings over BLE |
| BARBI | Bluetooth Audio Retrofit Bridge Interface | The UART protocol used for communication between RIC and BARB |

## Continuous integration

GitHub Actions builds the combined RS-1 firmware package on every push and pull request. The workflow checks out all recursive submodules and calls `firmware/scripts/build-rs1-fw-package.py`, the same packaging path used for local builds. Branch build packages use the short commit SHA as their release identifier and remain available as workflow artifacts for 14 days.

To create a firmware release, update the top-level `release` value in `versions.json`, commit it, and run `firmware/scripts/create-release-tag.py`. The script creates and pushes `rs1_fw_{release}`. The resulting tag build validates the tag against `versions.json`, creates the firmware archive, and publishes it as a GitHub release with the same name.

A second workflow validates the desktop app (`software/projects/desktop-app`) on pushes and pull requests that touch it: lint, type checking, unit tests (including session flows against a simulated RS-1), a production renderer build, and an unpacked Linux package. It does not launch the app or use Bluetooth, so no hardware is needed.