# player-gpd

[![ci](https://github.com/goabonga/player-gpd/actions/workflows/ci.yml/badge.svg)](https://github.com/goabonga/player-gpd/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/goabonga/player-gpd)](https://github.com/goabonga/player-gpd/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Terminal player for audio and video, built on ctui.

## Requirements

- a C11 compiler (gcc or clang) and a C++11 compiler (g++ or clang++);
- [ctui](https://github.com/goabonga/ctui) >= 0.2.0, ncursesw, json-c,
  toml11, FFmpeg (libavformat, libavcodec, libavutil, libswresample,
  libswscale), SDL2, chafa and alsa-lib, found with `pkg-config`;
- Python 3 for the interface tests.

## Usage

```bash
player-gpd [--graphics MODE] [--audio OUTPUT] [--no-window] [--no-remote] [PATH]
player-gpd --help
player-gpd --version
player-gpd --dump-config
player-gpd --check-config
```

`PATH` is an audio or video file, an address (`https://...`) or a folder to
play at startup. Without it, press `o` to choose a file or a folder. A file is played; the media files
of a folder and of its sub-folders are queued in name order and played one
after the other. The interface shows the title, artist and album tags of the
track, its waveform with the play position, and the elapsed and total times.
The waveform fills in while the track is read in the background. A file
that cannot be played is reported and skipped.

The picture of a video file is shown in the terminal, in step with the
sound, above a waveform that starts sixteen times closer, around the play
position; the seek keys then keep their one second step whatever the zoom.

The sound goes to SDL, or to the ALSA default device when SDL has no
output; the `PLAYER_GPD_ALSA_DEVICE` environment variable names another
ALSA device. A video plays without sound, and says so, when no audio output
can be opened; a track without picture is then reported and skipped.

The full screen of a video opens a window on the display of the machine
the player runs on, even from an ssh session or tmux, while the terminal
goes on as before; `Esc`, `f` or `q` in the window, or the full screen key
in the terminal, close it, and it stays open from a video to the next. The
`PLAYER_GPD_DISPLAY` environment variable names the display to use (`:0`
for X11, `wayland-0` for Wayland). Without a display, or with
`--no-window`, the terminal shows the picture and its progress alone.

An address is read a piece at a time, without waveform. It is given up
after ten seconds without data, and the connection is made again when it
drops.

`--graphics MODE` chooses how the pictures are drawn: `auto` (the default),
`symbols` (block characters), `sixel`, `sixel-tmux` (sixel passed through
tmux, which needs `set -g allow-passthrough on`) or `kitty`. The
`PLAYER_GPD_GRAPHICS` environment variable sets the default. With `auto`,
the terminal is used for what it announces, and asked whether it has sixel
graphics when it only announces characters; under tmux, block characters are
used. An unknown mode is an error (exit status 2).

`--audio OUTPUT` chooses what plays the sound: `auto` (SDL, then ALSA; the
default), `sdl` or `alsa`. The `PLAYER_GPD_AUDIO` environment variable sets
the default. An unknown output is an error (exit status 2).

`--no-remote` does not follow the [Bluetooth buttons](#bluetooth-buttons)
for this run, whatever the configuration says.

In the dialog, `Up` and `Down` move, `Enter` opens a folder or chooses a
file, `Space` chooses the highlighted folder, `Backspace` goes to the parent
folder, `.` shows the hidden entries and `Esc` cancels.

## Keys

| Default keys | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |
| `o` | open a file or a folder |
| `Space` | pause or resume; play again a track that ended |
| `Left`, `Right` | seek 1 second back, forward, halved by each zoom level of a track without picture (15 ms at 64x) |
| `Home` | restart the track |
| `Shift+Left`, `Shift+Right` | seek 10 seconds back, forward |
| `n`, `b` | next track, previous track (`b` restarts a track played for more than 3 seconds) |
| `l` | show or hide the playlist |
| `k`, `j`, `PageUp`, `PageDown` | choose a track of the playlist |
| `Enter` | play the chosen track |
| `Up`, `Down` | volume up, down (the volume of the player itself, 80% at start) |
| `m` | mute or unmute (a volume key unmutes too) |
| `+`, `=`, `-` | zoom in, out: on the picture of a video (1x to 8x), else on the waveform (1x to 64x, around the play position) |
| `>`, `<` | zoom in, out on the waveform, also under a video |
| `w`, `a`, `s`, `d` | move up, left, down, right in the zoomed picture |
| `0` | show the whole picture |
| `f` | full screen for a video, in a window of the display or else in the terminal; again to leave it |

The keys can be changed in the [configuration](#configuration).

Opening a folder shows its playlist, where the track being played is marked.
A click on the waveform seeks to the point under the pointer, a click on a
track of the playlist plays it, the wheel over the playlist moves the
choice, and the wheel over the picture of a video zooms it.

## Bluetooth buttons

The playback buttons of the headsets and speakers that
[bluetooth-gpd](https://github.com/goabonga/bluetooth-gpd) connects drive
the player. bluetooth-gpd does not use BlueZ, so the player follows its
daemon itself: it reads the control socket of `bluetooth-daemon`,
`/run/bluetooth/bluetooth.sock` (`bluetooth.sock` in the folder of the
`BLUETOOTH_RUNTIME_DIR` environment variable when it is set), which the
users of the group `bluetooth` can open, and needs a daemon that tells
about the buttons (the `button` record of its control protocol). Nothing
is sent to the daemon.

Pair and connect the device with `bluetooth`. The player says when the
buttons start being followed and when the daemon goes away; it looks for
the daemon every two seconds and plays as before without it. The shortcuts
dialog lists the buttons with what each one does, and tells whether they
are `followed`, waiting for the daemon (`no daemon`) or `off`.

| Button | Default action |
| --- | --- |
| `play`, `pause`, `stop` | `pause`: pause or resume, whichever is sent (a headset sends play or pause from what it believes is being played) |
| `next`, `previous` | `next`, `previous` |
| `rewind`, `forward` | `seek_back_long`, `seek_forward_long` |
| `volume_up`, `volume_down` | `volume_up`, `volume_down` |
| `mute` | `mute` |

A button acts while a dialog is open too. What was pressed before the
player started is not played back. The volume buttons of a device that
keeps its own volume, as most headsets do, change that volume in
bluetooth-gpd and are not told to the player. A remote control that is a
keyboard (Bluetooth HID) is not followed this way: its keys are those of a
keyboard, which `[keybindings]` binds when the terminal passes them on.

## Configuration

player-gpd reads `$XDG_CONFIG_HOME/player-gpd/config.toml` (by default
`~/.config/player-gpd/config.toml`) when it exists. Values left out keep their
defaults; an invalid file stops player-gpd with a message.

```bash
mkdir -p ~/.config/player-gpd
player-gpd --dump-config > ~/.config/player-gpd/config.toml   # start from the defaults
player-gpd --check-config                                 # validate the file
```

`[keybindings]` binds each action to a shortcut or to a list of up to four:
a printable character (`q`, `?`), `Ctrl+A` to `Ctrl+Z`, `F1` to `F24`, `Up`,
`Down`, `Left`, `Right`, `Shift+Left`, `Shift+Right`, `Home`, `End`,
`PageUp`, `PageDown`, `Enter`, `Tab`, `Space`, `Backspace` or `Delete`. An empty list disables an action, except
`quit`; a key cannot be bound to two actions.

The actions are `help`, `quit`, `open`, `pause`, `seek_back`, `seek_forward`, `restart`, `seek_back_long`, `seek_forward_long`, `next`, `previous`, `playlist`, `track_up`, `track_down`, `page_up`, `page_down`, `play_selected`, `volume_up`, `volume_down`, `mute`, `zoom_in`, `zoom_out`, `wave_zoom_in`, `wave_zoom_out`, `pan_up`, `pan_left`, `pan_down`, `pan_right`, `zoom_reset`, `fullscreen`.

`[remote]` is about the [Bluetooth buttons](#bluetooth-buttons):
`enabled = false` stops following them, and each button (`play`, `pause`,
`stop`, `next`, `previous`, `rewind`, `forward`, `volume_up`, `volume_down`,
`mute`) is given the action it asks, among `pause`, `seek_back`,
`seek_forward`, `restart`, `seek_back_long`, `seek_forward_long`, `next`,
`previous`, `volume_up`, `volume_down` and `mute`, or `""` for none.

`[theme]` sets the colours (`foreground`, `background`, `bar`, `dark`, `soft`,
`inactive`, `text`, `green`, `red`, `yellow`, `info`, `green_bright`,
`yellow_bright`, `red_bright`, `accent`, `cyan`, `black`), each as an
xterm-256 index (`-1` is the terminal default), a colour name (`red`,
`bright_blue`, `default`) or `#RRGGBB`.

[examples/config.toml](examples/config.toml) lists every setting with its
default value.

## Build

```bash
make
./build/player-gpd --version
```

`make install` installs the binary under `$(PREFIX)/bin` (default
`/usr/local`) and the manual page under `$(PREFIX)/share/man/man1`, honouring
`DESTDIR`; `man ./doc/player-gpd.1` reads it from the sources.
`make uninstall` removes the files `make install` put there.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.
The interface tests drive the program in a pseudo-terminal.
`make test` also stages `make install` and checks the manual page.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE)
