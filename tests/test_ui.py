#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Drive the player-gpd interface in a pseudo-terminal: python3 test_ui.py BINARY."""

import fcntl
import math
import os
import pty
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
import unittest
import wave

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/player-gpd"


# What a picture is drawn with: a sixel or kitty image, or true colour cells.
PICTURE = rb"\x1bP|\x1b_G|[34]8;2;\d+;\d+;\d+"


class Daemon:
    """Stands for bluetooth-daemon on its control socket.

    It sends the snapshots of its state a test asks for: the button pressed
    last on a headset and the count of the presses so far.
    """

    def __init__(self):
        # A socket address is short: not under a long TMPDIR.
        self.folder = tempfile.mkdtemp(prefix="pgd-", dir="/tmp")
        self.client, self.button, self.presses = None, None, 0
        self.listen()

    def listen(self):
        self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.server.bind(os.path.join(self.folder, "bluetooth.sock"))
        self.server.listen(4)

    def accept(self, timeout=10):
        """Wait for the player and tell it the state; False if none came."""
        self.server.settimeout(timeout)
        try:
            self.client, _ = self.server.accept()
        except socket.timeout:
            return False
        self.tell()
        return True

    def tell(self):
        text = ("state\t0\t1\t1\t0\t0\t0\t0\n"
                "device\t01020304050600\t7\t0\tHeadset\n"
                "audio\t01020304050600\tstreaming\t50\tHeadset\n")
        if self.presses:
            text += f"button\t01020304050600\t{self.button}\t{self.presses}\n"
        self.client.sendall((text + "end\n").encode())

    def press(self, button):
        self.button, self.presses = button, self.presses + 1
        self.tell()

    def leave(self):
        """Go away, as when the service is stopped."""
        if self.client:
            self.client.close()
            self.client = None
        self.server.close()
        os.unlink(os.path.join(self.folder, "bluetooth.sock"))

    def close(self):
        if self.client:
            self.client.close()
        self.server.close()
        shutil.rmtree(self.folder, ignore_errors=True)


