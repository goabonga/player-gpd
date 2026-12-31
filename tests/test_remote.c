/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "check.h"
#include "remote.h"

#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define STATE "state\t0\t1\t1\t0\t0\t0\t0\n"
#define AUDIO "audio\t01020304050600\tstreaming\t50\tHeadset\n"

static void feed(player_gpd_remote *r, const char *text)
{
	player_gpd_remote_feed(r, text, strlen(text));
}

/* The snapshot of a daemon whose last press was button, count presses ago
 * from none. */
static void snapshot(player_gpd_remote *r, const char *button,
		     unsigned long count)
{
	char text[512];

	if (count)
		snprintf(text, sizeof(text),
			 STATE AUDIO "button\t01020304050600\t%s\t%lu\nend\n",
			 button, count);
	else
		snprintf(text, sizeof(text), STATE AUDIO "end\n");
	feed(r, text);
}

static bool took(player_gpd_remote *r, player_gpd_button want)
{
	player_gpd_button button = PLAYER_GPD_BUTTON_COUNT;

	return player_gpd_remote_take(r, &button) && button == want;
}

static bool empty(player_gpd_remote *r)
{
	player_gpd_button button;

	return !player_gpd_remote_take(r, &button);
}

static void test_a_new_count_is_a_press(void)
{
	player_gpd_remote r;

	player_gpd_remote_init(&r);
	CHECK(empty(&r));
	/* the first snapshot tells where the count is, nothing else */
	snapshot(&r, "play", 7);
	CHECK(empty(&r));
	/* the same state again, as when a volume changes */
	snapshot(&r, "play", 7);
	CHECK(empty(&r));
	snapshot(&r, "play", 8);
	CHECK(took(&r, PLAYER_GPD_BUTTON_PLAY));
	CHECK(empty(&r));
	/* the presses are taken in the order they came */
	snapshot(&r, "next", 9);
	snapshot(&r, "next", 10);
	snapshot(&r, "volume_down", 11);
	CHECK(took(&r, PLAYER_GPD_BUTTON_NEXT));
	CHECK(took(&r, PLAYER_GPD_BUTTON_NEXT));
	CHECK(took(&r, PLAYER_GPD_BUTTON_VOLUME_DOWN));
	CHECK(empty(&r));
	/* the count starts again at 1 after its largest value */
	snapshot(&r, "mute", 999999999);
	CHECK(took(&r, PLAYER_GPD_BUTTON_MUTE));
	snapshot(&r, "pause", 1);
	CHECK(took(&r, PLAYER_GPD_BUTTON_PAUSE));
	CHECK(empty(&r));
}

static void test_the_first_press_of_a_daemon_counts(void)
{
	player_gpd_remote r;

	player_gpd_remote_init(&r);
	snapshot(&r, NULL, 0);
	CHECK(empty(&r));
	snapshot(&r, NULL, 0);
	CHECK(empty(&r));
	snapshot(&r, "previous", 1);
	CHECK(took(&r, PLAYER_GPD_BUTTON_PREVIOUS));
}

static void test_every_button_is_known(void)
{
	static const char *const names[PLAYER_GPD_BUTTON_COUNT] = {
	    "play",   "pause",	 "stop",      "next",	     "previous",
	    "rewind", "forward", "volume_up", "volume_down", "mute"};
	player_gpd_remote r;

	player_gpd_remote_init(&r);
	snapshot(&r, NULL, 0);
	for (int i = 0; i < PLAYER_GPD_BUTTON_COUNT; i++) {
		snapshot(&r, names[i], (unsigned long)i + 1);
		CHECK(took(&r, (player_gpd_button)i));
	}
	CHECK(empty(&r));
}

static void test_what_cannot_be_read_is_left_out(void)
{
	static const char *const records[] = {
	    "button\t01020304050600\tplay\n",
	    "button\t01020304050600\tplay\t0\n",
	    "button\t01020304050600\tplay\t-3\n",
	    "button\t01020304050600\tplay\t12x\n",
	    "button\t01020304050600\tplay\t1000000000\n",
	    "button\t01020304050600\tplay\t99999999999999999999999\n",
	    "button\n",
	    "buttons\t01020304050600\tplay\t5\n",
	};
	player_gpd_remote r;
	char text[256];

	player_gpd_remote_init(&r);
	snapshot(&r, "play", 2);
	for (size_t i = 0; i < sizeof(records) / sizeof(records[0]); i++) {
		snprintf(text, sizeof(text), STATE "%send\n", records[i]);
		feed(&r, text);
		CHECK(empty(&r));
		/* and the count is where it was once it is told again */
		snapshot(&r, "play", 2);
		CHECK(empty(&r));
	}
	/* a button this player does not know moves the count only */
	snapshot(&r, "eject", 3);
	CHECK(empty(&r));
	snapshot(&r, "eject", 3);
	snapshot(&r, "play", 4);
	CHECK(took(&r, PLAYER_GPD_BUTTON_PLAY));
	CHECK(empty(&r));
}

