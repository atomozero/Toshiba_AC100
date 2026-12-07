/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 *
 * ac100-install: installs Haiku on the internal eMMC of the Toshiba AC100,
 * from a Haiku booted from the microSD card.
 *
 * The NVIDIA Tegra 2 boots from the start of the eMMC (BCT, partition table,
 * bootloader), followed by Android's recovery and boot images and its
 * partition table. Nothing is ever written in those first 16 MB: Haiku
 * replaces the rest of Android, from 16 MB to the end, described by a GPT
 * that only exists as the backup table in the last sectors of the disk
 * (Haiku and U-Boot both read it when the primary table is missing).
 *
 *   ac100-install                 checks the eMMC and shows the plan
 *   ac100-install partition       phase 1: writes the backup GPT
 *   ac100-install install         phase 2, after a restart: formats the
 *                                 partitions, copies the system and the home
 *                                 folder, sets up the EFI partition
 *
 * The GPT has no protective MBR in front of it (the first sector belongs to
 * the AC100's boot data), and only a U-Boot built with Tegra partition
 * support, like the RenkuOS one, accepts that: the check says which U-Boot
 * started the AC100 and warns when it is another one.
 *
 * Every step checks the previous one and stops at the first surprise. Both
 * writing phases ask to type a confirmation, and compare a checksum of the
 * protected area before and after.
 */


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <Drivers.h>
#include <fs_info.h>
#include <OS.h>

#include <algorithm>
#include <string>
#include <vector>


static const uint32 kSectorSize = 512;
static const int kExitPartitioned = 3;
	// "partition" found the table there already: go on with "install"
static const off_t kMB = 1024 * 1024;
static const off_t kProtectedSize = 16 * kMB;
	// never written, and checked before and after every phase
static const off_t kEfiSize = 32 * kMB;

// the stock Android layout of the AC100 eMMC
static const off_t kAndroidMbr = 14 * kMB + kMB / 2;
static const off_t kAndroidApp = 15 * kMB + kMB / 2;
static const off_t kAndroidCache = 315 * kMB + kMB / 2;
static const off_t kAndroidExtended = 717 * kMB + kMB / 2;

static const uint32 kEntryCount = 128;
static const uint32 kEntrySize = 128;
static const uint32 kEntrySectors = kEntryCount * kEntrySize / kSectorSize;

static const char* kTargetMount = "/AC100-Haiku";
static const char* kEfiMount = "/AC100-EFI";
static const char* kSourceEfiMount = "/AC100-SD-EFI";
static const char* kStateFile
	= "/boot/home/config/settings/ac100-install";
static const char* kLogFile = "/boot/home/ac100-install.log";
static const char* kUBootImage
	= "/boot/system/data/ac100-install/u-boot-ac100.bin";

static FILE* sLog;
static bool sTest;
static bool sGui;
	// AC100_INSTALL_GUI=1: "Install to internal memory" runs us, and reads
	// the facts from the lines starting with '@', to say them in the user's
	// language
	// AC100_INSTALL_TEST=1, for QEMU: the disk may be removable and the
	// system may run from another kind of disk


// #pragma mark - output


static void
say(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	fflush(stdout);
	if (sLog != NULL) {
		va_start(args, format);
		vfprintf(sLog, format, args);
		va_end(args);
		fflush(sLog);
	}
}


static void
gui(const char* format, ...)
{
	if (!sGui)
		return;
	va_list args;
	va_start(args, format);
	printf("@");
	vprintf(format, args);
	printf("\n");
	va_end(args);
	fflush(stdout);
}


static int
fail(const char* format, ...)
{
	char text[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	say("\nSTOP: %s\nNothing else was written. Log: %s\n", text, kLogFile);
	return 1;
}


static int
run(const char* format, ...)
{
	char command[2048];
	va_list args;
	va_start(args, format);
	vsnprintf(command, sizeof(command), format, args);
	va_end(args);
	say("  $ %s\n", command);
	int status = system(command);
	if (status != 0)
		say("    -> exit status %d\n", status);
	return status;
}


static bool
confirm(const char* word)
{
	say("\nType %s to go on, anything else stops: ", word);
	char line[64];
	if (fgets(line, sizeof(line), stdin) == NULL)
		return false;
	line[strcspn(line, "\r\n")] = '\0';
	if (sLog != NULL)
		fprintf(sLog, "%s\n", line);
	return strcmp(line, word) == 0;
}


// #pragma mark - disk access


struct Disk {
	std::string	path;		// raw device
	std::string	directory;	// /dev/disk/mmc/N
	int			fd;
	off_t		size;
	uint64		sectors;
};


static bool
read_at(int fd, off_t offset, void* buffer, size_t size)
{
	return read_pos(fd, offset, buffer, size) == (ssize_t)size;
}


/*!	The only function that writes to the eMMC. It refuses anything in the
	protected area, whoever computed the offset.
*/
static bool
write_at(const Disk& disk, off_t offset, const void* buffer, size_t size)
{
	if (offset < kProtectedSize || offset + (off_t)size > disk.size) {
		say("refused: write of %zu bytes at %lld is outside the Haiku area\n",
			size, (long long)offset);
		return false;
	}
	return write_pos(disk.fd, offset, buffer, size) == (ssize_t)size;
}


static uint16
le16(const uint8* data)
{
	return data[0] | (data[1] << 8);
}


static uint32
le32(const uint8* data)
{
	return le16(data) | ((uint32)le16(data + 2) << 16);
}


static void
put32(uint8* data, uint32 value)
{
	for (int i = 0; i < 4; i++)
		data[i] = value >> (8 * i);
}


static void
put64(uint8* data, uint64 value)
{
	for (int i = 0; i < 8; i++)
		data[i] = value >> (8 * i);
}


static uint32
crc32(const uint8* data, size_t size)
{
	uint32 crc = 0xffffffff;
	for (size_t i = 0; i < size; i++) {
		crc ^= data[i];
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320 & -(crc & 1));
	}
	return ~crc;
}


/*!	A checksum of the protected area, to show it did not change. */
static bool
protected_checksum(int fd, uint32* _checksum)
{
	const size_t kChunk = 1024 * 1024;
	uint8* buffer = (uint8*)malloc(kChunk);
	if (buffer == NULL)
		return false;
	uint32 crc = 0xffffffff;
	for (off_t offset = 0; offset < kProtectedSize; offset += kChunk) {
		if (!read_at(fd, offset, buffer, kChunk)) {
			free(buffer);
			return false;
		}
		for (size_t i = 0; i < kChunk; i++) {
			crc ^= buffer[i];
			for (int bit = 0; bit < 8; bit++)
				crc = (crc >> 1) ^ (0xedb88320 & -(crc & 1));
		}
		if ((offset / kChunk) % 128 == 127)
			say("    %lld MB\n", (long long)((offset + kChunk) / kMB));
	}
	free(buffer);
	*_checksum = ~crc;
	return true;
}


// #pragma mark - finding the eMMC


static std::string
boot_device()
{
	fs_info info;
	if (fs_stat_dev(dev_for_path("/boot"), &info) != 0)
		return "";
	return info.device_name;
}


/*!	The eMMC is the MMC disk that is not the boot disk and has the size of
	an AC100's eMMC: 16 GB on most units, 8 or 32 GB on some.
*/
static bool
find_emmc(Disk& disk, std::string& error)
{
	std::string boot = boot_device();
	say("Boot partition: %s\n", boot.c_str());
	if (boot.compare(0, 14, "/dev/disk/mmc/") != 0 && !sTest) {
		error = "Haiku must run from the microSD card (/dev/disk/mmc/...)";
		gui("stop not_sd");
		return false;
	}

	DIR* dir = opendir("/dev/disk/mmc");
	if (dir == NULL) {
		error = "no /dev/disk/mmc";
		return false;
	}
	int found = 0;
	while (dirent* entry = readdir(dir)) {
		if (entry->d_name[0] == '.')
			continue;
		std::string directory = std::string("/dev/disk/mmc/") + entry->d_name;
		std::string raw = directory + "/raw";
		if (boot.compare(0, directory.size() + 1, directory + "/") == 0) {
			say("  %s: the boot disk, left alone\n", raw.c_str());
			continue;
		}
		int fd = open(raw.c_str(), O_RDONLY);
		if (fd < 0)
			continue;
		device_geometry geometry;
		if (ioctl(fd, B_GET_GEOMETRY, &geometry, sizeof(geometry)) != 0) {
			close(fd);
			continue;
		}
		off_t size = (off_t)geometry.bytes_per_sector
			* geometry.sectors_per_track * geometry.cylinder_count
			* geometry.head_count;
		close(fd);
		say("  %s: %lld MB, %s\n", raw.c_str(), (long long)(size / kMB),
			geometry.removable ? "removable" : "fixed");
		if (geometry.bytes_per_sector != kSectorSize || size < 7000 * kMB
			|| size > 34000 * kMB || (geometry.removable && !sTest)) {
			continue;
		}
		disk.path = raw;
		disk.directory = directory;
		disk.size = size;
		disk.sectors = size / kSectorSize;
		found++;
	}
	closedir(dir);

	if (found != 1) {
		error = found == 0 ? "no 8, 16 or 32 GB eMMC found"
			: "more than one disk looks like the eMMC";
		gui("stop no_emmc");
		return false;
	}
	gui("disk %lld", (long long)(disk.size / kMB));
	return true;
}


/*!	Checks the eMMC holds what the stock AC100 has there: Android's partition
	table at 14.5 MB, its ext file systems at 15.5 and 315.5 MB, the extended
	partition at 717.5 MB.
*/
static bool
check_android_layout(int fd, std::string& error)
{
	say("Looking for the stock Android layout:\n");
	uint8 sector[kSectorSize];
	if (!read_at(fd, kAndroidMbr, sector, kSectorSize)
		|| sector[510] != 0x55 || sector[511] != 0xaa) {
		error = "no Android partition table at 14.5 MB: this is not the "
			"stock AC100 layout";
		return false;
	}
	static const struct {
		off_t		offset;
		const char*	name;
	} kExt[] = {
		{ kAndroidApp, "Android system (APP) at 15.5 MB" },
		{ kAndroidCache, "Android cache (CAC) at 315.5 MB" },
	};
	for (size_t i = 0; i < sizeof(kExt) / sizeof(kExt[0]); i++) {
		uint8 superblock[kSectorSize];
		if (!read_at(fd, kExt[i].offset + 1024, superblock, kSectorSize)
			|| le16(superblock + 56) != 0xef53) {
			error = std::string("no ext file system: ") + kExt[i].name;
			return false;
		}
		say("  found %s\n", kExt[i].name);
	}
	if (!read_at(fd, kAndroidExtended, sector, kSectorSize)
		|| sector[510] != 0x55 || sector[511] != 0xaa) {
		error = "no Android extended partition at 717.5 MB";
		return false;
	}
	say("  found the Android data area (extended partition) at 717.5 MB\n");
	gui("found android");
	return true;
}


/*!	Whether a RenkuOS image was written straight to the eMMC from the PC:
	its MBR is in the first sector, with the EFI partition at 4 MB. Its BFS
	partition is only as large as the image, and the first 16 MB no longer
	hold the AC100's own data, which this program never writes.
*/
static bool
is_raw_image(int fd)
{
	uint8 sector[kSectorSize];
	if (!read_at(fd, 0, sector, kSectorSize) || sector[510] != 0x55
		|| sector[511] != 0xaa) {
		return false;
	}
	// first partition entry: the start sector is at offset 8
	return le32(sector + 446 + 8) == 4 * kMB / kSectorSize;
}


// #pragma mark - the GPT


struct Layout {
	uint64	lastSector;
	uint64	entriesSector;
	uint64	firstUsable;
	uint64	lastUsable;
	uint64	efiStart;
	uint64	efiEnd;		// inclusive
	uint64	haikuStart;
	uint64	haikuEnd;	// inclusive
};


static Layout
compute_layout(const Disk& disk)
{
	Layout layout;
	layout.lastSector = disk.sectors - 1;
	layout.entriesSector = layout.lastSector - kEntrySectors;
	layout.firstUsable = kProtectedSize / kSectorSize;
	layout.lastUsable = layout.entriesSector - 1;
	layout.efiStart = layout.firstUsable;
	layout.efiEnd = layout.efiStart + kEfiSize / kSectorSize - 1;
	layout.haikuStart = layout.efiEnd + 1;
	// end on a MB boundary
	uint64 perMB = kMB / kSectorSize;
	layout.haikuEnd = (layout.lastUsable + 1) / perMB * perMB - 1;
	return layout;
}


/*!	The Haiku partition has to hold everything on the microSD card's system
	volume, with some room left: an 8 GB eMMC leaves about 7.5 GB for it.
*/
static bool
check_space(const Layout& layout, std::string& error)
{
	static const off_t kSpare = 512 * kMB;
	fs_info info;
	if (fs_stat_dev(dev_for_path("/boot"), &info) != 0) {
		error = "cannot read the size of the system on the microSD card";
		return false;
	}
	off_t used = (info.total_blocks - info.free_blocks) * info.block_size;
	off_t room = (off_t)(layout.haikuEnd - layout.haikuStart + 1)
		* kSectorSize;
	say("  the system on the microSD card uses %lld MB, the Haiku partition "
		"has %lld MB\n", (long long)(used / kMB), (long long)(room / kMB));
	gui("space %lld %lld %lld", (long long)(used / kMB),
		(long long)(room / kMB), (long long)(kSpare / kMB));
	if (used + kSpare > room) {
		gui("stop no_space");
		char text[200];
		snprintf(text, sizeof(text), "the system uses %lld MB, more than fits "
			"in the %lld MB of the Haiku partition with %lld MB to spare: "
			"delete some files and try again", (long long)(used / kMB),
			(long long)(room / kMB), (long long)(kSpare / kMB));
		error = text;
		return false;
	}
	return true;
}


static void
put_guid(uint8* data, const char* text)
{
	// "C12A7328-F81F-11D2-BA4B-00A0C93EC93B": the first three groups are
	// stored little endian
	unsigned int b[16];
	sscanf(text, "%2x%2x%2x%2x-%2x%2x-%2x%2x-%2x%2x-%2x%2x%2x%2x%2x%2x",
		&b[3], &b[2], &b[1], &b[0], &b[5], &b[4], &b[7], &b[6], &b[8], &b[9],
		&b[10], &b[11], &b[12], &b[13], &b[14], &b[15]);
	for (int i = 0; i < 16; i++)
		data[i] = b[i];
}


static void
put_name(uint8* data, const char* name)
{
	for (int i = 0; name[i] != '\0' && i < 36; i++) {
		data[i * 2] = name[i];
		data[i * 2 + 1] = 0;
	}
}


static void
random_guid(uint8* data)
{
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd < 0 || read(fd, data, 16) != 16) {
		for (int i = 0; i < 16; i++)
			data[i] = (uint8)(system_time() >> (i % 8 * 8)) ^ (i * 37);
	}
	if (fd >= 0)
		close(fd);
	data[7] = (data[7] & 0x0f) | 0x40;	// version 4
	data[8] = (data[8] & 0x3f) | 0x80;
}


