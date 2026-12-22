# BreeOS

**A little operating system for the M5Stack Cardputer ADV.**

BreeOS is a lightweight, minimalist custom firmware project that transforms the Cardputer ADV into a pocket-sized personal companion.

Combining voice recording, music playback, note-taking, weather forecasts, system monitoring, and wireless file management, BreeOS brings a collection of everyday tools together in one compact device.

## Features

- 🎙️ **Voice Recording** — Record voice memos with MP3 encoding, live audio visualization, and recording pause functionality.
- 🎵 **Music Player** — Browse your MicroSD music library and play MP3, FLAC, WAV, and AAC audio files.
- 🔀 **Shuffle Playback** — Randomize your listening queue, with shuffle preferences saved between sessions.
- 🎧 **Playback Controls** — Pause, resume, skip tracks, seek through supported formats, and adjust volume.
- 📂 **Music Library** — Browse music folders and subfolders, or play all tracks in a directory.
- 📝 **Built-in Notepad** — Write and save text notes automatically, with periodic autosaving and timestamp insertion.
- 🌤️ **Weather Forecasts** — View current conditions, temperature, feels-like temperature, humidity, wind speed, gusts, precipitation probability, UV index, sunrise, and sunset.
- 📅 **7-Day Forecast** — Check upcoming weather conditions, daily highs and lows, and precipitation chances.
- 🌎 **Location Support** — Search for locations by city or US ZIP code and save your preferred forecast location.
- 🌡️ **Temperature Units** — Switch between Fahrenheit and Celsius, with corresponding wind speed units.
- 🖥️ **System Information** — View hardware specifications, processor details, firmware version, flash usage, SDK version, battery status, SD card storage, uptime, and available memory.
- ⌨️ **System Terminal** — Run built-in commands to inspect battery, memory, uptime, Wi-Fi connectivity, IP configuration, time, and storage.
- 📡 **Wireless File Transfer** — Transfer voice recordings, notes, and screenshots wirelessly through a web browser on the same Wi-Fi network.
- 🕒 **System Clock** — Automatic time synchronization over Wi-Fi, with configurable time zones and 12/24-hour formats.
- 📸 **Screenshot Capture** — Capture the current screen and save screenshots as BMP files directly to your MicroSD card (GO Btn).
- ⚙️ **System Settings** — Customize display brightness, screen timeout, audio volume, microphone gain, accent colors, time zone, clock format, and Wi-Fi credentials.

## Hardware

- M5Stack Cardputer ADV
- MicroSD card
- Wi-Fi connection for weather, clock synchronization, and wireless file transfer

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
├── rec/           Voice recordings
├── notes/         Text notes
├── music/         Music library
│   ├── artist/
│   │   └── album/
│   │       └── songs.mp3
│   └── songs.flac
└── screenshots/   Captured screenshots
```

Music folders and subfolders are browsable directly from the device.

## Weather

Weather forecasts are powered by [Open-Meteo](https://open-meteo.com/).

Select a city or US ZIP code to configure your forecast location. BreeOS retrieves current conditions and a seven-day forecast whenever you open the Weather application.

Weather information includes:
- Current temperature and conditions
- Daily high and low temperatures
- Precipitation probability
- Feels-like temperature
- Relative humidity
- Wind speed, direction, and gusts
- UV index
- Sunrise and sunset times

## System Terminal

The built-in System application provides a hardware information dashboard and a simple command interface.

Available commands:

| Command | Description |
|---|---|
| `help` | Display available commands |
| `battery` | Battery percentage and voltage |
| `uptime` | Device uptime |
| `memory` | Heap memory statistics |
| `wifi` | Wi-Fi connection and signal information |
| `ip` | Local IP and gateway addresses |
| `time` | Current date and time |
| `storage` | MicroSD storage information |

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

## License

BreeOS is released under the MIT License. See [LICENSE](LICENSE) for details.

---

Made with ❤️ by Bree.
