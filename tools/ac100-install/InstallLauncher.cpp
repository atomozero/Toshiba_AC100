/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 *
 * "Install to internal memory": installs RenkuOS on the internal eMMC of the
 * Toshiba AC100 from the system started on the microSD card.
 *
 * The window guides through the steps; the work is done by ac100-install,
 * which checks everything before and after writing. Run with
 * AC100_INSTALL_GUI=1, it tells the facts (sizes, steps, why it stopped) on
 * lines starting with '@', which the window says in the user's language; the
 * rest of its output is shown, as it is, in the details. Its confirmations
 * are asked here, with an alert, before it is started, and the confirmation
 * word is then handed to it on its input.
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <Catalog.h>
#include <Font.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <ScrollView.h>
#include <StatusBar.h>
#include <String.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallWindow"


static const char* kProgram = "/boot/system/bin/ac100-install";
static const char* kStateFile
	= "/boot/home/config/settings/ac100-install";
static const int kExitPartitioned = 3;

enum {
	kMsgAction		= 'actn',
	kMsgOutput		= 'outp',
	kMsgDone		= 'done'
};

enum Step {
	kStepChecking,		// "check" running
	kStepCheckFailed,
	kStepReadyToPartition,
	kStepPartitioning,
	kStepRestartNeeded,
	kStepReadyToInstall,
	kStepInstalling,
	kStepInstalled,
	kStepFailed
};


struct RunArgs {
	BMessenger	target;
	BString		command;
	BString		argument;
	BString		confirmation;
};


/*!	Runs ac100-install with \a args->command, hands it the confirmation
	word, and sends its output line by line, then its exit status.
*/
static int32
run_thread(void* data)
{
	RunArgs* args = (RunArgs*)data;

	int input[2];
	int output[2];
	pid_t child = -1;
	if (pipe(input) == 0 && pipe(output) == 0)
		child = fork();
	if (child == 0) {
		dup2(input[0], 0);
		dup2(output[1], 1);
		dup2(output[1], 2);
		close(input[1]);
		close(output[0]);
		setenv("AC100_INSTALL_GUI", "1", 1);
		execl(kProgram, kProgram, args->command.String(),
			args->argument.Length() > 0 ? args->argument.String() : NULL,
			(char*)NULL);
		_exit(127);
	}

	int status = -1;
	if (child > 0) {
		close(input[0]);
		close(output[1]);

		if (args->confirmation.Length() > 0) {
			BString line = args->confirmation;
			line << "\n";
			write(input[1], line.String(), line.Length());
		}
		close(input[1]);

		FILE* stream = fdopen(output[0], "r");
		char line[1024];
		while (stream != NULL && fgets(line, sizeof(line), stream) != NULL) {
			BMessage message(kMsgOutput);
			message.AddString("line", line);
			args->target.SendMessage(&message);
		}
		if (stream != NULL)
			fclose(stream);

		int childStatus;
		if (waitpid(child, &childStatus, 0) == child
			&& WIFEXITED(childStatus)) {
			status = WEXITSTATUS(childStatus);
		}
	}

	BMessage done(kMsgDone);
	done.AddInt32("status", status);
	args->target.SendMessage(&done);
	delete args;
	return 0;
}


static BString
gigabytes(long long megabytes)
{
	BString text;
	text.SetToFormat("%.1f", megabytes / 1024.0);
	BString result(B_TRANSLATE("%size% GB"));
	result.ReplaceFirst("%size%", text.String());
	return result;
}


class InstallWindow : public BWindow {
public:
								InstallWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_SetStep(Step step);
			void				_Run(const char* command,
									const char* confirmation,
									const char* argument = NULL);
			void				_Install();
			void				_Output(const char* line);
			void				_Fact(const char* fact);
			void				_Done(int status);
			void				_Action();
			void				_SetProgress(float value,
									const char* text = NULL);
			BString				_Plan() const;
			BString				_StopText() const;
			BString				_ReadState();

			BStringView*		fTitle;
			BTextView*			fText;
			BStatusBar*			fProgress;
			BTextView*			fLog;
			BButton*			fAction;
			BButton*			fClose;
			BCheckBox*			fUBoot;

			Step				fStep;
			BString				fRunning;
			BString				fStop;			// why it stopped
			BString				fStopDetail;	// as ac100-install says it
			bool				fInstalledBefore;
			bool				fUBootWanted;
			bool				fUBootStaged;
			bool				fOtherUBoot;	// not the RenkuOS one started us
			BString				fUBootVersion;
			long long			fDisk;			// all sizes in MB
			long long			fUsed;
			long long			fRoom;
			long long			fSpare;
			long long			fVolumeTotal;
			long long			fVolumeFree;
};


