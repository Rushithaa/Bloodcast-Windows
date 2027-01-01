<img src="assets/icon.png" alt="Bloodcast" width="80">

# Bloodcast

> This is a Windows port of [ChloeVPin/Bloodcast](https://github.com/ChloeVPin/Bloodcast), which made the app. What it says of macOS and Linux is from there.

A small launcher for Windows, macOS and Linux, written in [Blood](https://github.com/anomalyco/blood), with Liquid Glass. It opens apps, answers what you type, keeps your clipboard history, finds files and screenshots, moves windows, and runs your own commands and [extensions](https://github.com/ChloeVPin/Bloodcast-extensions).

**What you copy stays in memory, on your computer.** Bloodcast never sends it anywhere, and writes it to disk only if you turn that on, encrypted.

## Install

### Windows

Download `bloodcast-windows-x64.zip` from [Releases](https://github.com/Rushithaa/Bloodcast-Windows/releases/latest), open it, and start `bloodcast.exe` from a folder where it may stay. It is for 64-bit Windows 10 and 11, and experimental, as is Blood on Windows. The app is not signed, so SmartScreen warns of it once: More info, then Run anyway. Where a company has locked PowerShell down to its Constrained Language mode, commands and scripts do not run.

To build it yourself:

```powershell
git clone https://github.com/Rushithaa/Bloodcast-Windows
cd Bloodcast-Windows
./scripts/setup-windows.ps1
$env:PATH = "$HOME\tools\bin;$HOME\tools\llvm\bin;$env:PATH"
blood pkg fetch
blood build -o bloodcast.exe
./scripts/stamp-windows.ps1 bloodcast.exe
```

Your own commands and scripts run in Windows PowerShell there. What else differs is in the [guide](docs/guide.md#on-windows).

### macOS

Download the zip for your Mac from [Releases](https://github.com/ChloeVPin/Bloodcast/releases/latest), open it and move Bloodcast to Applications before you start it. `apple-silicon` is for a Mac with an M1 or later, `intel` for one with an Intel processor: About This Mac, in the Apple menu, says which you have. It runs on macOS 15 and later. The Liquid Glass is Apple's own, which macOS has since version 26; before that the window looks plainer.

Or use [Homebrew](https://brew.sh), which picks the right one:

```sh
brew install --cask chloevpin/tap/bloodcast
```

> [!WARNING]
> **Bloodcast is not notarized, which means Apple has not checked it. macOS blocks each version you download until you allow it:**
>
> 1. Open Bloodcast once. macOS says that it was not opened. Choose Done, not Move to Trash.
> 2. In System Settings, Privacy & Security, scroll down and choose Open Anyway. It is there for about an hour. macOS asks for an administrator's password.
>
> Notarizing needs a paid Apple Developer membership, which Bloodcast doesn't have.
>
> **Why a zip and not a dmg?** A dmg would be blocked in the same way. Both only carry the app, and the zip has `Bloodcast.app` directly inside.
>
> **Why does `make-app.sh` build the app and not download and install it?** A download would be blocked. An app you build on your own Mac isn't a download, so it opens without that step. The `cp` line below then puts it in Applications. If you don't want to build anything, use the zip or Homebrew.

To build it yourself, you need a Mac with Apple silicon, Apple's command line tools and Blood 0.0.23. Build with the macOS 26 SDK or later to get Liquid Glass.

```sh
git clone https://github.com/ChloeVPin/Bloodcast
cd Bloodcast
./scripts/make-app.sh
cp -R dist/Bloodcast.app /Applications/
open /Applications/Bloodcast.app
```

### Linux

```sh
curl -fsSL https://raw.githubusercontent.com/ChloeVPin/Bloodcast/main/scripts/install-linux.sh | sh
```

It installs the package for your system, or puts Bloodcast into your home folder where there is none. Run it again to update.

To do it by hand, take a file from [Releases](https://github.com/ChloeVPin/Bloodcast/releases/latest) and run `sudo apt install ./bloodcast-*.deb`, `sudo dnf install ./bloodcast-*.rpm`, or the `install.sh` in the `.tar.gz`. If Ubuntu's App Center answers a double click on the `.deb` with "Something went wrong", any of these still works. What differs from the Mac is in the [guide](docs/guide.md#on-linux).

## Usage

Press **Option+Space**, or Alt+Space on Windows and Linux, type a few letters, press **Return**. **Cmd+K**, or Ctrl+K, or a right click shows what else you can do with a result. Type `?` to see what it understands.

It speaks 50 languages besides English, such as Chinese, Spanish and Arabic, and follows the one of your computer. Settings, General has another one.

<img src="docs/screenshot.png" alt="The search as it opens, in black and glass" width="600">

## Documentation

[Guide](docs/guide.md) · [Extensions](docs/extensions.md) · [Architecture](docs/architecture.md) · [Changelog](CHANGELOG.md) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md)

## License

[MIT](LICENSE). Icons, and the bolt in the logo, by [IconMCP](https://iconmcp.com), also [MIT](THIRD_PARTY.md).

<a href="https://www.buymeacoffee.com/chloevalesquez" target="_blank"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" style="height: 60px !important;width: 217px !important;" ></a>
