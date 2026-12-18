# Electrosleuth Audio Retrofit Systems

[![Firmware build](https://github.com/electrosleuth/retrofit-systems/actions/workflows/firmware-build.yml/badge.svg)](https://github.com/electrosleuth/retrofit-systems/actions/workflows/firmware-build.yml)
[![Desktop app](https://github.com/electrosleuth/retrofit-systems/actions/workflows/desktop-app.yml/badge.svg)](https://github.com/electrosleuth/retrofit-systems/actions/workflows/desktop-app.yml)

Hardware and firmware for the Electrosleuth RS-1 platform used to retrofit Bluetooth into vintage automotive radios.

## Continuous integration

GitHub Actions builds the ESP32 and RP2040 firmware on every push and pull request. The workflow checks out all recursive submodules, uses each repository-pinned SDK, and reports a separate pass/fail result for each application. The build uses GitHub-hosted Ubuntu runners.

A second workflow validates the desktop app (`software/projects/desktop-app`) on pushes and pull requests that touch it: lint, type checking, unit tests (including session flows against a simulated RS-1), a production renderer build, and an unpacked Linux package. It does not launch the app or use Bluetooth, so no hardware is needed.