InstallWindow::InstallWindow()
	:
	BWindow(BRect(0, 0, 560, 440),
		B_TRANSLATE_SYSTEM_NAME("Install to internal memory"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE),
	fStep(kStepChecking),
	fInstalledBefore(false),
	fUBootWanted(false),
	fUBootStaged(false),
	fOtherUBoot(false),
	fDisk(0),
	fUsed(0),
	fRoom(0),
	fSpare(0),
	fVolumeTotal(0),
	fVolumeFree(0)
{
	fTitle = new BStringView("title", "");
	BFont font(be_bold_font);
	font.SetSize(font.Size() * 1.3);
	fTitle->SetFont(&font);

	fText = new BTextView("text");
	fText->MakeEditable(false);
	fText->MakeSelectable(false);
	fText->SetWordWrap(true);
	fText->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fText->SetExplicitMinSize(BSize(520, 140));

	fProgress = new BStatusBar("progress");

	fUBoot = new BCheckBox("uboot", B_TRANSLATE("Also install U-Boot on the "
		"internal memory: the power button then starts the AC100, without "
		"the PC"), NULL);

	fLog = new BTextView("log");
	fLog->MakeEditable(false);
	fLog->SetStylable(false);
	fLog->SetWordWrap(false);
	BFont fixed(be_fixed_font);
	fixed.SetSize(fixed.Size() * 0.9);
	fLog->SetFontAndColor(&fixed);
	BScrollView* logScroll = new BScrollView("logScroll", fLog, 0, true,
		true);
	logScroll->SetExplicitMinSize(BSize(520, 140));

	fAction = new BButton("action", B_TRANSLATE("Install" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAction));
	fClose = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fTitle)
		.Add(fText)
		.Add(fUBoot)
		.Add(fProgress)
		.Add(new BStringView("details", B_TRANSLATE("Details:")))
		.Add(logScroll, 1)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fClose)
			.Add(fAction)
		.End();

	CenterOnScreen();

	if (_ReadState() == "installed")
		_SetStep(kStepInstalled);
	else {
		_SetStep(kStepChecking);
		_Run("check", NULL);
	}
}


BString
InstallWindow::_ReadState()
{
	BString phase;
	FILE* file = fopen(kStateFile, "r");
	if (file == NULL)
		return phase;
	char name[64];
	if (fscanf(file, "phase %63s", name) == 1)
		phase = name;
	fclose(file);
	return phase;
}


void
InstallWindow::_SetProgress(float value, const char* text)
{
	fProgress->Update(value - fProgress->CurrentValue(), text);
}


BString
InstallWindow::_Plan() const
{
	BString plan;
	if (fDisk > 0) {
		BString line(B_TRANSLATE("Internal memory: %size%."));
		line.ReplaceFirst("%size%", gigabytes(fDisk).String());
		plan << line << "\n";
	}
	if (fRoom > 0) {
		BString line(B_TRANSLATE("RenkuOS gets %room%, all the internal "
			"memory after its first 48 MB; the system takes %used% of "
			"it."));
		line.ReplaceFirst("%room%", gigabytes(fRoom).String());
		line.ReplaceFirst("%used%", gigabytes(fUsed).String());
		plan << line << "\n";
	}
	return plan;
}


BString
InstallWindow::_StopText() const
{
	BString text;
	if (fStop == "not_sd") {
		text = B_TRANSLATE("RenkuOS is not running from the microSD card. "
			"Start the AC100 from the microSD card with the RenkuOS image, "
			"then open \"Install to internal memory\" there.");
	} else if (fStop == "no_emmc") {
		text = B_TRANSLATE("No internal memory of 8, 16 or 32 GB was "
			"found.");
	} else if (fStop == "no_space") {
		text = B_TRANSLATE("The system on the microSD card (%used%) does not "
			"fit in the %room% of the internal memory, with %spare% to "
			"spare. Delete some files and try again.");
		text.ReplaceFirst("%used%", gigabytes(fUsed).String());
		text.ReplaceFirst("%room%", gigabytes(fRoom).String());
		text.ReplaceFirst("%spare%", gigabytes(fSpare).String());
	} else if (fStop == "raw_image") {
		text = B_TRANSLATE("A RenkuOS image was written straight to the "
			"internal memory: this overwrote the boot data the installer "
			"keeps, and it cannot install from here. Restore the backup of "
			"the internal memory, or Android, first: see INSTALL.md.");
	} else if (fStop == "not_stock") {
		text = B_TRANSLATE("The internal memory has neither the original "
			"Android layout nor an earlier installation of RenkuOS, so the "
			"installer does not know what it would erase. Restore the "
			"backup of the internal memory, or Android, first: see "
			"INSTALL.md.");
	} else if (fStop == "protected_changed") {
		text = B_TRANSLATE("THE FIRST 16 MB OF THE INTERNAL MEMORY CHANGED. "
			"Do not switch the AC100 off: copy the log "
			"(/boot/home/ac100-install.log) and ask for help.");
	} else {
		text = B_TRANSLATE("The installer stopped. What it said is in the "
			"details below.");
	}
	if (fStopDetail.Length() > 0)
		text << "\n\n(" << fStopDetail << ")";
	return text;
}