/*!	Builds the entries and the backup header. */
static void
build_gpt(const Layout& layout, uint8* entries, uint8* header)
{
	memset(entries, 0, kEntryCount * kEntrySize);

	uint8* efi = entries;
	put_guid(efi, "C12A7328-F81F-11D2-BA4B-00A0C93EC93B");
	random_guid(efi + 16);
	put64(efi + 32, layout.efiStart);
	put64(efi + 40, layout.efiEnd);
	put64(efi + 48, 1ULL << 2);
		// legacy BIOS bootable: U-Boot looks for the EFI loader there
	put_name(efi + 56, "AC100 EFI");

	uint8* haiku = entries + kEntrySize;
	put_guid(haiku, "42465331-3BA3-10F1-802A-4861696B7521");
	random_guid(haiku + 16);
	put64(haiku + 32, layout.haikuStart);
	put64(haiku + 40, layout.haikuEnd);
	put_name(haiku + 56, "Haiku");

	memset(header, 0, kSectorSize);
	memcpy(header, "EFI PART", 8);
	put32(header + 8, 0x00010000);
	put32(header + 12, 92);
	put64(header + 24, layout.lastSector);	// this header
	put64(header + 32, 1);					// where the primary would be
	put64(header + 40, layout.firstUsable);
	put64(header + 48, layout.lastUsable);
	random_guid(header + 56);
	put64(header + 72, layout.entriesSector);
	put32(header + 80, kEntryCount);
	put32(header + 84, kEntrySize);
	put32(header + 88, crc32(entries, kEntryCount * kEntrySize));
	put32(header + 16, crc32(header, 92));
}


