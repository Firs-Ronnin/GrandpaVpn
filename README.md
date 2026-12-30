# GrandpaVpn

[![Release](https://img.shields.io/github/v/release/Firs-Ronnin/GrandpaVpn)](https://github.com/Firs-Ronnin/GrandpaVpn/releases/latest)
[![License: GPL v3](https://img.shields.io/badge/license-GPLv3-blue)](LICENSE)

**English** | [Русский](README.ru.md)

A one-button VPN client for Windows, based on [Throne](https://github.com/throneproj/Throne) and powered by [sing-box](https://github.com/SagerNet/sing-box). Paste a subscription link, press the button, and GrandpaVpn picks a server and keeps the connection alive.

GrandpaVpn does not provide VPN servers. You need a subscription link from your provider.

## Features

- One main button to turn the VPN on and off
- Automatic server selection by availability, latency and download speed
- Automatic recovery after server failures, network changes and sleep
- System-wide tunneling (TUN), no per-app proxy setup
- Direct access to Russian sites on the bypass list
- Automatic subscription updates
- Full Throne interface available with `--advanced`

The interface is available in Russian (default) and English. The installer is in Russian.

## Installation

Requires 64-bit (x64) Windows. Download the latest version from [Releases](https://github.com/Firs-Ronnin/GrandpaVpn/releases/latest):

- `GrandpaVpn-<version>-windows-x64-setup.exe`: installer for the current user
- `GrandpaVpn-<version>-windows-x64.zip`: archive that runs without installation

The files are not code-signed, so Windows may show a warning. You can compare their hashes with the `SHA256SUMS.txt` file attached to the release.

## Usage

1. Copy your subscription link.
2. Open GrandpaVpn and press **Вставить ссылку** (Paste link).
3. Press **Включить VPN** (Turn VPN on) and allow the VPN core to start if Windows asks.
4. Wait for **VPN включён** (VPN is on).

Closing the window leaves the VPN running in the notification area. To quit, choose **Выход** (Exit) from the tray icon menu.

### Settings

Click the GrandpaVpn title three times or press `Ctrl+Shift+S` to switch the language or the light and dark theme, turn the VPN on automatically when you sign in to Windows, update GrandpaVpn, or update or change the subscription. Turn the VPN off before changing the subscription.

### Advanced mode

Advanced mode provides manual server selection, profiles, routing, DNS, logs and backups. Exit GrandpaVpn, then run this from the program folder:

```powershell
./GrandpaVpn.exe --advanced
```

Both modes share the same data. See [Advanced mode](docs/en/advanced-mode.md).

## Data and network use

- Opening the settings checks this repository for a new release. After a successful check, it waits an hour before checking again. An update is downloaded only when you press the button, and its SHA-256 checksum is verified.
- Subscriptions, settings and logs are stored in `%LOCALAPPDATA%\GrandpaVpn` and remain after uninstalling. Keep this folder private because it contains your subscription link.
- When several servers have similar latency, GrandpaVpn compares their speed about every 10 minutes. Each cycle makes up to five 1 MiB downloads from `speed.cloudflare.com` through the VPN. This may count toward your subscription's traffic limit.

## Building

Windows x64 builds run in GitHub Actions: **Actions → GrandpaVpn Windows x64 → Run workflow**. The client uses C++20 and Qt 6, and the core is written in Go. See the [build guide](docs/en/build.md).

## Documentation

- [Quick start](docs/en/quickstart.md)
- [Advanced mode](docs/en/advanced-mode.md)
- [Build and release](docs/en/build.md)
- [Release testing](TESTING.md) (in Russian)

## Contributing

Report bugs and suggest changes in [Issues](https://github.com/Firs-Ronnin/GrandpaVpn/issues). Include the GrandpaVpn and Windows versions and the steps to reproduce the problem. Remove subscription links and keys from logs and screenshots.

## Credits

GrandpaVpn is based on [Throne at commit `56cc656`](https://github.com/throneproj/Throne/tree/56cc656a7d266d08d3807c53d982fd0a4b327f49). The [original README](README.Throne.md) lists its authors and dependencies.

## License

[GNU General Public License v3.0](LICENSE)