void
InstallWindow::_SetStep(Step step)
{
	fStep = step;
	bool busy = step == kStepChecking || step == kStepPartitioning
		|| step == kStepInstalling;
	fClose->SetEnabled(!busy);
	fAction->SetEnabled(!busy);
	bool ready = step == kStepReadyToPartition || step == kStepReadyToInstall;
	if (ready && fUBoot->IsHidden())
		fUBoot->Show();
	else if (!ready && !fUBoot->IsHidden())
		fUBoot->Hide();

	switch (step) {
		case kStepChecking:
			fTitle->SetText(B_TRANSLATE("Checking the internal memory"));
			fText->SetText(B_TRANSLATE("Looking at the internal memory "
				"(eMMC) of this AC100. Nothing is written yet."));
			fProgress->Reset();
			fProgress->SetMaxValue(100);
			break;

		case kStepCheckFailed:
			fTitle->SetText(B_TRANSLATE("RenkuOS cannot be installed"));
			fText->SetText(_StopText().String());
			fAction->SetLabel(B_TRANSLATE("Check again"));
			break;

		case kStepReadyToPartition:
		case kStepReadyToInstall:
		{
			BString text;
			if (step == kStepReadyToInstall
				&& _ReadState() == "partitioned") {
				text << B_TRANSLATE("The internal memory is prepared (step 1 "
					"of 2 is done). Now the system running from the microSD "
					"card, home folder included, is copied to it.");
			} else if (fInstalledBefore) {
				text << B_TRANSLATE("RenkuOS is already installed on the "
					"internal memory. Installing again replaces it, and its "
					"home folder, with the system running from the microSD "
					"card.");
			} else {
				text << B_TRANSLATE("This replaces Android, or whatever is "
					"on the internal memory now, with the system running from "
					"the microSD card, home folder included.");
			}
			text << " " << B_TRANSLATE("The first 16 MB of the internal "
				"memory, with the boot data of the AC100, are never touched.")
				<< "\n\n" << _Plan();
			if (step == kStepReadyToPartition) {
				text << "\n" << B_TRANSLATE("The installation has two steps, "
					"with a restart from the microSD card between them.");
			}
			if (fOtherUBoot) {
				BString warning(fUBootVersion.Length() > 0
					? B_TRANSLATE("WARNING: this AC100 was started by "
						"U-Boot %version%, not by the RenkuOS one.")
					: B_TRANSLATE("WARNING: this AC100 was started by an "
						"older U-Boot, not by the RenkuOS one."));
				warning.ReplaceFirst("%version%", fUBootVersion.String());
				text << "\n\n" << warning << " " << B_TRANSLATE("Other "
					"U-Boot versions most likely do not find RenkuOS on the "
					"internal memory. Install only if you will start the "
					"AC100 with the RenkuOS U-Boot: from the PC with "
					"tegrarcm, or installed on the internal memory with the "
					"option below.");
			}
			fTitle->SetText(step == kStepReadyToPartition
				? B_TRANSLATE("Ready to install (step 1 of 2)")
				: _ReadState() == "partitioned"
					? B_TRANSLATE("Ready to install (step 2 of 2)")
					: B_TRANSLATE("Ready to install"));
			fText->SetText(text.String());
			fAction->SetLabel(step == kStepReadyToPartition
				? B_TRANSLATE("Prepare the memory" B_UTF8_ELLIPSIS)
				: B_TRANSLATE("Install" B_UTF8_ELLIPSIS));
			fAction->MakeDefault(true);
			_SetProgress(100);
			break;
		}

		case kStepPartitioning:
			fTitle->SetText(B_TRANSLATE("Preparing the internal memory"));
			fText->SetText(B_TRANSLATE("Writing the new partition table."));
			break;

		case kStepRestartNeeded:
			fTitle->SetText(B_TRANSLATE("Restart needed (step 1 of 2 done)"));
			fText->SetText(B_TRANSLATE("The new partition table is written. "
				"Haiku reads it when it starts: restart the AC100 from the "
				"microSD card, then open \"Install to internal memory\" again "
				"for step 2.\n\nIf U-Boot was sent from the PC with tegrarcm, "
				"the AC100 does not come back by itself: switch it off and "
				"start it from the PC again, as the first time."));
			fAction->SetLabel(B_TRANSLATE("Restart"));
			fAction->MakeDefault(true);
			break;

		case kStepInstalling:
			fTitle->SetText(B_TRANSLATE("Installing"));
			fText->SetText(B_TRANSLATE("Formatting the internal memory, then "
				"copying the system and the home folder. This takes a while: "
				"do not switch the AC100 off."));
			fProgress->Reset();
			fProgress->SetMaxValue(100);
			break;

		case kStepInstalled:
		{
			BString text(B_TRANSLATE("RenkuOS is on the internal memory. "
				"Switch the AC100 off, remove the microSD card and start it "
				"again: U-Boot then starts RenkuOS from the internal "
				"memory."));
			if (fVolumeTotal > 0) {
				BString line(B_TRANSLATE("The RenkuOS volume on the internal "
					"memory has %total%, %free% of them free."));
				line.ReplaceFirst("%total%", gigabytes(fVolumeTotal).String());
				line.ReplaceFirst("%free%", gigabytes(fVolumeFree).String());
				text << "\n\n" << line;
			}
			if (fUBootWanted && !fUBootStaged) {
				text << "\n\n" << B_TRANSLATE("U-Boot could not be prepared "
					"for the internal memory: see the details. RenkuOS is "
					"installed all the same.");
			} else if (fUBootStaged) {
				text << "\n\n" << B_TRANSLATE("U-Boot is not installed yet: "
					"start the AC100 from the PC once more, as now but without "
					"the microSD card. U-Boot then installs itself on the "
					"internal memory, shows how it went and waits for a key. "
					"From then on the power button starts the AC100.");
			}
			text << "\n\n" << B_TRANSLATE("\"Install again\" repeats the "
				"installation.");
			fTitle->SetText(B_TRANSLATE("RenkuOS is installed"));
			fText->SetText(text.String());
			fProgress->Reset();
			fProgress->SetMaxValue(100);
			_SetProgress(100, B_TRANSLATE("Done"));
			fAction->SetLabel(B_TRANSLATE("Install again"));
			break;
		}

		case kStepFailed:
			fTitle->SetText(B_TRANSLATE("The installation stopped"));
			fText->SetText(_StopText().String());
			fAction->SetLabel(B_TRANSLATE("Check again"));
			break;
	}
	InvalidateLayout();
}