static void test_the_lines_come_in_pieces(void)
{
	const char *text = STATE AUDIO "button\t01020304050600\tstop\t5\nend\n";
	player_gpd_remote r;
	char name[2000];

	player_gpd_remote_init(&r);
	snapshot(&r, "play", 4);
	for (size_t i = 0; text[i]; i++)
		player_gpd_remote_feed(&r, text + i, 1);
	CHECK(took(&r, PLAYER_GPD_BUTTON_STOP));
	/* nothing is a press before the end of the snapshot */
	feed(&r, STATE "button\t01020304050600\tnext\t6\n");
	CHECK(empty(&r));
	feed(&r, "end\n");
	CHECK(took(&r, PLAYER_GPD_BUTTON_NEXT));
	/* a line too long to be ours is skipped, whatever it holds */
	memset(name, 'x', sizeof(name) - 1);
	name[sizeof(name) - 1] = '\0';
	memcpy(name + 1000, "\tend", 4);
	feed(&r, STATE "device\t01020304050600\t1\t0\t");
	feed(&r, name);
	feed(&r, "\n");
	CHECK(empty(&r));
	feed(&r, "button\t01020304050600\tmute\t7\nend\n");
	CHECK(took(&r, PLAYER_GPD_BUTTON_MUTE));
	CHECK(empty(&r));
}

static void test_the_presses_not_taken_are_bounded(void)
{
	player_gpd_remote r;

	player_gpd_remote_init(&r);
	snapshot(&r, NULL, 0);
	for (unsigned long i = 1; i <= PLAYER_GPD_REMOTE_QUEUE + 5; i++)
		snapshot(&r, i % 2 ? "next" : "previous", i);
	for (unsigned long i = 1; i <= PLAYER_GPD_REMOTE_QUEUE; i++)
		CHECK(took(&r, i % 2 ? PLAYER_GPD_BUTTON_NEXT
				     : PLAYER_GPD_BUTTON_PREVIOUS));
	CHECK(empty(&r));
}

static void test_the_socket_is_where_the_daemon_listens(void)
{
	char path[200], big[300];

	unsetenv("BLUETOOTH_RUNTIME_DIR");
	CHECK(player_gpd_remote_default_path(path, sizeof(path)));
	CHECK_STR(path, "/run/bluetooth/bluetooth.sock");
	setenv("BLUETOOTH_RUNTIME_DIR", "/tmp/somewhere", 1);
	CHECK(player_gpd_remote_default_path(path, sizeof(path)));
	CHECK_STR(path, "/tmp/somewhere/bluetooth.sock");
	/* a relative folder is not followed */
	setenv("BLUETOOTH_RUNTIME_DIR", "somewhere", 1);
	CHECK(player_gpd_remote_default_path(path, sizeof(path)));
	CHECK_STR(path, "/run/bluetooth/bluetooth.sock");
	/* nor one whose socket has no address */
	memset(big, 'd', sizeof(big) - 1);
	big[0] = '/';
	big[sizeof(big) - 1] = '\0';
	setenv("BLUETOOTH_RUNTIME_DIR", big, 1);
	CHECK(!player_gpd_remote_default_path(big, sizeof(big)));
	CHECK(!player_gpd_remote_default_path(path, 8));
	unsetenv("BLUETOOTH_RUNTIME_DIR");
}

/* ---- a daemon to talk to ---------------------------------------------- */

static char folder[] = "/tmp/player-gpd-remote-XXXXXX";
static char address[64];

static int listen_at(const char *path)
{
	struct sockaddr_un sa = {.sun_family = AF_UNIX};
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);

	snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", path);
	unlink(path);
	if (fd < 0 || bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0 ||
	    listen(fd, 4) < 0)
		exit(2); /* the tests cannot go on */
	return fd;
}

static void say(int fd, const char *text)
{
	CHECK(write(fd, text, strlen(text)) == (ssize_t)strlen(text));
}

/* Polls until the client is, or is no longer, connected. */
static bool settles(player_gpd_remote *r, bool connected)
{
	for (int i = 0; i < 200; i++) {
		player_gpd_remote_poll(r);
		if (player_gpd_remote_connected(r) == connected)
			return true;
		check_sleep_ms(5);
	}
	return false;
}

static bool arrives(player_gpd_remote *r, player_gpd_button want)
{
	for (int i = 0; i < 200; i++) {
		player_gpd_remote_poll(r);
		if (r->queued)
			return took(r, want);
		check_sleep_ms(5);
	}
	return false;
}