/*!	Reads the backup GPT back and checks it describes our two partitions. */
static bool
check_gpt(const Disk& disk, const Layout& layout, std::string& error)
{
	uint8 header[kSectorSize];
	if (!read_at(disk.fd, layout.lastSector * kSectorSize, header,
			kSectorSize) || memcmp(header, "EFI PART", 8) != 0) {
		error = "no backup GPT header in the last sector";
		return false;
	}
	uint32 headerCRC = le32(header + 16);
	put32(header + 16, 0);
	if (crc32(header, 92) != headerCRC) {
		error = "the backup GPT header has a wrong checksum";
		return false;
	}
	std::vector<uint8> entries(kEntryCount * kEntrySize);
	if (!read_at(disk.fd, layout.entriesSector * kSectorSize, entries.data(),
			entries.size())
		|| crc32(entries.data(), entries.size()) != le32(header + 88)) {
		error = "the backup GPT entries have a wrong checksum";
		return false;
	}
	uint64 efiStart = le32(&entries[32]) | ((uint64)le32(&entries[36]) << 32);
	uint64 haikuStart = le32(&entries[kEntrySize + 32])
		| ((uint64)le32(&entries[kEntrySize + 36]) << 32);
	if (efiStart != layout.efiStart || haikuStart != layout.haikuStart) {
		error = "the backup GPT does not hold the expected partitions";
		return false;
	}
	return true;
}


