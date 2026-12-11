# Installing RoomMatch

RoomMatch is a reverb that sets itself from a room recording: drop an impulse response, or a voice recorded in the
room, on its window. Each download holds the plug-in, a standalone app, and everything they need (the network and
ONNX Runtime are inside; nothing is downloaded at run time).

| Download | Formats | Runs on |
|---|---|---|
| `RoomMatch-<version>-macOS.zip` | VST3, AU, Standalone app | macOS 14 or later, Apple silicon (M1 and later) |
| `RoomMatch-<version>-Windows.zip` | VST3, Standalone | Windows 10 or 11, 64-bit |
| `RoomMatch-<version>-Linux.tar.gz` | VST3, Standalone | 64-bit Linux (x86-64), built on Ubuntu 22.04 |

Set your audio interface or host to **48 kHz**: the reverb is defined at 48 kHz and is not resampled yet (at
44.1 kHz it plays about 9 % longer and lower, and the plug-in says so).

## macOS

1. Unzip. Copy `RoomMatch.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and `RoomMatch.component` to
   `~/Library/Audio/Plug-Ins/Components/`. `RoomMatch.app` can go anywhere, for example `/Applications`.
2. The download is not notarised by Apple, so macOS quarantines it and hosts may call it damaged. Clear the
   quarantine once, in Terminal:
   ```sh
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/RoomMatch.vst3 ~/Library/Audio/Plug-Ins/Components/RoomMatch.component
   xattr -dr com.apple.quarantine /Applications/RoomMatch.app
   ```
3. Rescan plug-ins in your host. If the AU does not appear: `killall -9 AudioComponentRegistrar`.

## Windows

1. Unzip. Copy the whole `RoomMatch.vst3` folder to `C:\Program Files\Common Files\VST3\`.
2. The standalone app is the `RoomMatch` folder: keep `RoomMatch.exe` together with the files and the `models`
   folder beside it. Windows SmartScreen may warn the first time, because the app is not signed: More info > Run
   anyway.
3. Rescan plug-ins in your host.

## Linux

1. Extract. Copy the `RoomMatch.vst3` folder to `~/.vst3/`.
2. The standalone app is the `RoomMatch` folder: keep the `RoomMatch` program with the library and the `models`
   folder beside it, and run `./RoomMatch`. It uses ALSA (or JACK through ALSA).
3. Rescan plug-ins in your host (REAPER, Bitwig, Ardour and others load VST3).

## Using it

- It opens on a built-in example room. **Match** a file (drop it on the window, or Match a file...), choosing
  whether it is an impulse response or reverberant speech; or pick a room from **Examples**.
- **Tune** fixes a match by hand: decay and tone per octave, with how far each octave is from the room, and the
  decay curve of each octave. **Engine** opens the reverb itself: delay lines, mixing angles, early reflections.
- **Hear** switches between the measured room, the match and the dry sound; **Play** feeds it a built-in voice,
  drums or clicks; **Listen** matches the room you are in from your voice; **Learn** is a short tour of how it works.

## Limits

- Reverberant recordings must be speech: the network was trained on speech, so music matches poorly.
- Rooms that ring longer than about 4 s decay sooner in the match (the plug-in says so).
- Not built yet: resampling, preset and WAV export. AAX and RTAS are not offered (RTAS was retired by Avid; AAX
  needs Avid's developer programme).

## Licences

- Code: GNU AGPLv3 (`LICENSE`); third-party code in `THIRD_PARTY.md`.
- Network weights: CC BY-NC 4.0 (`models/roomnet-2026-10/WEIGHTS-LICENSE.md`): **non-commercial use only**.
- Built-in example rooms and sounds: see `assets/examples/CREDITS.md` and the README.
