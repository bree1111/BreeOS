# BreeOS

**A little operating system for the M5Stack Cardputer ADV.**

BreeOS is a lightweight, minimalist custom firmware project that transforms the Cardputer ADV into a pocket-sized personal media device.

BreeOS brings together voice recording, music playback, note-taking, photo viewing, weather, system information, and wireless file management in one compact device.

## Features

- 🎙️ **Voice Recording** — Record voice memos with MP3 encoding.
- 🎵 **Music Player** — Browse your MicroSD music library and play MP3, FLAC, WAV, and AAC audio files.
- 🔀 **Shuffle Playback** — Randomize your listening queue.
- 🎧 **Playback Controls** — Pause, resume, skip tracks, seek through MP3 and WAV files, and adjust volume.
- 📂 **Music Library** — Browse music folders and subfolders, or play tracks directly from the file manager.
- 📝 **Built-in Notepad** — Write and save text notes, with automatic saving and date/time insertion.
- 🏠 **Home Screen** — A personalized dashboard featuring a large clock, date, weather, battery level, available storage, and a greeting.
- 🌱 **Sprout** — A little green companion who blinks, sleeps at night, carries an umbrella in the rain, and reacts when the battery is low.
- 📁 **File Manager** — Browse and manage the MicroSD card. Open, rename, copy, cut, paste, delete, and create folders, view file information, and check storage usage.
- 📄 **Text File Editing** — Preview text files and edit short files directly on the device.
- 🖼️ **Photo Viewer** — Browse JPG, PNG, BMP, and GIF images stored in `/images` and `/screenshots`.
- 🌦️ **Weather** — View current conditions, temperature, feels-like temperature, humidity, wind, precipitation probability, UV index, sunrise, sunset, and a seven-day forecast.
- 📍 **Location Search** — Find weather information by city or US ZIP code.
- 🖥️ **System Information** — View firmware version, build date, chip information, CPU frequency, flash size, firmware size, battery level, SD card storage, Wi-Fi status, uptime, and available memory.
- ⌨️ **System Commands** — Access system information, memory, battery, storage, network details, and other utilities through a built-in command interface.
- 📡 **Wireless File Transfer** — Upload and download files through a web browser over Wi-Fi.
- 🕒 **System Clock** — Automatic time synchronization over Wi-Fi.
- ⚙️ **System Settings** — Customize display brightness, screen timeout, audio volume, microphone gain, accent colors, time zone, and clock format.
- 📸 **Screenshots** — Capture screenshots using the Cardputer's G0 button.

## Installation

BreeOS is currently in beta. Precompiled firmware binaries are available under [Releases](https://github.com/bree1111/BreeOS/tree/main/releases).

### Install with M5Launcher

1. Download `BreeOS.bin`.
2. Copy `BreeOS.bin` to a FAT32-formatted MicroSD card.
3. Insert the card into your Cardputer ADV.
4. Open **SD** in M5Launcher.
5. Select `BreeOS.bin` and choose **Install**.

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

## Controls

| Where | Keys |
|---|---|
| Home screen | `Enter`, `,` or `/` opens the menu. `r` updates weather. |
| Menu | `,` `/` move, `Enter` opens, `` ` `` returns home. |
| Lists | `;` `.` move, `Enter` opens, `` ` `` goes back. |
| Voice memos | `r` rename, `Del` delete. `Space` pauses, `Enter` saves a recording. |
| Memo playback | `Space` pause, `,` `/` skip, `;` `.` volume, `` ` `` stop. |
| Notes | `` ` `` saves, `Tab` adds date and time, `Fn` + `,` `/` moves the cursor. |
| Music | `Space` pause, `,` `/` track, `[` `]` seek (MP3, WAV), `s` shuffle. |
| Photos | `,` `/` previous and next, `Space` hides the caption. |
| Files | `m` menu, `r` rename, `n` new folder, `i` info, `Del` delete. |
| Weather | `,` `/` pages, `Tab` location, `u` units, `r` reload. |
| G0 button | Click for a screenshot. Hold on the home or menu screen to rotate the display. |

## MicroSD Card Structure

BreeOS uses the following folders:

```text
/
├── rec/           Voice recordings
├── notes/         Text notes
├── music/         Music library
│   ├── artist/
│   │   └── album/
│   │       └── songs.mp3
│   └── songs.flac
├── images/        Photos and images
└── screenshots/  Saved screenshots
```

## Good to Know

- Wi-Fi credentials can be configured in Settings. Wi-Fi is needed for clock synchronization, weather, and File Transfer.
- Weather data is retrieved from Open-Meteo.
- Weather lookups and File Transfer are not encrypted. Only use File Transfer on a trusted network.
- Your Wi-Fi password is stored unencrypted on the device.
- Deleting a folder in Files removes everything inside it.
- Progressive JPEG and WebP images are not supported.
- Very large images may be slow to load or fail to display.
- Back up your MicroSD card regularly, especially while using beta firmware.

## Screenshots

![Home Screen](assets/home-screen.bmp)
![Menu Voice](assets/menu-voice.bmp)
![Menu Notepad](assets/menu-notepad.bmp)
![Menu Music](assets/menu-music.bmp)
![Menu Photos](assets/menu-photos.bmp)
![Menu Files](assets/menu-files.bmp)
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
![File Manager](assets/file-manager.bmp)
![File Manager 2](assets/file-manager-2.bmp)
![Weather](assets/weather-1.bmp)
![Weather 2](assets/weather-2.bmp)
![Weather 3](assets/weather-3.bmp)
![System Info](assets/system-info.bmp)
![Settings](assets/settings.bmp)
![File Transfer](assets/file-transfer.bmp)

## Credits and License

BreeOS is released under the **GNU General Public License v3.0**. See `LICENSE` for details.

BreeOS uses the following projects and services:

- [ESP8266Audio](https://github.com/earlephilhower/ESP8266Audio) — GPL-3.0
- [codec-shine / Shine MP3 encoder](https://github.com/toots/shine) — LGPL
- [AnimatedGIF](https://github.com/bitbank2/AnimatedGIF) by bitbank2 — Apache-2.0
- [M5Cardputer](https://github.com/m5stack/M5Cardputer), [M5Unified](https://github.com/m5stack/M5Unified), and [M5GFX](https://github.com/m5stack/M5GFX) by M5Stack and contributors
- [Open-Meteo](https://open-meteo.com) — Weather data, CC BY 4.0
- [Zippopotam.us](https://zippopotam.us) — ZIP code lookup

---

Made with ❤️ by Bree.