// #pragma mark - state between the phases


static bool
save_state(const char* phase, uint32 checksum)
{
	FILE* file = fopen(kStateFile, "w");
	if (file == NULL)
		return false;
	fprintf(file, "phase %s\nprotected_crc %08lx\n", phase,
		(unsigned long)checksum);
	fflush(file);
	fsync(fileno(file));
	fclose(file);
	sync();
	return true;
}


static bool
load_state(std::string& phase, uint32& checksum)
{
	FILE* file = fopen(kStateFile, "r");
	if (file == NULL)
		return false;
	char name[64];
	unsigned long crc = 0;
	bool ok = fscanf(file, "phase %63s protected_crc %lx", name, &crc) == 2;
	fclose(file);
	phase = name;
	checksum = crc;
	return ok;
}


// #pragma mark - phases


static void
show_plan(const Disk& disk, const Layout& layout)
{
	say("\nPlan for %s (%llu sectors of 512 bytes):\n", disk.path.c_str(),
		(unsigned long long)disk.sectors);
	say("  0 - 16 MB           BCT, bootloader, recovery, boot: never written\n");
	say("  %llu - %llu MB   EFI partition (FAT, U-Boot reads the loader "
		"from it)\n", (unsigned long long)(layout.efiStart * 512 / kMB),
		(unsigned long long)((layout.efiEnd + 1) * 512 / kMB));
	say("  %llu - %llu MB  Haiku (BFS)\n",
		(unsigned long long)(layout.haikuStart * 512 / kMB),
		(unsigned long long)((layout.haikuEnd + 1) * 512 / kMB));
	say("  last 33 sectors     backup GPT describing the two partitions\n");
	say("Android (system, cache and user data) is overwritten; the bootloader "
		"stays.\n");
}


