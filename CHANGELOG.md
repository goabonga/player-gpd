# Changelog

All notable changes to this project are documented in this file.
The format is based on [Keep a Changelog](https://keepachangelog.com/).

## [0.4.0] - 2026-12-31

### Added

- **config**: read what the buttons of a Bluetooth device do (`f6a2d75`)
- **remote**: follow the buttons bluetooth-gpd tells about (`f13403b`)
- **ui**: let the buttons of a Bluetooth device drive the playback (`a184189`)
- **cli**: leave the Bluetooth buttons alone with --no-remote (`2f75bdc`)

## [0.3.0] - 2026-12-31

### Added

- **decoder**: decode the audio of a media file with FFmpeg (`13ece97`)
- **decoder**: compute the envelope of a track in a thread (`e4287d7`)
- **audio**: play the audio of a media file through SDL2 (`42dc6e1`)
- **playlist**: add a queue of media files (`9bc4b9c`)
- **ui**: open a file or a folder and play it (`8a9d5d8`)
- **cli**: play the file or folder given on the command line (`cfec7c2`)
- **ui**: pause and resume with the space key (`582b98f`)
- **ui**: seek in the track with the keys and the mouse (`d45d46c`)
- **config**: accept Shift+Left and Shift+Right as shortcuts (`a273968`)
- **ui**: seek by ten seconds with the shifted arrows (`7b063d7`)
- **ui**: move to the next and the previous track (`882f8ee`)
- **ui**: show the playlist in a panel and choose a track (`7108cf2`)
- **ui**: set the volume with the up and down keys (`12b5ff2`)
- **ui**: mute and unmute with the m key (`577b3ab`)
- **ui**: zoom the waveform with + and - around the play position (`2e576a0`)
- **video**: decode the picture of a media file in step with a clock (`9a4ea5b`)
- **video**: show a magnified part of the picture (`ce84cf9`)
- **video**: draw a picture on the terminal with chafa (`b3d0a0c`)
- **video**: put the pictures on the terminal from a thread (`db1496c`)
- **ui**: show the picture of a video above its waveform (`c4b9264`)
- **cli**: choose how the pictures are drawn with --graphics (`b3b4753`)
- **ui**: zoom and pan the picture of a video (`db04e57`)
- **ui**: give the whole terminal to the picture with f (`9b3b866`)
- **decoder**: read a media file from an address (`eb4869d`)
- **video**: read the picture from an address (`93db30f`)
- **ui**: play an address given as the path (`998b4ac`)
- **cli**: tell in the help that the path can be an address (`df0cf80`)
- **audio**: fall back to ALSA when SDL has no output (`9a98edb`)
- **cli**: choose the sound output with --audio (`e6c4fac`)
- **video**: hand the pictures in full size to a sink (`88e100d`)
- **video**: show the pictures in a full screen window (`67bbadc`)
- **ui**: open the full screen in a window of the display (`29e0c44`)
- **cli**: keep the full screen in the terminal with --no-window (`63a3eda`)

## [0.2.1] - 2026-12-31

### Fixed

- **ui**: show the brand icon alone in the header (`a24c90e`)

## [0.2.0] - 2026-12-31

### Added

- **ui**: show a brand icon at the left of the header (`bcd94b4`)

## [0.1.0] - 2026-12-30

### Added

- add the player-gpd cli printing its version, built with make (`1b6a99c`)
- **ui**: open the player-gpd interface between the ctui tab and status bars (`5482e96`)
- **help**: show the keyboard shortcuts on F1 in a closable dialog (`2b48ac2`)
- **config**: read the keybindings and the theme from config.toml (`349a94c`)
