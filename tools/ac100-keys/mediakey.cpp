/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 *
 * mediakey play|stop|next|prev
 *
 * Sends a media key to the player that is open: the one in front if it is
 * a player, otherwise the one started last. Cinema and MediaPlayer are
 * asked by scripting, with the same commands; a player with nothing to
 * play passes it on to the next one. The Shortcuts preferences run it for
 * the media keys of the AC100 (F1 to F4), wherever the focus is.
 */


#include <AppDefs.h>
#include <Messenger.h>
#include <Roster.h>
#include <List.h>

#include <stdio.h>
#include <string.h>


static const char* const kPlayers[] = {
	"application/x-vnd.atomozero-Cinema",
	"application/x-vnd.Haiku-MediaPlayer",
};
static const bigtime_t kTimeout = 2000000;


static bool
is_player(const char* signature)
{
	for (const char* player : kPlayers) {
		if (strcasecmp(signature, player) == 0)
			return true;
	}
	return false;
}


/*!	Sends the scripting command to \a team, to the application itself
	(Cinema) and else to its windows one by one (MediaPlayer's player
	windows answer it, its other windows do not). True if one did it.
*/
static bool
send_command(team_id team, const char* property)
{
	BMessenger application(NULL, team);
	if (!application.IsValid())
		return false;

	for (int32 window = -1; window < 16; window++) {
		BMessage command(B_EXECUTE_PROPERTY);
		command.AddSpecifier(property);
		if (window >= 0)
			command.AddSpecifier("Window", window);

		BMessage reply;
		if (application.SendMessage(&command, &reply, kTimeout, kTimeout)
				!= B_OK) {
			return false;
		}

		int32 error = B_OK;
		bool failed = reply.what == B_MESSAGE_NOT_UNDERSTOOD
			|| (reply.FindInt32("error", &error) == B_OK && error != B_OK);
		if (!failed)
			return true;
		if (error == B_BAD_INDEX)
			break;
	}
	return false;
}


int
main(int argc, char** argv)
{
	static const struct {
		const char* name;
		const char* property;
	} kCommands[] = {
		{ "play", "TogglePlaying" },
		{ "stop", "Stop" },
		{ "next", "Next" },
		{ "prev", "Prev" },
	};

	const char* property = NULL;
	if (argc == 2) {
		for (const auto& command : kCommands) {
			if (strcmp(argv[1], command.name) == 0)
				property = command.property;
		}
	}
	if (property == NULL) {
		fprintf(stderr, "usage: %s play|stop|next|prev\n", argv[0]);
		return 2;
	}

	// the players running: the one in front first, then from the one
	// started last
	BList teams;
	app_info info;
	if (be_roster->GetActiveAppInfo(&info) == B_OK
		&& is_player(info.signature)) {
		teams.AddItem((void*)(addr_t)info.team);
	}
	BList running;
	be_roster->GetAppList(&running);
	for (int32 i = running.CountItems() - 1; i >= 0; i--) {
		team_id team = (team_id)(addr_t)running.ItemAt(i);
		if (be_roster->GetRunningAppInfo(team, &info) == B_OK
			&& is_player(info.signature)
			&& !teams.HasItem((void*)(addr_t)team)) {
			teams.AddItem((void*)(addr_t)team);
		}
	}

	for (int32 i = 0; i < teams.CountItems(); i++) {
		if (send_command((team_id)(addr_t)teams.ItemAt(i), property))
			return 0;
	}
	return 1;
}