static void test_the_daemon_is_followed(void)
{
	player_gpd_remote r;
	int server = listen_at(address), peer;

	player_gpd_remote_init(&r);
	/* nothing happens before it is started */
	player_gpd_remote_poll(&r);
	CHECK(r.fd < 0 && !player_gpd_remote_connected(&r));
	CHECK(player_gpd_remote_start(&r, address));
	player_gpd_remote_poll(&r);
	CHECK(r.fd >= 0);
	/* connected, but not there until it told its state */
	CHECK(!player_gpd_remote_connected(&r));
	peer = accept(server, NULL, NULL);
	if (peer < 0)
		exit(2);
	say(peer, STATE "button\t01020304050600\tplay\t3\nend\n");
	CHECK(settles(&r, true));
	CHECK(empty(&r));
	say(peer, STATE "button\t01020304050600\tnext\t4\nend\n");
	CHECK(arrives(&r, PLAYER_GPD_BUTTON_NEXT));
	/* a piece of a snapshot, then the rest */
	say(peer, STATE "button\t01020304050600\tpau");
	player_gpd_remote_poll(&r);
	CHECK(empty(&r));
	say(peer, "se\t5\nend\n");
	CHECK(arrives(&r, PLAYER_GPD_BUTTON_PAUSE));
	/* nothing was sent to the daemon */
	{
		char byte;

		CHECK(recv(peer, &byte, 1, MSG_DONTWAIT) < 0);
	}

	/* the daemon goes away: the press it had sent is not lost */
	say(peer, STATE "button\t01020304050600\tmute\t6\nend\n");
	close(peer);
	CHECK(settles(&r, false));
	CHECK(r.fd < 0);
	CHECK(took(&r, PLAYER_GPD_BUTTON_MUTE));
	/* not connected again before it is time to */
	player_gpd_remote_poll(&r);
	CHECK(r.fd < 0);

	/* it comes back: what it says first is where the count is, even
	 * though it is not the count of before */
	r.retry_at = 0;
	player_gpd_remote_poll(&r);
	CHECK(r.fd >= 0);
	peer = accept(server, NULL, NULL);
	if (peer < 0)
		exit(2);
	say(peer, STATE "button\t01020304050600\tstop\t1\nend\n");
	CHECK(settles(&r, true));
	CHECK(empty(&r));
	say(peer, STATE "button\t01020304050600\tstop\t2\nend\n");
	CHECK(arrives(&r, PLAYER_GPD_BUTTON_STOP));

	/* stopping forgets the presses and the daemon */
	say(peer, STATE "button\t01020304050600\tnext\t3\nend\n");
	for (int i = 0; i < 200 && !r.queued; i++) {
		player_gpd_remote_poll(&r);
		check_sleep_ms(5);
	}
	CHECK(r.queued == 1);
	player_gpd_remote_stop(&r);
	CHECK(r.fd < 0 && empty(&r) && !player_gpd_remote_connected(&r));
	player_gpd_remote_poll(&r);
	CHECK(r.fd < 0);
	close(peer);
	close(server);
	unlink(address);
}

static void test_no_daemon_is_no_trouble(void)
{
	player_gpd_remote r;
	char big[200];
	int server;

	player_gpd_remote_init(&r);
	/* no socket there */
	CHECK(player_gpd_remote_start(&r, address));
	for (int i = 0; i < 3; i++) {
		r.retry_at = 0;
		player_gpd_remote_poll(&r);
		CHECK(r.fd < 0 && !player_gpd_remote_connected(&r));
		CHECK(empty(&r));
	}
	/* a socket nobody listens on any more */
	server = listen_at(address);
	close(server);
	r.retry_at = 0;
	player_gpd_remote_poll(&r);
	CHECK(r.fd < 0);
	unlink(address);
	/* a file that is not a socket */
	{
		FILE *f = fopen(address, "w");

		CHECK(f != NULL);
		if (f)
			fclose(f);
		r.retry_at = 0;
		player_gpd_remote_poll(&r);
		CHECK(r.fd < 0);
		unlink(address);
	}
	/* a path that is not one of a socket */
	memset(big, 'p', sizeof(big) - 1);
	big[0] = '/';
	big[sizeof(big) - 1] = '\0';
	CHECK(!player_gpd_remote_start(&r, big));
	CHECK(!player_gpd_remote_start(&r, ""));
	player_gpd_remote_poll(&r);
	CHECK(r.fd < 0);
	player_gpd_remote_stop(&r);
}

int main(void)
{
	if (!mkdtemp(folder))
		return 1;
	snprintf(address, sizeof(address), "%s/bluetooth.sock", folder);
	RUN(test_a_new_count_is_a_press);
	RUN(test_the_first_press_of_a_daemon_counts);
	RUN(test_every_button_is_known);
	RUN(test_what_cannot_be_read_is_left_out);
	RUN(test_the_lines_come_in_pieces);
	RUN(test_the_presses_not_taken_are_bounded);
	RUN(test_the_socket_is_where_the_daemon_listens);
	RUN(test_the_daemon_is_followed);
	RUN(test_no_daemon_is_no_trouble);
	rmdir(folder);
	return CHECK_DONE();
}