static int
phase_partition(Disk& disk, const Layout& layout, bool dryRun)
{
	show_plan(disk, layout);
	if (dryRun) {
		say("\nNothing written. \"ac100-install partition\" writes the "
			"backup GPT.\n");
		return 0;
	}

	say("\nBefore going on, the whole eMMC must be backed up on the PC "
		"(U-Boot \"ums\", see docs/AC100_BOOT.md).\n");
	if (!confirm("ERASE-ANDROID-DATA"))
		return fail("not confirmed");

	close(disk.fd);
	disk.fd = open(disk.path.c_str(), O_RDWR);
	if (disk.fd < 0)
		return fail("cannot open %s for writing: %s", disk.path.c_str(),
			strerror(errno));

	say("\nChecksum of the protected first 16 MB:\n");
	uint32 before;
	if (!protected_checksum(disk.fd, &before))
		return fail("cannot read the protected area");
	say("  %08lx\n", (unsigned long)before);

	uint8 entries[kEntryCount * kEntrySize];
	uint8 header[kSectorSize];
	build_gpt(layout, entries, header);

	say("Writing the backup GPT entries at sector %llu and its header at "
		"sector %llu\n", (unsigned long long)layout.entriesSector,
		(unsigned long long)layout.lastSector);
	if (!write_at(disk, layout.entriesSector * kSectorSize, entries,
			sizeof(entries))
		|| !write_at(disk, layout.lastSector * kSectorSize, header,
			sizeof(header))) {
		return fail("writing the GPT failed: %s", strerror(errno));
	}
	fsync(disk.fd);

	std::string error;
	if (!check_gpt(disk, layout, error))
		return fail("%s", error.c_str());
	say("  read back: correct\n");

	uint32 after;
	if (!protected_checksum(disk.fd, &after) || after != before) {
		gui("stop protected_changed");
		return fail("THE PROTECTED AREA CHANGED (%08lx -> %08lx)",
			(unsigned long)before, (unsigned long)after);
	}
	say("  protected area unchanged (%08lx)\n", (unsigned long)after);

	if (!save_state("partitioned", before))
		return fail("cannot save %s", kStateFile);

	say("\nPhase 1 done. Shut down, start Haiku from the microSD again, "
		"then run \"ac100-install install\".\n");
	return 0;
}


static bool
partition_offset(const std::string& path, off_t* _offset, off_t* _size)
{
	int fd = open(path.c_str(), O_RDONLY);
	if (fd < 0)
		return false;
	partition_info info;
	bool ok = ioctl(fd, B_GET_PARTITION_INFO, &info, sizeof(info)) == 0;
	close(fd);
	if (ok) {
		*_offset = info.offset;
		*_size = info.size;
	}
	return ok;
}


static bool
find_sd_efi(std::string& path)
{
	std::string boot = boot_device();
	size_t slash = boot.rfind('/');
	if (slash == std::string::npos)
		return false;
	path = boot.substr(0, slash) + "/0";
	return access(path.c_str(), F_OK) == 0;
}


/*!	Asks U-Boot to install itself on the eMMC: puts its image and a request
	in ac100-uboot/ on the EFI partition of the eMMC, mounted at
	\a efiMount. The next time the AC100 starts the U-Boot of this release
	(sent over USB), its "ac100_uboot" command finds them, checks the boot
	partitions, and in \a mode "install" writes U-Boot there and a BCT that
	starts it first, keeping the bootloader the unit had as the fallback;
	"check" only saves what it would write. Haiku itself cannot reach the
	boot partitions.
*/
static bool
stage_uboot(const char* efiMount, const char* mode)
{
	FILE* file = fopen(kUBootImage, "rb");
	if (file == NULL) {
		say("  cannot open %s\n", kUBootImage);
		return false;
	}
	std::vector<uint8> image(2 * kMB);
	size_t length = fread(image.data(), 1, image.size(), file);
	bool tooLarge = fgetc(file) != EOF;
	fclose(file);
	if (length == 0 || tooLarge) {
		say("  %s has a wrong size\n", kUBootImage);
		return false;
	}
	uint32 crc = crc32(image.data(), length);

	char path[256];
	snprintf(path, sizeof(path), "%s/ac100-uboot", efiMount);
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/ac100-uboot/u-boot.bin", efiMount);
	file = fopen(path, "wb");
	bool ok = file != NULL && fwrite(image.data(), 1, length, file) == length;
	if (file != NULL)
		ok = fclose(file) == 0 && ok;

	// read it back: U-Boot checks the CRC too, but better to know now
	std::vector<uint8> check(length + 1);
	file = ok ? fopen(path, "rb") : NULL;
	ok = file != NULL && fread(check.data(), 1, check.size(), file) == length
		&& memcmp(check.data(), image.data(), length) == 0;
	if (file != NULL)
		fclose(file);

	snprintf(path, sizeof(path), "%s/ac100-uboot/request.txt", efiMount);
	file = ok ? fopen(path, "w") : NULL;
	ok = file != NULL && fprintf(file, "mode=%s\nsize=%zu\ncrc32=%08lx\n",
		mode, length, (unsigned long)crc) > 0;
	if (file != NULL)
		ok = fclose(file) == 0 && ok;
	if (!ok) {
		say("  cannot write the U-Boot request on the EFI partition\n");
		return false;
	}
	say("  U-Boot (%zu bytes, crc32 %08lx) and the request (%s) are in "
		"ac100-uboot/ on the EFI partition of the eMMC\n", length,
		(unsigned long)crc, mode);
	return true;
}


