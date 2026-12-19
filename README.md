# HPControl

**English** · [简体中文](docs/README.zh-CN.md) · [हिन्दी](docs/README.hi.md) · [Español](docs/README.es.md) · [العربية](docs/README.ar.md) · [Français](docs/README.fr.md) · [বাংলা](docs/README.bn.md) · [Português](docs/README.pt.md) · [Bahasa Indonesia](docs/README.id.md) · [اردو](docs/README.ur.md) · [Русский](docs/README.ru.md)

Scan a stack of double-sided pages with a single-sided feeder, turn the result into a searchable PDF, and check your toner before printing. HPControl is an independent Windows 11 x64 app for compatible HP printers and scanners.

**[Download installer](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64-Setup.exe)** · [Standalone EXE](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64.exe) · [SHA256SUMS](https://github.com/beanbo/HPControl/releases/download/v1.1.0/SHA256SUMS) · [All releases](https://github.com/beanbo/HPControl/releases/latest)

![HPControl overview showing four toner levels, paper, page count and print queue with sample data](docs/images/hpcontrol-overview.png)

## Get started

1. Choose the per-user installer or run the standalone EXE. Both are unsigned. Compare the file’s SHA-256 hash with `SHA256SUMS` before running it.
2. Add the printer in Windows, then select it under **Devices**. For a network printer, try **Connect by IP** if discovery misses it. Windows needs a compatible print driver.
3. Use **Scan → Scanner** to preview a page or import an image. Save your work before quitting. Closing the window normally leaves HPControl in the system tray. Use **Quit** in the tray menu to exit.

## What you can do

- **Two-sided scans** — In **Scan → Two sides**, scan the fronts, flip the stack and scan the backs. Check the first and last pairs. Reverse the back order or rotate the backs 180° if needed. Combine becomes available when the counts match.
- **Searchable documents** — **Scan → OCR** uses Windows OCR locally for English and Russian. Check the suggested filename, review the text and export a searchable PDF, TXT or CSV. Verify table cells before using them.
- **ID and passport copies** — **Scan → ID copy** puts two sides or spreads on one A4 sheet. Adjust the crop handles and check the preview before saving or printing.
- **Economy printing** — Paste a dark screenshot into **Print & queue → Economy print**. Compare the lighter version with the original, then print it or save a PNG. The percentages describe image darkness.
- **Printer controls** — Check toner levels, usage history and low-toner alerts. Change print defaults, pause a job or cancel it.

## Quick scan shortcut

`Ctrl+Shift+S` starts a scan from any app while HPControl is running. In **Preferences → Quick scan shortcut**, type a combination or select **Record**, press the keys, then select **Apply**. **Esc** cancels recording. Switch it off to keep the binding for later, choose **Clear** to remove it or **Reset** to restore the default. If Windows rejects the new shortcut, the previous one stays active.

![Quick scan settings with Record, Apply, Clear and Reset](docs/images/hpcontrol-shortcut.png)

## Compatibility and data

The interface is available in English and Russian. OCR needs the corresponding Windows language components. Device discovery and status were checked on an HP Color Laser MFP 179fnw. Scanning and printing workflows were tested with simulated scan jobs and a virtual printer. Support for eSCL, WIA, supplies and maintenance varies by model and driver.

Settings and toner history are stored in `%LOCALAPPDATA%\HPControl`. Scans default to `Pictures\HPControl Scans`. Use a trusted local network. Some printer protocols use plain HTTP. Password-protected maintenance requires a trusted HTTPS certificate. HPControl is not affiliated with HP.

[Build and test](BUILDING.md) · [Report an issue](https://github.com/beanbo/HPControl/issues) · [Third-party notices](THIRD-PARTY-NOTICES.txt)
