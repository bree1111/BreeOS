# BreeOS

**A little operating system for the M5Stack Cardputer ADV.**

BreeOS is a lightweight, minimalist custom firmware project that transforms the Cardputer ADV into a pocket-sized personal media device.

BreeOS brings together voice recording, music playback, note-taking, and wireless file management in one compact device.

## Features

- 🎙️ **Voice Recording** — Record voice memos with MP3 encoding.
- 🎵 **Music Player** — Browse your MicroSD music library and play MP3, FLAC, WAV, and AAC audio files.
- 🔀 **Shuffle Playback** — Randomize your listening queue, with shuffle preferences saved between sessions.
- 🎧 **Playback Controls** — Pause, resume, skip tracks, seek through supported formats, and adjust volume.
- 📂 **Music Library** — Browse music folders and subfolders, or play all tracks in a directory.
- 📝 **Built-in Notepad** — Write and save text notes automatically, with periodic autosaving.
- 📡 **Wireless File Transfer** — Transfer recordings and notes wirelessly through a web browser.
- 🕒 **System Clock** — Automatic time synchronization over Wi-Fi.
- ⚙️ **System Settings** — Customize display brightness, screen timeout, audio volume, microphone gain, accent colors, time zone, and clock format.

## Hardware

- M5Stack Cardputer ADV
- MicroSD card

## Installation

Precompiled firmware binaries are available under [Releases](https://github.com/bree1111/BreeOS/tree/main/releases).

1. Download the latest BreeOS firmware `.bin` file.
2. Flash the firmware to your Cardputer ADV using a compatible ESP32 flashing tool.
3. Insert your MicroSD card.
4. Create a `/music` folder on your MicroSD card and add your audio files.
5. Power on your device.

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

## MicroSD Card Structure

BreeOS automatically creates the folders it needs:

```text
/
├── rec/       Voice recordings
├── notes/     Text notes
└── music/     Music library
    ├── artist/
    │   └── album/
    │       └── songs.mp3
    └── songs.flac
```

Music folders and subfolders are browsable directly from the device.

## License

BreeOS is released under the MIT License. See [LICENSE](LICENSE) for details.

## Screenshots

![Menu Voice](assets/menu-voice.bmp)
![Menu Notepad](assets/menu-notepad.bmp)
![Menu Music](assets/menu-music.bmp)
![Menu Weather](assets/menu-weather.bmp)
![Menu Transfer](assets/menu-transfer.bmp)
![Menu Settings](assets/menu-settings.bmp)
![Menu System](assets/menu-system.bmp)
![Voice Memos](assets/voice-memos.bmp)
![Voice Memo Now Playing](assets/voice-playing.bmp)
![Recording](assets/recording.bmp)
![Notepad](assets/notepad.bmp)
![Music List](assets/music-list.bmp)
![Music Now Playing](assets/music-playing.bmp)
![Weather](assets/weather-1.bmp)
![Weather 2](assets/weather-2.bmp)
![Weather 3](assets/weather-3.bmp)
![System Info](assets/system-info.bmp)
![Settings](assets/settings.bmp)
![File Transfer](assets/file-transfer.bmp)

Made with ❤️ by Bree.