void
InstallWindow::_Run(const char* command, const char* confirmation,
	const char* argument)
{
	fRunning = command;
	fStop = "";
	fStopDetail = "";
	if (strcmp(command, "check") == 0) {
		fInstalledBefore = false;
		fOtherUBoot = false;
		fUBootVersion = "";
		fDisk = fUsed = fRoom = fSpare = 0;
	}
	BString header("\n$ ac100-install ");
	header << command;
	if (argument != NULL)
		header << " " << argument;
	header << "\n";
	fLog->Insert(fLog->TextLength(), header.String(), header.Length());

	RunArgs* args = new RunArgs;
	args->target = BMessenger(this);
	args->command = command;
	if (argument != NULL)
		args->argument = argument;
	if (confirmation != NULL)
		args->confirmation = confirmation;
	thread_id thread = spawn_thread(run_thread, "ac100-install",
		B_NORMAL_PRIORITY, args);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		delete args;
		fStopDetail = "could not start ac100-install";
		_SetStep(kStepFailed);
	}
}


void
InstallWindow::_Fact(const char* fact)
{
	long long a, b, c;
	char word[64];
	if (sscanf(fact, "disk %lld", &a) == 1)
		fDisk = a;
	else if (sscanf(fact, "space %lld %lld %lld", &a, &b, &c) == 3) {
		fUsed = a;
		fRoom = b;
		fSpare = c;
	} else if (sscanf(fact, "volume %lld %lld", &a, &b) == 2) {
		fVolumeTotal = a;
		fVolumeFree = b;
	} else if (strcmp(fact, "uboot staged") == 0)
		fUBootStaged = true;
	else if (strncmp(fact, "uboot other ", 12) == 0) {
		fOtherUBoot = true;
		fUBootVersion = fact + 12;
	} else if (strcmp(fact, "uboot unknown") == 0) {
		fOtherUBoot = true;
		fUBootVersion = "";
	}
	else if (strncmp(fact, "found earlier", 13) == 0)
		fInstalledBefore = true;
	else if (sscanf(fact, "stop %63s", word) == 1) {
		if (fStop.Length() == 0)
			fStop = word;
	} else if (sscanf(fact, "step %63s", word) == 1
		&& fStep == kStepInstalling) {
		// rough shares of the time the steps take
		if (strcmp(word, "format") == 0)
			_SetProgress(2, B_TRANSLATE("Formatting"));
		else if (strcmp(word, "system") == 0)
			_SetProgress(5, B_TRANSLATE("Copying the system"));
		else if (strcmp(word, "home") == 0)
			_SetProgress(70, B_TRANSLATE("Copying the home folder"));
		else if (strcmp(word, "boot") == 0)
			_SetProgress(92, B_TRANSLATE("Copying the boot files"));
		else if (strcmp(word, "finish") == 0)
			_SetProgress(95, B_TRANSLATE("Writing everything to the memory"));
	}
}