static int
phase_install(Disk& disk, const Layout& layout, const char* ubootMode)
{
	// The backup GPT is what tells phase 1 was done; the state file only
	// adds the checksum taken before it wrote anything.
	std::string error;
	if (!check_gpt(disk, layout, error)) {
		return fail("%s: run \"ac100-install partition\" and restart first",
			error.c_str());
	}

	say("\nChecksum of the protected first 16 MB:\n");
	uint32 savedChecksum;
	if (!protected_checksum(disk.fd, &savedChecksum))
		return fail("cannot read the protected area");
	std::string phase;
	uint32 phase1Checksum;
	if (load_state(phase, phase1Checksum)) {
		if (phase1Checksum != savedChecksum) {
			gui("stop protected_changed");
			return fail("THE PROTECTED AREA CHANGED since phase 1 (%08lx -> "
				"%08lx)", (unsigned long)phase1Checksum,
				(unsigned long)savedChecksum);
		}
		say("  %08lx, as after phase 1\n", (unsigned long)savedChecksum);
	} else
		say("  %08lx (no record of phase 1 found)\n",
			(unsigned long)savedChecksum);

	std::string efiDevice = disk.directory + "/0";
	std::string haikuDevice = disk.directory + "/1";
	off_t offset, size;
	if (!partition_offset(efiDevice, &offset, &size)
		|| offset != (off_t)(layout.efiStart * kSectorSize)) {
		return fail("Haiku does not see the EFI partition at the right place "
			"(%s); was the machine restarted?", efiDevice.c_str());
	}
	if (!partition_offset(haikuDevice, &offset, &size)
		|| offset != (off_t)(layout.haikuStart * kSectorSize)) {
		return fail("Haiku does not see the BFS partition at the right place "
			"(%s)", haikuDevice.c_str());
	}
	say("  %s and %s are where they should be\n", efiDevice.c_str(),
		haikuDevice.c_str());

	std::string sourceEfi;
	if (!find_sd_efi(sourceEfi))
		return fail("cannot find the EFI partition of the microSD card");

	say("\nThis formats %s and %s, then copies the system and the home "
		"folder.\n", efiDevice.c_str(), haikuDevice.c_str());
	if (!confirm("INSTALL"))
		return fail("not confirmed");

	gui("step format");
	if (run("mkfs -q -t fat -o 'fat 16' %s 'AC100 EFI'", efiDevice.c_str())
			!= 0
		|| run("mkfs -q -t bfs %s Haiku", haikuDevice.c_str()) != 0) {
		return fail("formatting failed");
	}

	mkdir(kTargetMount, 0755);
	mkdir(kEfiMount, 0755);
	mkdir(kSourceEfiMount, 0755);
	if (run("mount %s %s", haikuDevice.c_str(), kTargetMount) != 0
		|| run("mount %s %s", efiDevice.c_str(), kEfiMount) != 0
		|| run("mount -ro %s %s", sourceEfi.c_str(), kSourceEfiMount) != 0) {
		return fail("mounting failed");
	}

	say("\nCopying (this takes a while):\n");
	int failed = 0;
	// The layout of a fresh image: /boot/system and ~/config are packagefs
	// views, only their writable parts are copied, the rest comes from the
	// packages. The package state is left out, so that the new system does
	// its first boot processing like a fresh image.
	gui("step system");
	failed |= run("mkdir -p %s/system/cache/package-repositories "
		"%s/system/cache/tmp %s/system/var/empty %s/system/var/log",
		kTargetMount, kTargetMount, kTargetMount, kTargetMount);
	failed |= run("copyattr -d -r /boot/system/packages %s/system/",
		kTargetMount);
	failed |= run("rm -rf %s/system/packages/administrative", kTargetMount);
	// the installer is only needed on the microSD card
	failed |= run("rm -f %s/system/packages/ac100_install-*.hpkg",
		kTargetMount);
	failed |= run("copyattr -d -r /boot/system/settings %s/system/",
		kTargetMount);
	failed |= run("copyattr -d -r /boot/system/non-packaged %s/system/",
		kTargetMount);
	gui("step home");
	failed |= run("mkdir -p %s/home/config/cache %s/home/config/var",
		kTargetMount, kTargetMount);
	failed |= run("cd /boot/home && for f in * .[!.]*; do "
		"[ \"$f\" = config ] || [ ! -e \"$f\" ] || "
		"copyattr -d -r \"$f\" %s/home/ || exit 1; done", kTargetMount);
	failed |= run("for d in settings packages non-packaged; do "
		"copyattr -d -r /boot/home/config/$d %s/home/config/ || exit 1; done",
		kTargetMount);
	failed |= run("rm -rf %s/home/config/packages/administrative "
		"%s/home/config/settings/ac100-install "
		"\"%s/home/Desktop/Install to internal memory\"", kTargetMount,
		kTargetMount, kTargetMount);
	gui("step boot");
	failed |= run("cp -r %s/EFI %s/", kSourceEfiMount, kEfiMount);
	failed |= run("for f in %s/*.dtb %s/*.scr; do [ -e \"$f\" ] && cp \"$f\" "
		"%s/; done; true", kSourceEfiMount, kSourceEfiMount, kEfiMount);
	// the kernel writes its log to a preallocated file on the EFI partition
	failed |= run("dd if=/dev/zero bs=1024 count=256 2>/dev/null | tr '\\0' "
		"' ' > %s/AC100LOG.TXT", kEfiMount);
	if (failed != 0)
		return fail("copying failed");

	if (ubootMode != NULL) {
		say("\nU-Boot for the internal memory:\n");
		if (stage_uboot(kEfiMount, ubootMode))
			gui("uboot staged");
		else
			gui("uboot failed");
	}

	gui("step finish");
	run("sync");
	fs_info targetInfo;
	if (fs_stat_dev(dev_for_path(kTargetMount), &targetInfo) == 0) {
		say("\nThe Haiku volume on the eMMC has %lld MB, %lld MB of them "
			"free.\n", (long long)(targetInfo.total_blocks
				* targetInfo.block_size / kMB),
			(long long)(targetInfo.free_blocks * targetInfo.block_size / kMB));
		gui("volume %lld %lld", (long long)(targetInfo.total_blocks
				* targetInfo.block_size / kMB),
			(long long)(targetInfo.free_blocks * targetInfo.block_size / kMB));
	}
	run("unmount %s", kSourceEfiMount);
	run("unmount %s", kEfiMount);
	run("unmount %s", kTargetMount);

	say("\nChecksum of the protected first 16 MB:\n");
	uint32 after;
	if (!protected_checksum(disk.fd, &after) || after != savedChecksum) {
		gui("stop protected_changed");
		return fail("THE PROTECTED AREA CHANGED (%08lx -> %08lx)",
			(unsigned long)savedChecksum, (unsigned long)after);
	}
	say("  unchanged (%08lx)\n", (unsigned long)after);

	save_state("installed", after);
	say("\nHaiku is installed on the eMMC. To start it from there, remove "
		"the microSD card before loading U-Boot from the PC.\n");
	return 0;
}


