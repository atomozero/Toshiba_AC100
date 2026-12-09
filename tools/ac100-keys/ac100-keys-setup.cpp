/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 *
 * ac100-keys-setup
 *
 * Gives the keys of the AC100's top row their shortcuts: the media keys
 * (F1 to F4, sent by the keyboard driver as the play/pause, stop and track
 * keys of multimedia keyboards) run mediakey, the antenna key (F8) switches
 * the Wi-Fi, the volume keys (sent as the volume keys of other keyboards)
 * run ac100-volume, which also shows the level.
 *
 * Without shortcuts of one's own, Haiku's default ones are written with
 * these; with them, these are added. A key one gave a shortcut to already
 * keeps it; only Haiku's default ones of the volume keys (setvolume, which
 * shows nothing) are replaced. The package runs it once, after it is
 * installed.
 */


#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <String.h>
#include <usb/USB_hid.h>
#include <usb/USB_hid_page_consumer.h>

#include <stdio.h>
#include <string.h>


// Haiku's default shortcuts (data/settings/shortcuts_settings of Haiku),
// which the regular Haiku image puts in the home folder and ours did not
static const char* const kDefaults
	= "/boot/system/data/ac100-keys/shortcuts_settings";
static const char* const kTemplateCommand = "/bin/setvolume -i";

#define CONSUMER(usage)	((B_HID_USAGE_PAGE_CONSUMER << 16) \
	| B_HID_UID_CON_##usage)

static const struct {
	uint32		key;
	const char*	argv[3];
	const char*	replaces;
		// Haiku's default command for the key, given up for this one
} kShortcuts[] = {
	{ CONSUMER(SCAN_PREVIOUS_TRACK), { "/bin/mediakey", "prev", NULL } },
	{ CONSUMER(PLAY_PAUSE), { "/bin/mediakey", "play", NULL } },
	{ CONSUMER(STOP), { "/bin/mediakey", "stop", NULL } },
	{ CONSUMER(SCAN_NEXT_TRACK), { "/bin/mediakey", "next", NULL } },
	{ 0x09 /* F8 */, { "/bin/ac100-wifi-toggle", NULL, NULL } },
	{ CONSUMER(VOLUME_INCREMENT), { "/bin/ac100-volume", "up", NULL },
		"/bin/setvolume -i" },
	{ CONSUMER(VOLUME_DECREMENT), { "/bin/ac100-volume", "down", NULL },
		"/bin/setvolume -d" },
	{ CONSUMER(MUTE), { "/bin/ac100-volume", "mute", NULL },
		"/bin/setvolume -t" },
};


static status_t
load(const char* path, BMessage& settings)
{
	BFile file(path, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	return settings.Unflatten(&file);
}


/*!	Whether \a spec is for \a key with no modifier keys (all its modifier
	columns at their first state, "none", as in the template).
*/
static bool
same_key(const BMessage& spec, const BMessage& model, uint32 key)
{
	if ((uint32)spec.GetInt32("key", -1) != key)
		return false;
	int32 state;
	for (int32 i = 0; model.FindInt32("mcidx", i, &state) == B_OK; i++) {
		if (spec.GetInt32("mcidx", i, -1) != state)
			return false;
	}
	return true;
}


int
main()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path, true) != B_OK
		|| path.Append("shortcuts_settings") != B_OK) {
		fprintf(stderr, "ac100-keys-setup: no settings folder\n");
		return 1;
	}

	BMessage defaults;
	if (load(kDefaults, defaults) != B_OK) {
		fprintf(stderr, "ac100-keys-setup: cannot read %s\n", kDefaults);
		return 1;
	}

	// a shortcut with no modifiers that runs a command, as a model for ours
	BMessage model;
	BMessage spec;
	for (int32 i = 0; defaults.FindMessage("spec", i, &spec) == B_OK; i++) {
		if (strcmp(spec.GetString("command", ""), kTemplateCommand) == 0) {
			model = spec;
			break;
		}
	}
	if (model.IsEmpty()) {
		fprintf(stderr, "ac100-keys-setup: no \"%s\" in %s\n",
			kTemplateCommand, kDefaults);
		return 1;
	}

	BMessage settings;
	if (load(path.Path(), settings) != B_OK)
		settings = defaults;

	int32 added = 0;
	for (const auto& shortcut : kShortcuts) {
		// the shortcut the key has already, if any
		int32 index = -1;
		for (int32 i = 0; settings.FindMessage("spec", i, &spec) == B_OK;
				i++) {
			if (same_key(spec, model, shortcut.key)) {
				index = i;
				break;
			}
		}
		if (index >= 0 && (shortcut.replaces == NULL
				|| strcmp(spec.GetString("command", ""), shortcut.replaces)
					!= 0)) {
			continue;
		}

		BString command;
		BMessage actuator;
		if (model.FindMessage("act", &actuator) != B_OK)
			return 1;
		actuator.RemoveName("largv");
		for (const char* argument : shortcut.argv) {
			if (argument == NULL)
				break;
			actuator.AddString("largv", argument);
			if (!command.IsEmpty())
				command << ' ';
			command << argument;
		}

		BMessage added_spec(model);
		added_spec.ReplaceString("command", command);
		added_spec.ReplaceInt32("key", (int32)shortcut.key);
		added_spec.ReplaceMessage("act", &actuator);
		if (index >= 0)
			settings.ReplaceMessage("spec", index, &added_spec);
		else
			settings.AddMessage("spec", &added_spec);
		added++;
	}

	if (added == 0 && BEntry(path.Path()).Exists())
		return 0;

	// written next to it and then renamed over it: the input_server reads
	// it again as soon as it changes, never half written
	BPath temporary(path);
	BString name(path.Leaf());
	name << ".new";
	BPath parent;
	path.GetParent(&parent);
	temporary.SetTo(parent.Path(), name);
	BFile file(temporary.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = settings.Flatten(&file);
	if (status == B_OK) {
		BEntry entry(temporary.Path());
		status = entry.Rename(path.Leaf(), true);
	}
	if (status != B_OK) {
		fprintf(stderr, "ac100-keys-setup: cannot write %s: %s\n",
			path.Path(), strerror(status));
		return 1;
	}

	printf("ac100-keys-setup: %" B_PRId32 " shortcuts set\n", added);
	return 0;
}
