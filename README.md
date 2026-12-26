# BreeOS

**A little operating system for the M5Stack Cardputer ADV.**

BreeOS is a lightweight, minimalist custom firmware project that transforms the Cardputer ADV into a pocket-sized personal media device.

BreeOS brings together voice recording, music playback, note-taking, photo viewing, weather, system information, wireless file management, and power-saving features in one compact device.

## Features

- 🎙️ **Voice Recording** — Record voice memos with MP3 encoding.
- 🎵 **Music Player** — Browse your MicroSD music library and play MP3, FLAC, WAV, and AAC audio files.
- 🔀 **Shuffle Playback** — Randomize your listening queue.
- 🎧 **Playback Controls** — Pause, resume, skip tracks, seek through supported formats, adjust volume and add favorites.
- 🎶 **Background Music** — Keep music playing while navigating other BreeOS screens. The home screen displays current playback information, including the song playing or paused.
- 📂 **Music Library** — Browse music folders and subfolders, or play tracks directly from the file manager.
- 📝 **Built-in Notepad** — Write and save text notes automatically, with date and time insertion. Auto-saving features when battery is running low.
- 🏠 **Home Screen** — A personalized dashboard featuring a large clock, date, weather, battery level, available storage, song (playing or paused) and a greeting.
- 🌱 **Sprout** — A little green companion who blinks, sleeps at night, carries an umbrella in the rain, and reacts when the battery is low. Sprout also wears headphones and dances while music plays.
- ❤️ **Sprout Interactions** — Pet Sprout, feed it cookies, make it jump, and chat with it. Pet it 25 times to discover a surprise.
- 📁 **File Manager** — Browse and manage the MicroSD card. Open, rename, copy, cut, paste, delete, and create folders, view file information, and check storage usage.
- 📄 **Text File Editing** — Preview text files and edit short files directly on the device.
- 🖼️ **Photo Viewer** — Browse JPG, PNG, BMP, and GIF images stored in `/images` and `/screenshots`.
- 🌦️ **Weather** — View current conditions, temperature, feels-like temperature, humidity, wind, precipitation probability, UV index, sunrise, sunset, and a seven-day forecast.
- 📍 **Location Search** — Find weather information by city or US ZIP code.
- 🖥️ **System Information** — View firmware version, build date, chip information, CPU frequency, flash size, firmware size, battery level, SD card storage, Wi-Fi status, uptime, and available memory.
- ⌨️ **System Commands** — Access system information, memory, battery, storage, network details, and other utilities through a built-in command interface.
- 📡 **Wireless File Transfer** — Upload and download files through a web browser over Wi-Fi.
- 🕒 **System Clock** — Automatic time synchronization over Wi-Fi.
- ⚙️ **System Settings** — Customize display brightness, screen timeout, audio volume, microphone gain, themes, time zone, clock format, sleep behavior and more.
- 🔋 **CPU Power Saving** — Automatically reduce processor speed when the display is off and the device is otherwise idle.
- 🌙 **Sleep Mode** — Automatically enter sleep state after a configurable period of inactivity to conserve battery power. Choose never, 5, 10, or 30 minutes in Settings. Press GO Btn to wake it.
- 🔇 **Audio Power Management** — Shut down the audio chip after recording and when nothing is playing to help eliminate unwanted headphone humming.

## Installation