// #pragma mark - the U-Boot that started the AC100


static uint32
fdt32(const uint8* p)
{
	return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8)
		| p[3];
}


/*!	Reads the version U-Boot wrote in /chosen/u-boot,version of the device
	tree it handed to Haiku. False when there is none: no device tree, or a
	U-Boot older than 2023, which does not write it.
*/
static bool
running_uboot_version(std::string& version)
{
	int fd = open("/dev/bus/fdt/blob", O_RDONLY);
	if (fd < 0)
		return false;
	std::vector<uint8> blob;
	uint8 buffer[4096];
	ssize_t bytes;
	while ((bytes = read(fd, buffer, sizeof(buffer))) > 0
		&& blob.size() < 1024 * 1024) {
		blob.insert(blob.end(), buffer, buffer + bytes);
	}
	close(fd);
	if (blob.size() < 40 || fdt32(&blob[0]) != 0xd00dfeed)
		return false;

	size_t size = std::min((size_t)fdt32(&blob[4]), blob.size());
	size_t structs = fdt32(&blob[8]);
	size_t strings = fdt32(&blob[12]);
	size_t offset = structs;
	int depth = 0;
	bool inChosen = false;
	while (offset + 4 <= size) {
		uint32 token = fdt32(&blob[offset]);
		offset += 4;
		if (token == 1) {
			// FDT_BEGIN_NODE, with its name
			const char* name = (const char*)&blob[offset];
			size_t length = strnlen(name, size - offset);
			depth++;
			if (depth == 2)
				inChosen = strcmp(name, "chosen") == 0;
			offset = (offset + length + 1 + 3) & ~(size_t)3;
		} else if (token == 2) {
			// FDT_END_NODE
			if (depth == 2)
				inChosen = false;
			depth--;
		} else if (token == 3) {
			// FDT_PROP: length, name offset, value
			if (offset + 8 > size)
				return false;
			uint32 length = fdt32(&blob[offset]);
			uint32 nameOffset = fdt32(&blob[offset + 4]);
			offset += 8;
			if (offset + length > size)
				return false;
			if (inChosen && depth == 2 && strings + nameOffset < size
				&& strcmp((const char*)&blob[strings + nameOffset],
					"u-boot,version") == 0) {
				version.assign((const char*)&blob[offset],
					strnlen((const char*)&blob[offset], length));
				return !version.empty();
			}
			offset = (offset + length + 3) & ~(size_t)3;
		} else if (token == 4) {
			// FDT_NOP
		} else
			break;
	}
	return false;
}


