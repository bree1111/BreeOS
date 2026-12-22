# BreeOS

**A little operating system for the M5Stack Cardputer ADV.**

BreeOS is a lightweight, minimalist custom firmware project that transforms the Cardputer ADV into a pocket-sized personal audio recorder and notepad.

Designed around simplicity and everyday usefulness, BreeOS brings together voice recording, audio playback, note-taking, and wireless file management in one compact device.

## Features

- 🎙️ **Voice Recording** — Record voice memos with MP3 encoding.
- 🎧 **Audio Playback** — Listen to your recordings directly on the device.
- 📝 **Built-in Notepad** — Write and save text notes automatically.
- 📡 **Wireless File Transfer** — Transfer files wirelessly through a web browser.
- 🕒 **System Clock** — Automatic time synchronization over Wi-Fi.
- ⚙️ **System Settings** — Customize display, audio, and system preferences.

## Hardware

- M5Stack Cardputer ADV
- MicroSD card

## Installation

Precompiled firmware binaries are available under [Releases](../../releases).

1. Download the latest BreeOS firmware `.bin` file.
2. Flash the firmware to your Cardputer ADV using a compatible ESP32 flashing tool.
3. Insert your MicroSD card.
4. Power on your device.

## Building from Source

BreeOS uses [PlatformIO](https://platformio.org/) and the Arduino framework.

Clone the repository:

```bash
git clone https://github.com/bree1111/BreeOS.git
cd BreeOS
```

Build the firmware:

```bash
pio run
```

## License

BreeOS is released under the MIT License. See [LICENSE](LICENSE) for details.

![Menu Voice](assets/menu-voice.jpg)
![Menu Notepad](assets/menu-notepad.jpg)
![Menu Music](assets/menu-music.jpg)
![Menu Transfer](assets/menu-transfer.jpg)
![Menu Settings](assets/menu-settings.jpg)
![Voice Memos](assets/voice-memos.jpg)
![Voice Memo Now Playing](assets/now-playing.jpg)
![Recording](assets/recording.jpg)
![Notepad](assets/notepad.jpg)
![Writing a note](assets/writing-note.jpg)
![Music List](assets/music-list.jpg)
![Music Now Playing](assets/music-now-playing.jpg)
![Settings](assets/settings.jpg)
![File Transfer](assets/file-transfer.jpg)

Made with ❤️ by Bree.