void
InstallWindow::_Output(const char* line)
{
	if (line[0] == '@') {
		BString fact(line + 1);
		fact.Trim();
		_Fact(fact.String());
		return;
	}

	fLog->Insert(fLog->TextLength(), line, strlen(line));
	fLog->ScrollToOffset(fLog->TextLength());

	const char* stop = strstr(line, "STOP: ");
	if (stop != NULL) {
		fStopDetail = stop + 6;
		fStopDetail.Trim();
	}
}


void
InstallWindow::_Done(int status)
{
	if (fRunning == "check") {
		if (status != 0) {
			_SetStep(kStepCheckFailed);
			return;
		}
		_SetStep(_ReadState() == "partitioned" || fInstalledBefore
			? kStepReadyToInstall : kStepReadyToPartition);
	} else if (fRunning == "partition") {
		if (status == kExitPartitioned) {
			// the table of an earlier installation is there: no restart
			_Install();
		} else if (status == 0)
			_SetStep(kStepRestartNeeded);
		else
			_SetStep(kStepFailed);
	} else if (fRunning == "install")
		_SetStep(status == 0 ? kStepInstalled : kStepFailed);
}


void
InstallWindow::_Install()
{
	fUBootStaged = false;
	_SetStep(kStepInstalling);
	fUBootWanted = fUBoot->Value() == B_CONTROL_ON;
	_Run("install", "INSTALL", fUBootWanted ? "uboot" : NULL);
}


void
InstallWindow::_Action()
{
	switch (fStep) {
		case kStepCheckFailed:
		case kStepFailed:
			_SetStep(kStepChecking);
			_Run("check", NULL);
			break;

		case kStepReadyToPartition:
		case kStepReadyToInstall:
		{
			BAlert* alert = new BAlert(B_TRANSLATE("Install"),
				B_TRANSLATE("Everything on the internal memory after its "
					"first 16 MB is erased: Android and its data, or an "
					"earlier RenkuOS with its files.\n\nIf it holds anything "
					"you want to keep, copy the whole internal memory to the "
					"PC first (U-Boot, \"Internal eMMC as USB disk\").\n\n"
					"Erase the internal memory and install RenkuOS?"),
				B_TRANSLATE("Cancel"), B_TRANSLATE("Erase and install"), NULL,
				B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			if (alert->Go() != 1)
				break;
			if (fStep == kStepReadyToPartition && !fInstalledBefore) {
				_SetStep(kStepPartitioning);
				_Run("partition", "ERASE-ANDROID-DATA");
			} else if (fInstalledBefore && _ReadState() != "partitioned") {
				// "partition" finds the table there and records the step
				_SetStep(kStepPartitioning);
				_Run("partition", NULL);
			} else
				_Install();
			break;
		}

		case kStepRestartNeeded:
			system("/bin/shutdown -r &");
			break;

		case kStepInstalled:
			unlink(kStateFile);
			_SetStep(kStepChecking);
			_Run("check", NULL);
			break;

		default:
			break;
	}
}


void
InstallWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgAction:
			_Action();
			break;

		case kMsgOutput:
		{
			const char* line;
			if (message->FindString("line", &line) == B_OK)
				_Output(line);
			break;
		}

		case kMsgDone:
			_Done(message->GetInt32("status", -1));
			break;

		default:
			BWindow::MessageReceived(message);
	}
}


bool
InstallWindow::QuitRequested()
{
	// ac100-install must not be cut off while it writes
	if (fStep == kStepPartitioning || fStep == kStepInstalling)
		return false;
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


int
main()
{
	BApplication app("application/x-vnd.atomozero-AC100-InstallLauncher");
	(new InstallWindow())->Show();
	app.Run();
	return 0;
}