BreeOS is currently in beta. Precompiled firmware binaries are available under [Releases](https://github.com/bree1111/BreeOS/tree/main/releases).

### Install with M5Launcher

1. Download `BreeOS-vx.x.x-Launcher.bin`.
2. Copy `BreeOS-vx.x.x-Launcher.bin` to a FAT32-formatted MicroSD card.
3. Insert the card into your Cardputer ADV.
4. Open **SD** in M5Launcher.
5. Select `BreeOS-vx.x.x-Launcher.bin` and choose **Install**.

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
| Home screen | `Enter`, `,` or `/` opens the menu. `i` help, `r` updates weather. |
| Sprout (home) | `h` pet, `f` feed, `j` jump, `c` chat. |
| Music (home) | `p` opens player or restarts last song, `Space` pause, `x` stop, `;` `.` volume. |
| Menu | `,` `/` move, `Enter` opens, `` ` `` returns home. (List style also accepts `;` `.` to move, and a letter key jumps straight to and opens that app: `r` Recorder, `n` Notepad, `m` Music, `t` Transfer, `s` Settings, `w` Weather, `i` System, `f` Files, `p` Photos.) |
| Lists | `;` `.` move, `Enter` opens, `` ` `` goes back. |
| Voice memos | `r` rename, `Del` delete. `Space` pauses, `Enter` saves a recording. |
| Memo playback | `Space` pause, `,` `/` skip, `;` `.` volume, `` ` `` stop. |
| Notes | `` ` `` saves, `Tab` adds date and time, `Fn` + arrows moves the cursor. |
| Music player | `Space` pause, `,` `/` track, `[` `]` seek (MP3, WAV), `s` shuffle, `r` repeat mode, `f` favorite, `x` stop, `` ` `` back (keeps playing). |
| Photos | `,` `/` previous and next, `Space` hides the caption, `z` zoom, `Del` delete. |
| Files | `m` menu, `r` rename, `n` new folder, `i` info, `Del` delete. |
| Weather | `,` `/` pages, `Tab` location, `u` units, `r` reload. |
| G0 button | Wake up from sleep. Click for a screenshot. Hold on the home or menu screen to rotate the display. |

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
- Music continues playing while navigating other screens. Press `` ` `` in the music player to return without stopping playback.
- The processor automatically slows down when the display is off and nothing is happening.
- Deep sleep starts after 10 minutes of inactivity by default. This can be changed under **Settings → Deep sleep**, with options for never, 5, 10, or 30 minutes.
- Only the **G0 button** wakes the device from deep sleep. The keyboard does not wake it.
- Waking from deep sleep restarts BreeOS at the home screen. The clock remains blank until Wi-Fi synchronizes the time.
- BreeOS stays awake while music is playing, a voice memo is being recorded or played, or File Transfer is open.
- Recording, memo playback, File Transfer, and deleting, renaming, or pasting files in Files stop background music.
- The audio chip is shut down after recording and whenever nothing is playing to help prevent unwanted humming. Please test with earbuds, as audio behavior can vary.
- File Transfer and weather lookups are **not encrypted**. Only use File Transfer on a network you trust.
- Your Wi-Fi password is stored unencrypted on the device.
- Deleting a folder in Files removes everything inside it.
- Progressive JPEG and WebP images are not supported.
- Very large images may be slow to load or fail to display.
- Beta firmware: back up your MicroSD card regularly.

## Credits and License

BreeOS is released under the **GNU General Public License v3.0**. See `LICENSE` for details.

BreeOS uses the following projects and services:

- ESP8266Audio (GPL-3.0)
- codec-shine / Shine MP3 encoder (LGPL)
- AnimatedGIF by bitbank2 (Apache-2.0)
- M5Cardputer, M5Unified, and M5GFX by M5Stack and contributors
- Weather data by [Open-Meteo.com](https://open-meteo.com) (CC BY 4.0)
- ZIP lookup by [Zippopotam.us](https://zippopotam.us)

## Screenshots

![Home Screen](assets/home-screen.bmp)
![Menu Recorder](assets/menu-recorder.bmp)
![Menu Music](assets/menu-music.bmp)
![Menu Notepad](assets/menu-notepad.bmp)
![Alternate Menu](assets/menu.bmp)
![Recording](assets/recording.bmp)
![Music Playing](assets/music-playing.bmp)
![Weather](assets/weather-1.bmp)
![Weather 2](assets/weather-2.bmp)
![Weather 3](assets/weather-3.bmp)
![File Manager](assets/file-manager.bmp)
![Settings](assets/settings.bmp)
![File Transfer](assets/file-transfer.bmp)

---

Made with ❤️ by Bree.