/*!	The RenkuOS U-Boot has "-renkuos" in its version (CONFIG_LOCALVERSION);
	the ones built before that carry the commit of our patched tree
	(2026.10-g27388b1f5b6a, "-dirty" when built with local changes).
*/
static bool
is_renkuos_uboot(const std::string& version)
{
	return version.find("-renkuos") != std::string::npos
		|| version.compare(0, 21, "2026.10-g27388b1f5b6a") == 0;
}


static void
check_uboot()
{
	std::string version;
	if (!running_uboot_version(version)) {
		gui("uboot unknown");
		say("U-Boot: the one that started this AC100 does not say its "
			"version, so it is not the RenkuOS one\n");
	} else if (is_renkuos_uboot(version)) {
		gui("uboot renkuos %s", version.c_str());
		say("U-Boot: %s, the RenkuOS one\n", version.c_str());
		return;
	} else {
		gui("uboot other %s", version.c_str());
		say("U-Boot: %s, not the RenkuOS one\n", version.c_str());
	}
	say("  WARNING: other U-Boot versions most likely do not find RenkuOS on "
		"the internal memory (its partition table has no protective MBR). "
		"Start the AC100 with the RenkuOS U-Boot afterwards: from the PC "
		"with tegrarcm, or installed on the eMMC.\n");
}


int
main(int argc, char** argv)
{
	const char* command = argc > 1 ? argv[1] : "check";
	// "install uboot" also asks U-Boot to install itself on the eMMC (see
	// stage_uboot()), "install uboot-check" asks it only to check
	const char* ubootMode = NULL;
	if (argc > 2 && strcmp(argv[2], "uboot") == 0)
		ubootMode = "install";
	else if (argc > 2 && strcmp(argv[2], "uboot-check") == 0)
		ubootMode = "check";
	if ((strcmp(command, "check") != 0 && strcmp(command, "partition") != 0
			&& strcmp(command, "install") != 0)
		|| (argc > 2 && (ubootMode == NULL
			|| strcmp(command, "install") != 0))) {
		fprintf(stderr, "usage: %s [check | partition | install "
			"[uboot | uboot-check]]\n", argv[0]);
		return 2;
	}

	sGui = getenv("AC100_INSTALL_GUI") != NULL
		&& strcmp(getenv("AC100_INSTALL_GUI"), "1") == 0;
	sTest = getenv("AC100_INSTALL_TEST") != NULL
		&& strcmp(getenv("AC100_INSTALL_TEST"), "1") == 0;
	sLog = fopen(kLogFile, "a");
	if (sTest)
		say("TEST MODE (AC100_INSTALL_TEST=1)\n");
	say("ac100-install %s\n", command);

	check_uboot();

	Disk disk;
	std::string error;
	if (!find_emmc(disk, error))
		return fail("%s", error.c_str());
	disk.fd = open(disk.path.c_str(), O_RDONLY);
	if (disk.fd < 0)
		return fail("cannot open %s: %s", disk.path.c_str(), strerror(errno));
	say("eMMC: %s\n", disk.path.c_str());

	Layout layout = compute_layout(disk);

	// An eMMC installed before by this program can be installed again: its
	// backup GPT is the one we would write.
	std::string gptError;
	bool installedBefore = check_gpt(disk, layout, gptError);
	if (installedBefore) {
		gui("found earlier");
		say("  found an earlier installation of RenkuOS (its partition table "
			"is the one this program writes): it will be replaced\n");
	} else if (!check_android_layout(disk.fd, error)) {
		if (is_raw_image(disk.fd))
			gui("stop raw_image");
		else
			gui("stop not_stock");
		if (is_raw_image(disk.fd)) {
			return fail("a RenkuOS image was written straight to the eMMC, so "
				"its system partition is only as large as the image and the "
				"AC100's own boot data in the first 16 MB is gone. This "
				"program cannot repair that: restore the eMMC backup made "
				"before (or Android), then run it again. See INSTALL.md.");
		}
		return fail("%s", error.c_str());
	}

	if (!check_space(layout, error))
		return fail("%s", error.c_str());

	if (strcmp(command, "install") == 0)
		return phase_install(disk, layout, ubootMode);

	if (installedBefore) {
		show_plan(disk, layout);
		say("\nThe partition table is already there: nothing to write in "
			"phase 1, and no restart is needed.\n");
		if (strcmp(command, "partition") == 0) {
			uint32 checksum;
			if (!protected_checksum(disk.fd, &checksum)
				|| !save_state("partitioned", checksum)) {
				return fail("cannot save %s", kStateFile);
			}
			say("Run \"ac100-install install\" now.\n");
			return kExitPartitioned;
		}
		return 0;
	}
	return phase_partition(disk, layout, strcmp(command, "check") == 0);
}