class UiTests(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.TemporaryDirectory()
        self.addCleanup(self.home.cleanup)
        self.music = os.path.join(self.home.name, "music")
        os.mkdir(self.music)

    def tone(self, name, seconds=0.3, rate=8000):
        """Write a WAV file of the music folder and return its path."""
        path = os.path.join(self.music, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        frames = b"".join(
            struct.pack("<h", int(12000 * math.sin(2 * math.pi * 440 * i / rate)))
            for i in range(int(rate * seconds))
        )
        with wave.open(path, "wb") as f:
            f.setnchannels(1)
            f.setsampwidth(2)
            f.setframerate(rate)
            f.writeframes(frames)
        return path

    def film(self, name, seconds=30, fps=10, width=64, height=48):
        """Write an uncompressed AVI of one colour, without sound."""
        path = os.path.join(self.music, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        image, frames = width * height * 3, int(seconds * fps)

        def u32(*values):
            return struct.pack(f"<{len(values)}I", *values)

        def u16(*values):
            return struct.pack(f"<{len(values)}H", *values)

        stream = (b"strlstrh" + u32(56) + b"vidsDIB " + u32(0) + u16(0, 0)
                  + u32(0, 1, fps, 0, frames, image, 0xFFFFFFFF, 0)
                  + u16(0, 0, width, height)
                  + b"strf" + u32(40, 40, width, height) + u16(1, 24)
                  + u32(0, image, 0, 0, 0, 0))
        header = (b"hdrlavih"
                  + u32(56, 1000000 // fps, image * fps, 0, 0x10, frames, 0, 1,
                        image, width, height, 0, 0, 0, 0)
                  + b"LIST" + u32(len(stream)) + stream)
        picture = b"00db" + u32(image) + bytes((90, 30, 200)) * (width * height)
        index = b"".join(b"00db" + u32(0x10, 4 + n * len(picture), image)
                         for n in range(frames))
        with open(path, "wb") as f:
            f.write(b"RIFF" + u32(4 + 8 + len(header) + 12 + frames * len(picture)
                                  + 8 + len(index)))
            f.write(b"AVI LIST" + u32(len(header)) + header)
            f.write(b"LIST" + u32(4 + frames * len(picture)) + b"movi")
            for _ in range(frames):
                f.write(picture)
            f.write(b"idx1" + u32(len(index)) + index)
        return path

    def configure(self, text):
        folder = os.path.join(self.home.name, "player-gpd")
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "config.toml"), "w") as f:
            f.write(text)

    def spawn(self, rows=24, columns=80, locale="C.UTF-8", args=(), **more):
        self.rows, self.columns = rows, columns
        pid, master = pty.fork()
        if pid == 0:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))
            # The dialogs start in the music folder; no sound card is needed.
            env = dict(os.environ, TERM="xterm-256color", LC_ALL=locale,
                       XDG_CONFIG_HOME=self.home.name, HOME=self.music,
                       SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="none-such",
                       # No Bluetooth daemon of the machine is followed.
                       BLUETOOTH_RUNTIME_DIR=self.home.name)
            env.update(more)
            os.execve(BINARY, [BINARY, *args], env)
        self.addCleanup(self.reap, pid, master)
        return pid, master

    def reap(self, pid, master):
        try:
            os.kill(pid, 9)
            os.waitpid(pid, 0)
        except (ChildProcessError, ProcessLookupError):
            pass
        os.close(master)

    def read_until(self, master, needle, timeout=10):
        data, end = b"", time.monotonic() + timeout
        while needle not in data:
            left = end - time.monotonic()
            if left <= 0:
                self.fail(f"{needle!r} not shown; got {data[-400:]!r}")
            ready, _, _ = select.select([master], [], [], left)
            if not ready:
                continue
            try:
                chunk = os.read(master, 4096)
            except OSError:
                break
            if not chunk:
                break
            data += chunk
        self.assertIn(needle, data)
        return data

    def shows(self, master, pattern, timeout=10):
        """Wait for a pattern on a screen that is drawn again whole.

        curses only sends the cells that changed, which can be a part of a
        word: a new terminal size has the whole screen sent again.
        """
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            while select.select([master], [], [], 0.05)[0]:
                os.read(master, 65536)  # what an earlier screen left
            self.columns += 1 if self.columns % 2 == 0 else -1
            size = struct.pack("HHHH", self.rows, self.columns, 0, 0)
            fcntl.ioctl(master, termios.TIOCSWINSZ, size)
            data, turn = b"", time.monotonic() + 0.3
            while time.monotonic() < turn and not re.search(pattern, data):
                if select.select([master], [], [], 0.05)[0]:
                    data += os.read(master, 65536)
            if re.search(pattern, data):
                return data
        self.fail(f"{pattern!r} not shown")

    def restore(self, master):
        """Give the terminal the size it started with, for the clicks."""
        if self.columns % 2:
            self.columns -= 1
            size = struct.pack("HHHH", self.rows, self.columns, 0, 0)
            fcntl.ioctl(master, termios.TIOCSWINSZ, size)
            self.still_running(None, master)

    def state(self, master, name):
        """Wait for a state of the playback in the footer."""
        return self.shows(master, rb"(?<!Now) " + name + rb" ")

    def wait_exit(self, pid, master, timeout=10):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                try:
                    os.read(master, 4096)
                except OSError:
                    pass
            done, status = os.waitpid(pid, os.WNOHANG)
            if done:
                return os.waitstatus_to_exitcode(status)
        self.fail("the interface did not exit")

    def test_shows_the_bars_and_quits_on_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"player-gpd")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_header_starts_with_the_brand_icon(self):
        pid, master = self.spawn()
        data = self.read_until(master, b"player-gpd")
        self.assertIn(" \uf04b ".encode(), data)
        self.assertNotIn(b"[>]", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_name_is_shown_once_in_the_footer(self):
        version = subprocess.run(
            [BINARY, "--version"], capture_output=True, check=True
        ).stdout.strip()
        pid, master = self.spawn()
        # The version ends the footer, drawn after the header.
        data = self.read_until(master, version)
        self.assertEqual(data.count(b"player-gpd"), 1)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_brand_is_an_ascii_tag_outside_utf8(self):
        pid, master = self.spawn(locale="C")
        data = self.read_until(master, b"player-gpd")
        self.assertIn(b" [>] ", data)
        self.assertNotIn("\uf04b".encode(), data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_quits_on_ctrl_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"player-gpd")
        os.write(master, b"\x11")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_requires_a_terminal(self):
        result = subprocess.run([BINARY], stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"an interactive terminal is required", result.stderr)

    def open_help(self, key=b"\x1bOP"):
        pid, master = self.spawn()
        self.read_until(master, b"player-gpd")
        os.write(master, key)
        self.read_until(master, b"shortcuts")
        return pid, master

    def still_running(self, pid, master, delay=0.3):
        end = time.monotonic() + delay
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                os.read(master, 4096)
            if pid and os.waitpid(pid, os.WNOHANG)[0]:
                return False
        return True

    def close_and_quit(self, pid, master, closing):
        os.write(master, closing)
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_f1_opens_the_shortcuts_and_esc_closes_them(self):
        pid, master = self.open_help()
        self.close_and_quit(pid, master, b"\x1b")

    def test_question_mark_opens_the_shortcuts_and_f1_closes_them(self):
        pid, master = self.open_help(b"?")
        self.close_and_quit(pid, master, b"\x1bOP")

    def test_q_in_the_shortcuts_closes_them_only(self):
        pid, master = self.open_help()
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_close_button_closes_the_shortcuts(self):
        helper = os.path.join(os.path.dirname(BINARY), "test_help")
        result = subprocess.run([helper, "--close", "24", "80"], capture_output=True, check=True)
        y, x = (int(n) + 1 for n in result.stdout.split())
        pid, master = self.open_help()
        click = f"\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m".encode()
        self.close_and_quit(pid, master, click)

    def test_the_configuration_binds_the_shortcuts(self):
        self.configure('[keybindings]\nquit = "x"\nhelp = "h"\n')
        pid, master = self.spawn()
        self.read_until(master, b"player-gpd")
        os.write(master, b"h")
        self.read_until(master, b"shortcuts")
        os.write(master, b"h")
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"x")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_an_invalid_configuration_stops_before_the_interface(self):
        self.configure("[colours]\n")
        pid, master = self.spawn()
        self.read_until(master, b"colours: unknown configuration table")
        self.assertEqual(self.wait_exit(pid, master), 1)

    def open_dialog(self, key=b"o"):
        pid, master = self.spawn()
        self.read_until(master, b"player-gpd")
        os.write(master, key)
        self.read_until(master, b"Open file or folder")
        return pid, master

    def test_o_opens_the_dialog_and_esc_closes_it(self):
        pid, master = self.open_dialog()
        self.close_and_quit(pid, master, b"\x1b")

    def test_q_in_the_dialog_closes_it_only(self):
        pid, master = self.open_dialog()
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_close_button_closes_the_dialog(self):
        helper = os.path.join(os.path.dirname(BINARY), "test_open")
        result = subprocess.run([helper, "--close", "24", "80"], capture_output=True, check=True)
        y, x = (int(n) + 1 for n in result.stdout.split())
        pid, master = self.open_dialog()
        click = f"\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m".encode()
        self.close_and_quit(pid, master, click)

    def test_a_chosen_file_is_played_to_its_end(self):
        self.tone("tone.wav", seconds=1)
        pid, master = self.open_dialog()
        os.write(master, b"\n")
        data = self.state(master, b"playing")
        self.assertNotIn(b"Open file or folder", data)
        self.assertIn(b"tone.wav", data)
        self.state(master, b"ended")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_chosen_folder_is_played_track_after_track(self):
        self.tone("album/1-first.wav", seconds=1)
        self.tone("album/2-second.wav", seconds=1)
        pid, master = self.open_dialog()
        os.write(master, b" ")
        self.shows(master, rb"1-first\.wav")
        self.shows(master, rb"2-second\.wav")
        self.state(master, b"playing")
        self.state(master, b"ended")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_file_that_cannot_be_played_is_reported(self):
        with open(os.path.join(self.music, "notes.txt"), "w") as f:
            f.write("this is not a media file\n")
        pid, master = self.open_dialog()
        os.write(master, b"\n")
        self.shows(master, rb"notes\.txt:")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_folder_without_media_is_reported(self):
        os.mkdir(os.path.join(self.music, "empty"))
        pid, master = self.open_dialog()
        os.write(master, b" ")
        self.shows(master, rb"no media file in")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_configuration_binds_the_open_key(self):
        self.configure('[keybindings]\nopen = "p"\n')
        pid, master = self.open_dialog(b"p")
        self.close_and_quit(pid, master, b"\x1b")

    def test_the_terminate_signal_restores_the_terminal(self):
        pid, master = self.spawn()
        self.read_until(master, b"player-gpd")
        os.kill(pid, 15)
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_file_argument_is_played(self):
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=1)])
        data = self.state(master, b"playing")
        self.assertIn(b"tone.wav", data)
        self.state(master, b"ended")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_folder_argument_is_played_track_after_track(self):
        self.tone("album/1-first.wav", seconds=1)
        self.tone("album/2-second.wav", seconds=1)
        pid, master = self.spawn(args=[os.path.join(self.music, "album")])
        self.shows(master, rb"1-first\.wav")
        self.shows(master, rb"2-second\.wav")
        self.state(master, b"ended")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_missing_argument_is_reported(self):
        pid, master = self.spawn(args=["/does/not/exist.wav"])
        self.shows(master, rb"cannot open /does/not/exist\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_space_pauses_and_resumes(self):
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=30)])
        self.state(master, b"playing")
        os.write(master, b" ")
        self.state(master, b"paused")
        os.write(master, b" ")
        self.state(master, b"playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_space_plays_an_ended_track_again(self):
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=1)])
        self.state(master, b"ended")
        os.write(master, b" ")
        self.state(master, b"playing")
        self.state(master, b"ended")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def paused(self, seconds=60):
        """A track of the given length, paused at its start."""
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=seconds)])
        self.state(master, b"playing")
        os.write(master, b" ")
        self.state(master, b"paused")
        return pid, master

    def test_the_arrows_seek_and_home_restarts(self):
        pid, master = self.paused()
        os.write(master, b"\x1bOC" * 5)
        self.shows(master, rb"00:05 ")
        os.write(master, b"\x1bOD" * 2)
        self.shows(master, rb"00:03 ")
        os.write(master, b"\x1bOH")
        self.shows(master, rb"00:00 ")
        os.write(master, b"\x1bOD")
        self.shows(master, rb"00:00 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_seeking_stops_at_the_end_of_the_track(self):
        pid, master = self.paused(seconds=3)
        os.write(master, b"\x1bOC" * 8)
        self.shows(master, rb"00:03 .* 00:03")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_click_on_the_waveform_seeks_there(self):
        pid, master = self.paused()
        self.restore(master)
        # the middle of the waveform, which spans columns 3 to 78
        os.write(master, b"\x1b[<0;41;10M\x1b[<0;41;10m")
        self.shows(master, rb"00:30 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_the_shifted_arrows_seek_by_ten_seconds(self):
        pid, master = self.paused()
        os.write(master, b"\x1b[1;2C" * 3)
        self.shows(master, rb"00:30 ")
        os.write(master, b"\x1b[1;2D")
        self.shows(master, rb"00:20 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def album(self, seconds=30):
        """The interface started on a folder of three tracks."""
        for name in ("1-first", "2-second", "3-third"):
            self.tone(f"album/{name}.wav", seconds=seconds)
        pid, master = self.spawn(args=[os.path.join(self.music, "album")])
        self.shows(master, rb"1-first\.wav")
        return pid, master

    def test_n_and_b_move_between_the_tracks(self):
        pid, master = self.album()
        os.write(master, b"n")
        self.shows(master, rb"2-second\.wav")
        os.write(master, b"nn")
        self.shows(master, rb"3-third\.wav")
        os.write(master, b"b")
        self.shows(master, rb"2-second\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_b_restarts_a_track_that_played_for_a_while(self):
        pid, master = self.album()
        os.write(master, b"n ")
        self.state(master, b"paused")
        os.write(master, b"\x1b[1;2C")
        self.shows(master, rb"00:10 ")
        os.write(master, b"b")
        data = self.shows(master, rb"00:00 ")
        self.assertIn(b"2-second.wav", data)
        os.write(master, b"b")
        self.shows(master, rb"1-first\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_a_folder_shows_its_playlist_and_l_hides_it(self):
        pid, master = self.album()
        data = self.state(master, b"playing")
        self.assertIn(b"Playlist", data)
        self.assertIn(b"> 1-first.wav", data)
        self.assertIn(b"  3-third.wav", data)
        os.write(master, b"l")
        self.still_running(pid, master)
        self.assertNotIn(b"Playlist", self.state(master, b"playing"))
        os.write(master, b"l")
        self.shows(master, rb"Playlist")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_file_hides_the_playlist(self):
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=30)])
        self.assertNotIn(b"Playlist", self.state(master, b"playing"))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_chosen_track_is_played_on_enter(self):
        pid, master = self.album()
        os.write(master, b"j\n")
        self.shows(master, rb"> 2-second\.wav")
        os.write(master, b"k\n")
        self.shows(master, rb"> 1-first\.wav")
        os.write(master, b"\x1b[6~\n")
        self.shows(master, rb"> 3-third\.wav")
        os.write(master, b"\x1b[5~\n")
        self.shows(master, rb"> 1-first\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_enter_plays_nothing_while_the_playlist_is_hidden(self):
        pid, master = self.album()
        os.write(master, b"jl\n")
        self.still_running(pid, master)
        os.write(master, b"l")
        self.shows(master, rb"> 1-first\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_click_on_a_track_plays_it(self):
        pid, master = self.album()
        self.restore(master)
        # the third row of the panel, which starts at column 41
        os.write(master, b"\x1b[<0;60;5M\x1b[<0;60;5m")
        self.shows(master, rb"> 3-third\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_wheel_moves_the_choice_of_the_playlist(self):
        pid, master = self.album()
        self.restore(master)
        os.write(master, b"\x1b[<65;60;5M\x1b[<65;60;5M\x1b[<64;60;5M\n")
        self.shows(master, rb"> 2-second\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_up_and_down_set_the_volume(self):
        pid, master = self.paused()
        self.shows(master, rb"volume 80%")
        os.write(master, b"\x1bOA" * 2)
        self.shows(master, rb"volume 90%")
        os.write(master, b"\x1bOA" * 5)
        self.shows(master, rb"volume 100%")
        os.write(master, b"\x1bOB" * 25)
        self.shows(master, rb"volume 0%")
        os.write(master, b"\x1bOA")
        self.shows(master, rb"volume 5%")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_m_mutes_and_a_volume_key_unmutes(self):
        pid, master = self.paused()
        os.write(master, b"m")
        self.shows(master, rb"volume muted")
        os.write(master, b"m")
        self.shows(master, rb"volume 80%")
        os.write(master, b"m\x1bOA")
        self.shows(master, rb"volume 85%")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_plus_and_minus_zoom_the_waveform(self):
        pid, master = self.paused()
        self.shows(master, rb"zoom x1\D")
        os.write(master, b"+=")
        self.shows(master, rb"zoom x4\D")
        os.write(master, b"\x1bOC" * 8)
        self.shows(master, rb"00:02 ")
        os.write(master, b"+" * 9)
        self.shows(master, rb"zoom x64\D")
        os.write(master, b"-" * 9)
        self.shows(master, rb"zoom x1\D")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_click_on_the_zoomed_waveform_seeks_inside_what_is_shown(self):
        pid, master = self.paused()
        os.write(master, b"\x1b[1;2C" * 3 + b"+")
        self.shows(master, rb"zoom x2\D")
        self.restore(master)
        # the left edge of the waveform, which shows seconds 15 to 45
        os.write(master, b"\x1b[<0;3;10M\x1b[<0;3;10m")
        self.shows(master, rb"00:15 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_a_video_shows_its_picture(self):
        pid, master = self.spawn(args=[self.film("film.avi")])
        data = self.shows(master, PICTURE)
        self.assertIn(b"film.avi", data)
        self.state(master, b"playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_track_without_picture_draws_none(self):
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=30)])
        self.assertNotRegex(self.state(master, b"playing"), PICTURE)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_seek_keys_move_a_video_by_whole_seconds(self):
        pid, master = self.spawn(args=[self.film("film.avi")])
        self.state(master, b"playing")
        os.write(master, b" ")
        self.state(master, b"paused")
        self.shows(master, rb"wave x16\D")
        os.write(master, b"\x1bOC" * 3)
        self.shows(master, rb"00:03 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_picture_comes_back_after_a_dialog(self):
        pid, master = self.spawn(args=[self.film("film.avi")])
        self.shows(master, PICTURE)
        os.write(master, b"?")
        self.shows(master, rb"Keyboard shortcuts")
        os.write(master, b"\x1b")
        self.shows(master, PICTURE)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_folder_mixes_videos_and_tracks(self):
        self.film("mix/1-film.avi", seconds=5)
        self.tone("mix/2-tone.wav", seconds=30)
        pid, master = self.spawn(args=[os.path.join(self.music, "mix")])
        self.shows(master, PICTURE)
        os.write(master, b"n")
        self.shows(master, rb"> 2-tone\.wav")
        os.write(master, b"b")
        self.shows(master, PICTURE)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_track_needs_a_sound_output(self):
        pid, master = self.spawn(args=[self.tone("tone.wav")],
                                 SDL_AUDIODRIVER="none-such",
                                 PLAYER_GPD_ALSA_DEVICE="no-such-device")
        self.shows(master, rb"no audio output")
        self.state(master, b"stopped")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_graphics_chooses_how_the_picture_is_drawn(self):
        film = self.film("film.avi")
        pid, master = self.spawn(args=["--graphics", "symbols", film],
                                 COLORTERM="truecolor")
        data = self.shows(master, rb"[34]8;2;\d+;\d+;\d+")
        self.assertNotIn(b"\x1bP", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        pid, master = self.spawn(args=["--graphics", "sixel", film])
        self.shows(master, rb"\x1bP")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        pid, master = self.spawn(args=["--graphics", "sixel-tmux", film])
        self.shows(master, rb"\x1bPtmux;")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_environment_sets_the_default_graphics(self):
        film = self.film("film.avi")
        pid, master = self.spawn(args=[film], PLAYER_GPD_GRAPHICS="kitty")
        self.shows(master, rb"\x1b_G")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_tmux_gets_block_characters_unless_asked(self):
        film = self.film("film.avi")
        pid, master = self.spawn(args=[film], TMUX="/tmp/tmux-0/default,1,0",
                                 COLORTERM="truecolor")
        data = self.shows(master, rb"[34]8;2;\d+;\d+;\d+")
        self.assertNotIn(b"\x1bP", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_an_unknown_graphics_mode_is_refused(self):
        pid, master = self.spawn(args=["--graphics", "pixels"])
        self.assertIn(b"unknown graphics mode 'pixels'",
                      self.read_until(master, b"pixels'"))
        self.assertEqual(self.wait_exit(pid, master), 2)


    def filming(self):
        """A video paused at its start."""
        pid, master = self.spawn(args=[self.film("film.avi")])
        self.state(master, b"playing")
        os.write(master, b" ")
        self.state(master, b"paused")
        return pid, master

    def test_plus_and_minus_zoom_the_picture_of_a_video(self):
        pid, master = self.filming()
        self.shows(master, rb"zoom x1\.00   wave x16\D")
        os.write(master, b"+")
        self.shows(master, rb"zoom x1\.25   wave x16\D")
        os.write(master, b"=" * 9)
        self.shows(master, rb"zoom x8\.00 ")
        os.write(master, b"-")
        self.shows(master, rb"zoom x6\.00 ")
        os.write(master, b"0")
        self.shows(master, rb"zoom x1\.00 ")
        os.write(master, b"-wasd")
        self.shows(master, rb"zoom x1\.00 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_waveform_of_a_video_has_its_own_zoom(self):
        pid, master = self.filming()
        os.write(master, b">")
        self.shows(master, rb"zoom x1\.00   wave x32\D")
        os.write(master, b"<<")
        self.shows(master, rb"zoom x1\.00   wave x8\D")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_wave_zoom_keys_zoom_the_waveform_of_a_track(self):
        pid, master = self.paused()
        os.write(master, b">>")
        self.shows(master, rb"zoom x4\D")
        os.write(master, b"<")
        self.shows(master, rb"zoom x2\D")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_wheel_over_the_picture_zooms_it(self):
        pid, master = self.filming()
        self.restore(master)
        os.write(master, b"\x1b[<64;40;8M\x1b[<64;40;8M")
        self.shows(master, rb"zoom x1\.50 ")
        os.write(master, b"\x1b[<65;40;8M")
        self.shows(master, rb"zoom x1\.25 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_f_gives_the_terminal_to_the_picture(self):
        pid, master = self.filming()
        os.write(master, b"f")
        self.still_running(pid, master)
        data = self.shows(master, rb"00:00 ")
        self.assertNotIn(b"Now playing", data)
        self.assertNotIn(b"player-gpd", data)
        self.shows(master, PICTURE)
        os.write(master, b"f")
        self.shows(master, rb"Now playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_f_does_nothing_on_a_track_without_picture(self):
        pid, master = self.paused()
        os.write(master, b"f")
        self.shows(master, rb"Now playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_open_dialog_leaves_the_full_screen(self):
        pid, master = self.filming()
        os.write(master, b"fo")
        self.shows(master, rb"Open file or folder")
        os.write(master, b"\x1b")
        self.shows(master, rb"Now playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_an_address_is_played_without_waveform(self):
        tone = self.tone("tone.wav", seconds=30)
        pid, master = self.spawn(args=["file://" + tone])
        data = self.state(master, b"playing")
        self.assertIn(b"tone.wav", data)
        self.assertNotIn(b"Playlist", data)
        self.assertNotIn("\u2588".encode(), data)  # no waveform
        os.write(master, b" \x1bOC\x1bOC")
        self.shows(master, rb"00:02 ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_picture_of_an_address_is_shown(self):
        pid, master = self.spawn(args=["file://" + self.film("film.avi")])
        self.shows(master, PICTURE)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_an_address_that_cannot_be_read_is_reported(self):
        pid, master = self.spawn(args=["nosuchscheme://host/a.mp3"])
        self.state(master, b"stopped")
        self.shows(master, rb"nosuchscheme://host/a\.mp3|Protocol not found")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_audio_chooses_the_sound_output(self):
        tone = self.tone("tone.wav", seconds=30)
        pid, master = self.spawn(args=["--audio", "alsa", tone],
                                 PLAYER_GPD_ALSA_DEVICE="null")
        self.shows(master, rb"tone\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        pid, master = self.spawn(args=["--audio", "alsa", tone],
                                 PLAYER_GPD_ALSA_DEVICE="no-such-device")
        self.shows(master, rb"no audio output \(ALSA no-such-device")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_environment_sets_the_default_sound_output(self):
        tone = self.tone("tone.wav", seconds=30)
        pid, master = self.spawn(args=[tone], PLAYER_GPD_AUDIO="alsa",
                                 PLAYER_GPD_ALSA_DEVICE="no-such-device")
        self.shows(master, rb"no audio output \(ALSA no-such-device")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        pid, master = self.spawn(args=["--audio", "sdl", tone],
                                 PLAYER_GPD_AUDIO="alsa",
                                 PLAYER_GPD_ALSA_DEVICE="no-such-device")
        self.state(master, b"playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_f_opens_a_window_on_the_display_when_there_is_one(self):
        pid, master = self.spawn(args=[self.film("film.avi")],
                                 SDL_VIDEODRIVER="dummy")
        self.state(master, b"playing")
        os.write(master, b"f")
        data = self.shows(master, rb"full screen on the display of the machine")
        self.assertIn(b"Now playing", data)  # the terminal goes on
        os.write(master, b"f")  # closes the window
        self.still_running(pid, master)
        self.assertIn(b"Now playing", self.state(master, b"playing"))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_window_stays_from_a_video_to_the_next(self):
        self.film("films/1-first.avi", seconds=20)
        self.film("films/2-second.avi", seconds=20)
        pid, master = self.spawn(args=[os.path.join(self.music, "films")],
                                 SDL_VIDEODRIVER="dummy")
        self.shows(master, rb"> 1-first\.avi")
        os.write(master, b"fn")
        self.shows(master, rb"> 2-second\.avi")
        os.write(master, b"q")  # with the window open
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_without_a_display_f_says_so_and_uses_the_terminal(self):
        pid, master = self.filming()
        os.write(master, b"f")
        self.still_running(pid, master)
        os.write(master, b"f")
        data = self.shows(master, rb"no display on this machine")
        self.assertIn(b"Now playing", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


    def test_no_window_keeps_the_full_screen_in_the_terminal(self):
        pid, master = self.spawn(args=["--no-window", self.film("film.avi")],
                                 SDL_VIDEODRIVER="dummy")
        self.state(master, b"playing")
        os.write(master, b"f")
        self.still_running(pid, master)
        data = self.shows(master, rb"00:0\d ")
        self.assertNotIn(b"Now playing", data)
        self.assertNotIn(b"display", data)
        os.write(master, b"f")
        self.shows(master, rb"Now playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def daemon(self):
        """A daemon that tells about the buttons of a headset."""
        daemon = Daemon()
        self.addCleanup(daemon.close)
        return daemon

    def followed(self, daemon, args, **more):
        """The interface playing, following the buttons the daemon tells."""
        pid, master = self.spawn(args=args,
                                 BLUETOOTH_RUNTIME_DIR=daemon.folder, **more)
        self.state(master, b"playing")
        self.assertTrue(daemon.accept())
        self.shows(master, rb"Bluetooth buttons: followed")
        return pid, master

    def test_the_play_and_pause_buttons_pause_and_resume(self):
        daemon = self.daemon()
        pid, master = self.followed(daemon, [self.tone("tone.wav", seconds=60)])
        daemon.press("pause")
        self.state(master, b"paused")
        daemon.press("play")
        self.state(master, b"playing")
        # A headset sends one or the other from what it believes.
        daemon.press("play")
        self.state(master, b"paused")
        daemon.press("pause")
        self.state(master, b"playing")
        daemon.press("stop")
        self.state(master, b"paused")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_track_buttons_move_between_the_tracks(self):
        daemon = self.daemon()
        for name in ("1-first", "2-second", "3-third"):
            self.tone(f"album/{name}.wav", seconds=30)
        pid, master = self.followed(daemon, [os.path.join(self.music, "album")])
        daemon.press("next")
        self.shows(master, rb"> 2-second\.wav")
        daemon.press("next")
        self.shows(master, rb"> 3-third\.wav")
        daemon.press("previous")
        self.shows(master, rb"> 2-second\.wav")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_wind_buttons_seek_by_ten_seconds(self):
        daemon = self.daemon()
        pid, master = self.followed(daemon, [self.tone("tone.wav", seconds=60)])
        daemon.press("pause")
        self.state(master, b"paused")
        for _ in range(3):
            daemon.press("forward")
        self.shows(master, rb"00:3\d ")
        daemon.press("rewind")
        self.shows(master, rb"00:2\d ")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_volume_buttons_set_the_volume(self):
        daemon = self.daemon()
        pid, master = self.followed(daemon, [self.tone("tone.wav", seconds=60)])
        self.shows(master, rb"volume 80%")
        daemon.press("volume_up")
        daemon.press("volume_up")
        self.shows(master, rb"volume 90%")
        daemon.press("volume_down")
        self.shows(master, rb"volume 85%")
        daemon.press("mute")
        self.shows(master, rb"volume muted")
        daemon.press("mute")
        self.shows(master, rb"volume 85%")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_what_was_pressed_before_is_not_played_back(self):
        daemon = self.daemon()
        daemon.button, daemon.presses = "pause", 12
        pid, master = self.followed(daemon, [self.tone("tone.wav", seconds=60)])
        self.assertTrue(self.still_running(pid, master, delay=0.5))
        self.state(master, b"playing")
        daemon.tell()  # the same state again
        self.assertTrue(self.still_running(pid, master, delay=0.5))
        self.state(master, b"playing")
        daemon.press("pause")
        self.state(master, b"paused")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_button_acts_while_the_shortcuts_are_shown(self):
        daemon = self.daemon()
        pid, master = self.followed(daemon, [self.tone("tone.wav", seconds=60)])
        os.write(master, b"\x1bOP")
        self.shows(master, rb"Keyboard shortcuts")
        daemon.press("pause")
        self.still_running(pid, master)
        os.write(master, b"\x1b")
        self.state(master, b"paused")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_configuration_gives_the_buttons_their_actions(self):
        self.configure('[remote]\nplay = "mute"\nnext = ""\n'
                       'previous = "seek_forward_long"\n')
        daemon = self.daemon()
        for name in ("1-first", "2-second"):
            self.tone(f"album/{name}.wav", seconds=60)
        pid, master = self.followed(daemon, [os.path.join(self.music, "album")])
        daemon.press("play")
        self.shows(master, rb"volume muted")
        daemon.press("next")  # no action
        daemon.press("previous")
        data = self.shows(master, rb"00:1\d ")
        self.assertIn(b"> 1-first.wav", data)
        self.state(master, b"playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_configuration_turns_the_buttons_off(self):
        self.configure("[remote]\nenabled = false\n")
        daemon = self.daemon()
        pid, master = self.spawn(rows=50, columns=100,
                                 args=[self.tone("tone.wav", seconds=60)],
                                 BLUETOOTH_RUNTIME_DIR=daemon.folder)
        self.state(master, b"playing")
        self.assertFalse(daemon.accept(timeout=3))
        os.write(master, b"\x1bOP")
        data = self.shows(master, rb"Bluetooth buttons \(off\)")
        self.assertNotIn(b"volume_up", data)
        os.write(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_no_remote_leaves_the_buttons_alone(self):
        daemon = self.daemon()
        pid, master = self.spawn(rows=50, columns=100,
                                 args=["--no-remote",
                                       self.tone("tone.wav", seconds=60)],
                                 BLUETOOTH_RUNTIME_DIR=daemon.folder)
        self.state(master, b"playing")
        self.assertFalse(daemon.accept(timeout=3))
        os.write(master, b"\x1bOP")
        self.shows(master, rb"Bluetooth buttons \(off\)")
        os.write(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_shortcuts_list_the_buttons_that_are_followed(self):
        self.configure('[remote]\nstop = ""\nrewind = "restart"\n')
        daemon = self.daemon()
        pid, master = self.followed(daemon,
                                    [self.tone("tone.wav", seconds=60)],
                                    rows=50, columns=100)
        os.write(master, b"\x1bOP")
        # The last line of the dialog: the others were drawn before it.
        data = self.shows(master, rb"mute(\x1b[^ ]*)? +Mute or unmute")
        text = re.sub(rb"\x1b(\[[0-9;?]*[A-Za-z]|\(B)", b"", data)
        self.assertIn(b"Bluetooth buttons (followed)", text)
        for line in (rb"play +Pause or resume", rb"pause +Pause or resume",
                     rb"next +Next track", rb"rewind +Restart the track",
                     rb"volume_up +Volume up"):
            self.assertRegex(text, line)
        self.assertNotRegex(text, rb"stop +Pause or resume")
        os.write(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_without_a_daemon_the_player_plays_and_says_it_waits(self):
        pid, master = self.spawn(rows=50, columns=100,
                                 args=[self.tone("tone.wav", seconds=60)])
        data = self.state(master, b"playing")
        self.assertNotIn(b"Bluetooth", data)
        os.write(master, b" ")
        self.assertNotIn(b"Bluetooth", self.state(master, b"paused"))
        os.write(master, b"\x1bOP")
        self.shows(master, rb"Bluetooth buttons \(no daemon\)")
        os.write(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_daemon_that_starts_later_is_followed(self):
        daemon = self.daemon()
        daemon.leave()
        pid, master = self.spawn(args=[self.tone("tone.wav", seconds=60)],
                                 BLUETOOTH_RUNTIME_DIR=daemon.folder)
        self.state(master, b"playing")
        daemon.listen()
        self.assertTrue(daemon.accept())
        self.shows(master, rb"Bluetooth buttons: followed")
        daemon.press("pause")
        self.state(master, b"paused")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_daemon_that_goes_away_is_said_and_followed_again(self):
        daemon = self.daemon()
        pid, master = self.followed(daemon, [self.tone("tone.wav", seconds=60)])
        daemon.leave()
        self.shows(master, rb"Bluetooth buttons: bluetooth-daemon is gone")
        # the keys go on as before
        os.write(master, b" ")
        self.state(master, b"paused")
        # a daemon that starts again counts from one
        daemon.presses = 0
        daemon.listen()
        self.assertTrue(daemon.accept())
        self.shows(master, rb"Bluetooth buttons: followed")
        daemon.press("play")
        self.state(master, b"playing")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_a_problem_is_not_hidden_by_the_daemon_that_comes(self):
        daemon = self.daemon()
        pid, master = self.spawn(args=[os.path.join(self.music, "none.wav")],
                                 BLUETOOTH_RUNTIME_DIR=daemon.folder)
        self.shows(master, rb"cannot open")
        self.assertTrue(daemon.accept())
        self.assertTrue(self.still_running(pid, master, delay=0.5))
        data = self.shows(master, rb"cannot open")
        self.assertNotIn(b"Bluetooth", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)


if __name__ == "__main__":
    unittest.main()
