/*
 * Copyright 2005, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 *
 * ac100-volume up|down|mute
 *
 * Turns the system volume up or down by 3 dB, or mutes it and back, as
 * setvolume -i, -d and -t do (its code finds the mixer's controls), and
 * shows the level for 3 seconds. The volume keys of the AC100 run it.
 */


#include <Application.h>
#include <MediaRoster.h>
#include <Notification.h>
#include <ParameterWeb.h>

#include <stdio.h>
#include <string.h>


static const float kStep = 3;
static const bigtime_t kShown = 3000000;


static int32
get_mute(BParameter* mute)
{
	int32 muted = 0;
	bigtime_t when;
	size_t size = sizeof(muted);
	mute->GetValue(&muted, &size, &when);
	return muted;
}


static void
set_mute(BParameter* mute, int32 muted)
{
	if (get_mute(mute) != muted)
		mute->SetValue(&muted, sizeof(muted), system_time());
}


static void
show(float level, bool muted)
{
	BNotification notification(B_PROGRESS_NOTIFICATION);
	notification.SetGroup("Volume");
	notification.SetMessageID("ac100-volume");
	notification.SetTitle("Volume");
	// the bar writes the level itself
	notification.SetContent(muted ? "Muted" : "");
	notification.SetProgress(muted ? 0 : level);
	notification.Send(kShown);
}


int
main(int argc, char** argv)
{
	if (argc != 2 || (strcmp(argv[1], "up") != 0
			&& strcmp(argv[1], "down") != 0 && strcmp(argv[1], "mute") != 0)) {
		fprintf(stderr, "usage: %s up|down|mute\n", argv[0]);
		return 2;
	}

	BApplication application("application/x-vnd.atomozero-ac100-volume");

	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return 1;
	media_node mixer;
	if (roster->GetAudioMixer(&mixer) != B_OK)
		return 1;
	BParameterWeb* web;
	status_t status = roster->GetParameterWebFor(mixer, &web);
	roster->ReleaseNode(mixer);
	if (status != B_OK)
		return 1;

	// the mute before the master gain, as setvolume takes them
	BContinuousParameter* gain = NULL;
	BParameter* mute = NULL;
	BParameter* parameter;
	for (int32 i = 0; (parameter = web->ParameterAt(i)) != NULL; i++) {
		if (strcmp(parameter->Kind(), B_MUTE) == 0)
			mute = parameter;
		if (strcmp(parameter->Kind(), B_MASTER_GAIN) == 0) {
			gain = dynamic_cast<BContinuousParameter*>(parameter);
			break;
		}
	}
	if (gain == NULL || mute == NULL) {
		delete web;
		return 1;
	}

	float volume;
	bigtime_t when;
	size_t size = sizeof(volume);
	gain->GetValue(&volume, &size, &when);
	float minimum = gain->MinValue();
	float maximum = gain->MaxValue();

	if (strcmp(argv[1], "mute") == 0)
		set_mute(mute, 1 - get_mute(mute));
	else if (strcmp(argv[1], "up") == 0) {
		// unmuted first: from silence, up starts where it was
		if (get_mute(mute) == 0 || volume <= minimum)
			volume += kStep;
		set_mute(mute, 0);
	} else if (get_mute(mute) == 0) {
		volume -= kStep;
		if (volume <= minimum)
			set_mute(mute, 1);
	}

	if (volume > maximum)
		volume = maximum;
	else if (volume < minimum)
		volume = minimum;
	gain->SetValue(&volume, sizeof(volume), system_time());

	float level = maximum > minimum
		? (volume - minimum) / (maximum - minimum) : 0;
	show(level, get_mute(mute) != 0);

	delete web;
	return 0;
}
