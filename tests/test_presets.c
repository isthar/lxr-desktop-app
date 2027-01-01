/*
 * test_presets.c
 *
 * Host test of the preset manager's memory accesses (task E4.7): the project
 * re-save (empty_directory() in Core/Src/Preset/presetManager.c), and the
 * kit-slot and project numbers that come off the card or in by MIDI. fw 1.7
 * wrote and read past the 13-byte currentFolder, the 64 kits of mainParameters
 * and the 64 slots of savefileNames for them. Also the active step that NRPN 121
 * sets (frontParser_parseNrpn() in Core/Src/frontPanelParser.c, task E4.8): fw 1.7
 * took 0-127 for the 64 steps, and the step page wrote pattern data past them.
 * And the morph flag of stage 1b's F10: preset_morphBusy() is 1 while
 * preset_morph_tick() still has sound parameters to send.
 *
 * presetManager.c and Core/Src/frontPanelParser.c are compiled as they are,
 * against the stand-in headers in tests/stubs/presets/ and tests/stubs/, the
 * firmware's FatFs header with its configuration, and the stand-in functions
 * below. The card is an in-memory one: a table of files and folders, with the
 * FatFs calls the preset manager makes. Three names are changed for this target
 * (tests/CMakeLists.txt): currentFolder, savefileNames and mainParameters become
 * pointers to arrays of their size, which the test points into larger buffers.
 * The bytes past each array are guard bytes: an access past it lands there, also
 * without a sanitizer, and the test sees it.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <math.h>
#include "seqc_test.h"

#include <stddef.h>

#include "frontPanelParser_ui.h"
#include "lcd.h"
#include "menu/CcNr2Text.h"
#include "menu/menu.h"
#include "Preset/PresetManager.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/Sequencer/sequencer.h"
#include "Soundengine/Soundengine.h"
#include "buttonHandler.h"
#include "IO/uart.h"
#include "ledHandler.h"

#define GUARD_BYTE 0xA5
#define FOLDER_SIZE 13
#define FOLDER_GUARD 51
#define NAME_SLOT_SIZE (NUM_SAVEFILE_NAMES * 8)
#define KIT_SIZE END_OF_SOUND_PARAMETERS
#define SLOTS_WITH_GUARD 256	/* a slot byte is a uint8_t: 64 slots and 192 guard slots */

_Static_assert(sizeof currentFolder == FOLDER_SIZE, "currentFolder of presetManager.c");
_Static_assert(sizeof savefileNames == NUM_KIT_SLOTS * NAME_SLOT_SIZE, "savefileNames of presetManager.c");
_Static_assert(sizeof mainParameters == NUM_KIT_SLOTS * KIT_SIZE, "mainParameters of menu.h");

//------------------------------------------------------------------------------
// The arrays and their guard bytes
//------------------------------------------------------------------------------
static char folderMemory[FOLDER_SIZE + FOLDER_GUARD];
static char namesMemory[SLOTS_WITH_GUARD * NAME_SLOT_SIZE];
static uint8_t kitsMemory[SLOTS_WITH_GUARD * KIT_SIZE];

/* mainParameters is defined in menu.c on the device; here it is the test's */
uint8_t (*preset_mainTable)[NUM_KIT_SLOTS][END_OF_SOUND_PARAMETERS];

/** guard bytes past the end of the first size bytes of memory that changed */
static long changedPast(const void *memory, size_t size, size_t total)
{
	const uint8_t *m = memory;
	long n = 0;
	for (size_t i = size; i < total; i++)
		if (m[i] != GUARD_BYTE)
			n++;
	return n;
}

static long folderGuardChanged(void) { return changedPast(folderMemory, FOLDER_SIZE, sizeof folderMemory); }
static long namesGuardChanged(void) { return changedPast(namesMemory, sizeof savefileNames, sizeof namesMemory); }
static long kitsGuardChanged(void) { return changedPast(kitsMemory, sizeof mainParameters, sizeof kitsMemory); }

//------------------------------------------------------------------------------
// The in-memory card
//------------------------------------------------------------------------------
#define CARD_ENTRIES 320
#define CARD_PATH 80

typedef struct {
	int used;
	int isDir;
	char path[CARD_PATH];	/* absolute, without a trailing '/' */
	uint8_t *data;
	UINT len;
} CardEntry;

static CardEntry card[CARD_ENTRIES];
static char cardCwd[CARD_PATH] = "/";
static int cardOpenFile = -1;
/* LICHOMAT v0.7 (quality review of group B): failures on demand, each for the files whose
 * absolute path holds the given name: f_open() of one returns cardFailOpenResult; f_write() to
 * one writes nothing and returns FR_OK, as FatFs does on a full card; f_read() of one returns
 * FR_DISK_ERR (cardFailRead); f_close() of one returns
 * FR_DISK_ERR and leaves it open, as FatFs's f_close() does when its f_sync() fails. With
 * cardFailWrite > 0 the cardFailWrite-th f_write() from now returns FR_DISK_ERR; with
 * cardShortWrite > 0 the cardShortWrite-th one writes nothing and returns FR_OK; with
 * cardFailReadNth > 0 the cardFailReadNth-th f_read() from now returns FR_DISK_ERR. cardReset()
 * clears them. */
static const char *cardFailOpen, *cardFull, *cardFailClose, *cardFailRead;
static FRESULT cardFailOpenResult = FR_DISK_ERR;
static int cardFailWrite, cardShortWrite, cardFailReadNth;

static int lowerChar(int c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; }

/** FatFs 8.3 names are not case sensitive */
static int sameName(const char *a, const char *b)
{
	for (; *a && *b; a++, b++)
		if (lowerChar((unsigned char)*a) != lowerChar((unsigned char)*b))
			return 0;
	return *a == *b;
}

/** '*' and '?' as f_findfirst() takes them */
static int matches(const char *pattern, const char *name)
{
	if (*pattern == 0)
		return *name == 0;
	if (*pattern == '*')
		return matches(pattern + 1, name) || (*name && matches(pattern, name + 1));
	if (*name && (*pattern == '?' || lowerChar((unsigned char)*pattern) == lowerChar((unsigned char)*name)))
		return matches(pattern + 1, name + 1);
	return 0;
}

/** path as an absolute one, cut at CARD_PATH - 1 characters */
static void absolutePath(char *out, const char *path)
{
	size_t n = 0;
	if (path[0] != '/') {
		for (const char *c = cardCwd; *c && n < CARD_PATH - 1; c++)
			out[n++] = *c;
		if (strcmp(cardCwd, "/") != 0 && n < CARD_PATH - 1)
			out[n++] = '/';
	}
	for (const char *c = path; *c && n < CARD_PATH - 1; c++)
		out[n++] = *c;
	out[n] = 0;
}

static int findAbsolute(const char *abs)
{
	for (int i = 0; i < CARD_ENTRIES; i++)
		if (card[i].used && sameName(card[i].path, abs))
			return i;
	return -1;
}

static int find(const char *path)
{
	char abs[CARD_PATH];
	absolutePath(abs, path);
	return findAbsolute(abs);
}

/** the name of entry i if it is in folder dir, or NULL */
static const char *nameIn(int i, const char *dir)
{
	const char *slash = strrchr(card[i].path, '/');
	size_t dirLen = (size_t)(slash - card[i].path);
	if (strcmp(dir, "/") == 0)
		return dirLen == 0 ? slash + 1 : NULL;
	if (dirLen != strlen(dir))
		return NULL;
	for (size_t k = 0; k < dirLen; k++)
		if (lowerChar((unsigned char)card[i].path[k]) != lowerChar((unsigned char)dir[k]))
			return NULL;
	return slash + 1;
}

static int addEntry(const char *path, int isDir)
{
	for (int i = 0; i < CARD_ENTRIES; i++)
		if (!card[i].used) {
			card[i] = (CardEntry){ .used = 1, .isDir = isDir };
			absolutePath(card[i].path, path);
			return i;
		}
	printf("the in-memory card is full\n");
	exit(1);
}

static void removeEntry(int i)
{
	free(card[i].data);
	card[i] = (CardEntry){ 0 };
}

static void cardReset(void)
{
	for (int i = 0; i < CARD_ENTRIES; i++)
		removeEntry(i);
	snprintf(cardCwd, sizeof cardCwd, "/");
	cardOpenFile = -1;
	cardFailOpen = cardFull = cardFailClose = cardFailRead = NULL;	/* LICHOMAT v0.7 */
	cardFailOpenResult = FR_DISK_ERR;
	cardFailWrite = cardShortWrite = cardFailReadNth = 0;
}

/** a file with the given bytes (path absolute) */
static void cardPut(const char *path, const void *data, UINT len)
{
	int i = findAbsolute(path);
	if (i < 0)
		i = addEntry(path, 0);
	free(card[i].data);
	card[i].data = malloc(len ? len : 1);
	if (len)
		memcpy(card[i].data, data, len);
	card[i].len = len;
}

static int cardHas(const char *path) { return findAbsolute(path) >= 0; }

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode)
{
	if (cardFailOpen) {		/* LICHOMAT v0.7 */
		char abs[CARD_PATH];
		absolutePath(abs, path);
		if (strstr(abs, cardFailOpen))
			return cardFailOpenResult;
	}
	int i = find(path);
	if (mode & (FA_CREATE_ALWAYS | FA_CREATE_NEW | FA_OPEN_ALWAYS)) {
		if (i < 0)
			i = addEntry(path, 0);
		if (mode & FA_CREATE_ALWAYS) {
			free(card[i].data);
			card[i].data = NULL;
			card[i].len = 0;
		}
	}
	if (i < 0 || card[i].isDir)
		return FR_NO_FILE;
	cardOpenFile = i;
	fp->fptr = 0;
	return FR_OK;
}

FRESULT f_close(FIL *fp)
{
	(void)fp;
	if (cardFailClose && cardOpenFile >= 0 && strstr(card[cardOpenFile].path, cardFailClose))
		return FR_DISK_ERR;		/* LICHOMAT v0.7: still open */
	cardOpenFile = -1;
	return FR_OK;
}

FRESULT f_read(FIL *fp, void *buff, UINT btr, UINT *br)
{
	*br = 0;
	if (cardFailReadNth > 0 && --cardFailReadNth == 0)	/* LICHOMAT v0.7 */
		return FR_DISK_ERR;
	if (cardOpenFile < 0)
		return FR_INVALID_OBJECT;
	const CardEntry *e = &card[cardOpenFile];
	if (cardFailRead && strstr(e->path, cardFailRead))
		return FR_DISK_ERR;		/* LICHOMAT v0.7 */
	UINT n = fp->fptr < e->len ? e->len - (UINT)fp->fptr : 0;
	if (n > btr)
		n = btr;
	if (n)
		memcpy(buff, e->data + fp->fptr, n);
	fp->fptr += n;
	*br = n;
	return FR_OK;
}

FRESULT f_write(FIL *fp, const void *buff, UINT btw, UINT *bw)
{
	*bw = 0;
	if (cardFailWrite > 0 && --cardFailWrite == 0)	/* LICHOMAT v0.7 */
		return FR_DISK_ERR;
	if (cardOpenFile < 0)
		return FR_INVALID_OBJECT;
	if (cardFull && strstr(card[cardOpenFile].path, cardFull))
		return FR_OK;			/* LICHOMAT v0.7: a full card, nothing written */
	if (cardShortWrite > 0 && --cardShortWrite == 0)
		return FR_OK;
	CardEntry *e = &card[cardOpenFile];
	UINT end = (UINT)fp->fptr + btw;
	if (end > e->len) {
		e->data = realloc(e->data, end);
		memset(e->data + e->len, 0, end - e->len);
		e->len = end;
	}
	if (btw)
		memcpy(e->data + fp->fptr, buff, btw);
	fp->fptr = end;
	*bw = btw;
	return FR_OK;
}

FRESULT f_lseek(FIL *fp, FSIZE_t ofs)
{
	fp->fptr = ofs;
	return FR_OK;
}

FRESULT f_stat(const TCHAR *path, FILINFO *fno)
{
	int i = find(path);
	if (i < 0)
		return FR_NO_FILE;
	memset(fno, 0, sizeof *fno);
	fno->fattrib = card[i].isDir ? AM_DIR : 0;
	fno->fsize = card[i].len;
	snprintf(fno->fname, sizeof fno->fname, "%s", strrchr(card[i].path, '/') + 1);
	return FR_OK;
}

FRESULT f_mkdir(const TCHAR *path)
{
	if (find(path) >= 0)
		return FR_EXIST;
	addEntry(path, 1);
	return FR_OK;
}

FRESULT f_chdir(const TCHAR *path)
{
	char abs[CARD_PATH];
	absolutePath(abs, path);
	if (strcmp(abs, "/") != 0) {
		int i = findAbsolute(abs);
		if (i < 0 || !card[i].isDir)
			return FR_NO_PATH;
	}
	snprintf(cardCwd, sizeof cardCwd, "%s", abs);
	return FR_OK;
}

FRESULT f_unlink(const TCHAR *path)
{
	int i = find(path);
	if (i < 0)
		return FR_NO_FILE;
	if (card[i].isDir)
		for (int k = 0; k < CARD_ENTRIES; k++)
			if (card[k].used && nameIn(k, card[i].path))
				return FR_DENIED;
	removeEntry(i);
	return FR_OK;
}

/* A folder being read: dir.clust is the index of its card entry (CARD_ENTRIES
 * for the root), dir.dptr the next entry to look at. */
static const char *dirPath(const DIR *dp)
{
	return dp->clust == CARD_ENTRIES ? "/" : card[dp->clust].path;
}

FRESULT f_opendir(DIR *dp, const TCHAR *path)
{
	char abs[CARD_PATH];
	absolutePath(abs, path);
	memset(dp, 0, sizeof *dp);
	if (strcmp(abs, "/") == 0) {
		dp->clust = CARD_ENTRIES;
		return FR_OK;
	}
	int i = findAbsolute(abs);
	if (i < 0 || !card[i].isDir)
		return FR_NO_PATH;
	dp->clust = (DWORD)i;
	return FR_OK;
}

FRESULT f_closedir(DIR *dp)
{
	(void)dp;
	return FR_OK;
}

FRESULT f_readdir(DIR *dp, FILINFO *fno)
{
	memset(fno, 0, sizeof *fno);
	for (; dp->dptr < CARD_ENTRIES; dp->dptr++) {
		const int i = (int)dp->dptr;
		const char *name = card[i].used ? nameIn(i, dirPath(dp)) : NULL;
		if (name) {
			snprintf(fno->fname, sizeof fno->fname, "%s", name);
			fno->fattrib = card[i].isDir ? AM_DIR : 0;
			fno->fsize = card[i].len;
			dp->dptr++;
			return FR_OK;
		}
	}
	return FR_OK;	/* fname[0] == 0: the end of the folder */
}

FRESULT f_findfirst(DIR *dp, FILINFO *fno, const TCHAR *path, const TCHAR *pattern)
{
	FRESULT res = f_opendir(dp, path[0] ? path : cardCwd);
	if (res != FR_OK)
		return res;
	do
		res = f_readdir(dp, fno);
	while (res == FR_OK && fno->fname[0] && !matches(pattern, fno->fname));
	return res;
}

//------------------------------------------------------------------------------
// The state of each test
//------------------------------------------------------------------------------
/** the firmware state, with guard bytes past the arrays; the card is kept */
static void resetMemory(void)
{
	memset(folderMemory, GUARD_BYTE, sizeof folderMemory);
	memset(namesMemory, GUARD_BYTE, sizeof namesMemory);
	memset(kitsMemory, GUARD_BYTE, sizeof kitsMemory);
	preset_folderBuf = (char (*)[FOLDER_SIZE])folderMemory;
	preset_namesTable = (char (*)[NUM_KIT_SLOTS][NUM_SAVEFILE_NAMES][8])namesMemory;
	preset_mainTable = (uint8_t (*)[NUM_KIT_SLOTS][END_OF_SOUND_PARAMETERS])kitsMemory;
	memset(currentFolder, 0, sizeof currentFolder);
	memset(savefileNames, 0, sizeof savefileNames);
	for (int k = 0; k < NUM_KIT_SLOTS; k++)
		memset(mainParameters[k], k, KIT_SIZE);
	morphParameters = mainParameters[0];
	memset(activeParameters, 0, sizeof activeParameters);
	memset(menu_selectedPresetNr, 0, sizeof menu_selectedPresetNr);
	memset(menu_loadedPresetNr, 0, sizeof menu_loadedPresetNr);
	memset(&seq_patternSet, 0, sizeof seq_patternSet);
	memset(seq_userTemplates, 0, sizeof seq_userTemplates);	/* LICHOMAT v0.7 */
	seq_activePattern = seq_pendingPattern = 0;
	menu_playedPattern = menu_shownPattern = 0;
	lcd_process_display_interrupt = 1;
}

/** an empty card with the /tmp folder, and resetMemory() */
static void reset(void)
{
	cardReset();
	addEntry("/tmp", 1);
	resetMemory();
}

//------------------------------------------------------------------------------
// The tests
//------------------------------------------------------------------------------
TEST(presets_project_resave_stays_in_currentFolder)
{
	/* Save a project into a folder that exists: the folder is emptied first,
	 * through a path of "/proj00/" and each 8.3 name of the folder. */
	reset();
	snprintf(savefileNames[0][KIT_NAMES], 8, "INITK");
	snprintf(savefileNames[0][PROJECT_NAMES], 8, "MYPROJ");
	addEntry("/proj00", 1);
	cardPut("/proj00/00-INITK.SND", "old", 3);
	cardPut("/proj00/12-ABCDE.PAT", "old", 3);
	cardPut("/proj00/OLD.TXT", "old", 3);

	ASSERT_EQ(preset_saveProject(0), FR_OK);
	ASSERT_EQ(folderGuardChanged(), 0);
	ASSERT_EQ(namesGuardChanged(), 0);
	ASSERT_EQ(kitsGuardChanged(), 0);
	ASSERT_TRUE(strcmp(currentFolder, "/proj00") == 0);
	ASSERT_TRUE(strcmp(savefileNames[0][KIT_NAMES], "INITK") == 0);
	/* the folder was emptied and saved again */
	ASSERT_FALSE(cardHas("/proj00/OLD.TXT"));
	ASSERT_FALSE(cardHas("/proj00/12-ABCDE.PAT"));
	ASSERT_TRUE(cardHas("/proj00/00-INITK.snd"));
	ASSERT_TRUE(cardHas("/proj00/prj.nfo"));
	ASSERT_TRUE(cardHas("/proj00/63-.sng"));
	ASSERT_EQ(lcd_process_display_interrupt, 1);
}

TEST(presets_project_resave_empties_a_subfolder)
{
	reset();
	addEntry("/proj01", 1);
	addEntry("/proj01/SUBDIR01.ABC", 1);
	cardPut("/proj01/SUBDIR01.ABC/FILENAME.EXT", "old", 3);
	ASSERT_EQ(preset_saveProject(1), FR_OK);
	ASSERT_EQ(folderGuardChanged(), 0);
	ASSERT_FALSE(cardHas("/proj01/SUBDIR01.ABC/FILENAME.EXT"));
	ASSERT_FALSE(cardHas("/proj01/SUBDIR01.ABC"));
	ASSERT_TRUE(cardHas("/proj01/prj.nfo"));
}

TEST(presets_project_resave_stops_at_a_path_too_long)
{
	/* "/proj02" and five levels of 12-character names: 72 characters, which
	 * the path buffer of the re-save does not hold */
	reset();
	addEntry("/proj02", 1);
	addEntry("/proj02/AAAAAAAA.AAA", 1);
	addEntry("/proj02/AAAAAAAA.AAA/BBBBBBBB.BBB", 1);
	addEntry("/proj02/AAAAAAAA.AAA/BBBBBBBB.BBB/CCCCCCCC.CCC", 1);
	addEntry("/proj02/AAAAAAAA.AAA/BBBBBBBB.BBB/CCCCCCCC.CCC/DDDDDDDD.DDD", 1);
	cardPut("/proj02/AAAAAAAA.AAA/BBBBBBBB.BBB/CCCCCCCC.CCC/DDDDDDDD.DDD/EEEEEEEE.EEE", "old", 3);
	ASSERT_EQ(preset_saveProject(2), FR_INVALID_NAME);
	ASSERT_EQ(folderGuardChanged(), 0);
	ASSERT_TRUE(cardHas("/proj02/AAAAAAAA.AAA/BBBBBBBB.BBB/CCCCCCCC.CCC/DDDDDDDD.DDD/EEEEEEEE.EEE"));
	ASSERT_EQ(lcd_process_display_interrupt, 1);
}

TEST(presets_project_first_save_makes_the_folder)
{
	reset();
	ASSERT_EQ(preset_saveProject(5), FR_OK);
	ASSERT_EQ(folderGuardChanged(), 0);
	ASSERT_TRUE(cardHas("/proj05/prj.nfo"));
	ASSERT_TRUE(cardHas("/proj05/00-.snd"));
}

/* in presetManager.c, not in PresetManager.h */
FRESULT preset_saveTmpKit(void);
FRESULT preset_saveTmpPat(void);

/** bytes of activeParameters (the sound parameters) that differ from value */
static int activeDiffers(uint8_t value)
{
	int n = 0;
	for (int i = 0; i < KIT_SIZE; i++)
		if (activeParameters[i] != value)
			n++;
	return n;
}

TEST(presets_kit_ram_load_stays_in_the_64_kits)
{
	for (int slot = NUM_KIT_SLOTS; slot < 256; slot++) {
		reset();
		memset(activeParameters, 0x3C, KIT_SIZE);
		preset_loadDrumsetRam((uint8_t)slot, 0, 0);
		preset_loadDrumsetRam((uint8_t)slot, 0, 1);
		ASSERT_EQ(activeDiffers(0x3C), 0);
		preset_loadDrumsetRam((uint8_t)slot, 1, 0);
		ASSERT_TRUE(morphParameters == mainParameters[0]);
	}
	/* a kit in range is loaded as before (sendDrumsetParameters() puts the
	 * six LFO voice numbers of the kit, 17, back to 1). LICHOMAT v0.4: the
	 * live DJ filter and freeze keep their values, 0 here (plan D33) */
	reset();
	preset_loadDrumsetRam(17, 0, 0);
	ASSERT_EQ(activeDiffers(17), 6 + 2);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 0);
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 0);
	ASSERT_EQ(activeParameters[PAR_VOICE_LFO1], 1);
	preset_loadDrumsetRam(63, 1, 0);
	ASSERT_TRUE(morphParameters == mainParameters[63]);
}

TEST(presets_kit_ram_save_stays_in_the_64_kits)
{
	for (int slot = NUM_KIT_SLOTS; slot < 256; slot++) {
		reset();
		memset(activeParameters, 0x3C, KIT_SIZE);
		preset_saveDrumsetRam((uint8_t)slot, 0);
		preset_saveDrumsetRam((uint8_t)slot, 1);
		ASSERT_EQ(kitsGuardChanged(), 0);
	}
	reset();
	memset(activeParameters, 0x3C, KIT_SIZE);
	preset_saveDrumsetRam(9, 0);
	ASSERT_TRUE(memcmp(mainParameters[9], activeParameters, KIT_SIZE) == 0);
	ASSERT_EQ(mainParameters[8][0], 8);
	ASSERT_EQ(mainParameters[10][0], 10);
}

/** tmp.snd as preset_saveTmpKit() writes it: the kit slot, then the kit */
static void putTmpKit(uint8_t slot)
{
	uint8_t file[1 + KIT_SIZE];
	file[0] = slot;
	memset(file + 1, 0x22, KIT_SIZE);
	cardPut("/tmp/tmp.snd", file, sizeof file);
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
}

TEST(presets_tmp_kit_slot_is_checked)
{
	for (int slot = NUM_KIT_SLOTS; slot < 256; slot++) {
		reset();
		putTmpKit((uint8_t)slot);
		ASSERT_EQ(preset_LoadTmpKit(), FR_OK);
		ASSERT_EQ(menu_selectedPresetNr[SAVE_TYPE_KIT], 0);
		ASSERT_EQ(activeParameters[0], 0x22);	/* the kit itself is loaded */
	}
	reset();
	putTmpKit(63);
	ASSERT_EQ(preset_LoadTmpKit(), FR_OK);
	ASSERT_EQ(menu_selectedPresetNr[SAVE_TYPE_KIT], 63);
	/* the autosave writes the slot back as it is */
	ASSERT_EQ(preset_saveTmpKit(), FR_OK);
	ASSERT_EQ(card[find("/tmp/tmp.snd")].data[0], 63);
}

TEST(presets_pattern_file_kit_slot_is_checked)
{
	const uint8_t slots[] = { 0, 42, 63, 64, 128, 255 };
	for (unsigned k = 0; k < sizeof slots; k++) {
		reset();
		ASSERT_EQ(f_mkdir("/proj00"), FR_OK);
		ASSERT_EQ(f_chdir("/proj00"), FR_OK);
		seq_patternSet.kitNr[5] = slots[k];
		ASSERT_EQ(preset_savePatternSD(5), FR_OK);
		seq_patternSet.kitNr[5] = 7;
		ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
		ASSERT_EQ(seq_patternSet.kitNr[5], slots[k] < NUM_KIT_SLOTS ? slots[k] : 0);
	}
}

TEST(presets_tmp_pattern_kit_slot_is_checked)
{
	const uint8_t slots[] = { 0, 42, 63, 64, 128, 255 };
	for (unsigned k = 0; k < sizeof slots; k++) {
		reset();
		ASSERT_EQ(f_chdir("/tmp"), FR_OK);
		menu_playedPattern = 3;
		seq_patternSet.kitNr[3] = slots[k];
		ASSERT_EQ(preset_saveTmpPat(), FR_OK);
		seq_patternSet.kitNr[3] = 7;
		ASSERT_EQ(preset_LoadTmpPat(), FR_OK);
		ASSERT_EQ(seq_patternSet.kitNr[3], slots[k] < NUM_KIT_SLOTS ? slots[k] : 0);
	}
}

TEST(presets_project_load_autoloads_a_kit_in_range)
{
	/* a project whose first pattern names kit 255, loaded with the kit
	 * autoload on: the boot path of a corrupt or foreign card */
	reset();
	activeParameters[PAR_PATTERN_MODE] = 1;
	seq_patternSet.kitNr[0] = 255;
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	resetMemory();
	memset(activeParameters, 0x3C, KIT_SIZE);
	ASSERT_EQ(preset_loadProject(0, 0), FR_OK);
	ASSERT_EQ(activeParameters[PAR_PATTERN_MODE], 1);
	ASSERT_EQ(seq_patternSet.kitNr[0], 0);
	ASSERT_EQ(menu_selectedPresetNr[SAVE_TYPE_KIT], 0);
	ASSERT_EQ(menu_loadedPresetNr[CURRENT_KIT], 0);
	ASSERT_EQ(kitsGuardChanged(), 0);
	ASSERT_EQ(namesGuardChanged(), 0);
}

TEST(presets_last_project_number_is_checked)
{
	for (int nr = 0; nr < 256; nr++) {
		reset();
		const uint8_t file = (uint8_t)nr;
		cardPut("/proj.idx", &file, 1);
		uint8_t projNr = 0xEE;
		ASSERT_EQ(preset_loadLastUsedProjectNrFromSD(&projNr), FR_OK);
		ASSERT_EQ(projNr, nr < NUM_KIT_SLOTS ? nr : 0);
	}
	/* no file: project 0, as before */
	reset();
	uint8_t projNr = 0xEE;
	ASSERT_EQ(preset_loadLastUsedProjectNrFromSD(&projNr), FR_NO_FILE);
	ASSERT_EQ(projNr, 0);
}

TEST(presets_project_save_past_the_64_slots_is_refused)
{
	const uint8_t slots[] = { 64, 99, 100, 255 };
	for (unsigned k = 0; k < sizeof slots; k++) {
		char folder[16];
		snprintf(folder, sizeof folder, "/proj%02d", slots[k]);
		reset();
		memset(activeParameters, 0x3C, KIT_SIZE);
		ASSERT_EQ(preset_saveProject(slots[k]), FR_INVALID_PARAMETER);
		ASSERT_FALSE(cardHas(folder));
		ASSERT_EQ(namesGuardChanged(), 0);
		ASSERT_EQ(kitsGuardChanged(), 0);
		ASSERT_EQ(mainParameters[0][0], 0);	/* the edit buffer was not stored */
		ASSERT_EQ(lcd_process_display_interrupt, 1);
	}
}

TEST(presets_project_load_past_the_64_slots_is_refused)
{
	const uint8_t slots[] = { 64, 99, 100, 255 };
	for (unsigned k = 0; k < sizeof slots; k++) {
		char folder[16], nfo[32];
		snprintf(folder, sizeof folder, "/proj%02d", slots[k]);
		snprintf(nfo, sizeof nfo, "%s/prj.nfo", folder);
		reset();
		addEntry(folder, 1);
		cardPut(nfo, "STRAY   ", 8);
		ASSERT_EQ(preset_loadProject(slots[k], 0), FR_INVALID_PARAMETER);
		ASSERT_EQ(namesGuardChanged(), 0);
		ASSERT_EQ(lcd_process_display_interrupt, 1);
		/* and no folder is made for a slot that has none */
		const uint8_t other = (uint8_t)(slots[k] ^ 1);
		snprintf(folder, sizeof folder, "/proj%02d", other);
		ASSERT_EQ(preset_loadProject(other, 0), FR_INVALID_PARAMETER);
		ASSERT_FALSE(cardHas(folder));
	}
	/* a project in range loads as before */
	reset();
	snprintf(savefileNames[63][PROJECT_NAMES], 8, "LAST");
	ASSERT_EQ(preset_saveProject(63), FR_OK);
	resetMemory();
	ASSERT_EQ(preset_loadProject(63, 0), FR_OK);
	ASSERT_TRUE(memcmp(savefileNames[63][PROJECT_NAMES], "LAST", 5) == 0);
	ASSERT_EQ(namesGuardChanged(), 0);
}

/* in frontPanelParser.c and presetManager.c, not in their headers */
void frontPanel_ccHandler(void);
extern uint8_t preset_kitDirty;

/** CC 0 (Bank Select MSB) as the front panel parser hands it on: parameter 255 */
static void bankSelect(uint8_t value)
{
	frontParser_midiMsg.status = MIDI_CC;
	frontParser_midiMsg.data1 = 0;
	frontParser_midiMsg.data2 = value;
	frontPanel_ccHandler();
}

TEST(presets_bank_select_past_the_64_kits_is_ignored)
{
	for (int v = NUM_KIT_SLOTS; v < 256; v++) {
		reset();
		preset_kitDirty = 0;
		menu_selectedPresetNr[SAVE_TYPE_KIT] = 5;
		menu_loadedPresetNr[CURRENT_KIT] = 5;
		memset(activeParameters, 0x3C, KIT_SIZE);
		bankSelect((uint8_t)v);
		ASSERT_EQ(menu_selectedPresetNr[SAVE_TYPE_KIT], 5);
		ASSERT_EQ(menu_loadedPresetNr[CURRENT_KIT], 5);
		ASSERT_EQ(activeDiffers(0x3C), 0);
		ASSERT_EQ(preset_kitDirty, 0);	/* no autosave of tmp.snd */
	}
}

TEST(presets_bank_select_loads_a_kit)
{
	for (int v = 0; v < NUM_KIT_SLOTS; v++) {
		reset();
		preset_kitDirty = 0;
		bankSelect((uint8_t)v);
		ASSERT_EQ(menu_selectedPresetNr[SAVE_TYPE_KIT], v);
		ASSERT_EQ(menu_loadedPresetNr[CURRENT_KIT], v);	/* LICHOMAT v0.15: by it the bed sees that the kit changed */
		ASSERT_EQ(activeParameters[0], v);
		ASSERT_EQ(preset_kitDirty, 1);
	}
}

/** a control change as the front panel parser hands it on */
static void controlChange(uint8_t number, uint8_t value)
{
	frontParser_midiMsg.status = MIDI_CC;
	frontParser_midiMsg.data1 = number;
	frontParser_midiMsg.data2 = value;
	frontPanel_ccHandler();
}

/** an NRPN as a controller sends it: CC 99, CC 98, CC 6 */
static void nrpn(uint16_t number, uint8_t value)
{
	controlChange(NRPN_COARSE, (uint8_t)(number >> 7));
	controlChange(NRPN_FINE, (uint8_t)(number & 0x7f));
	controlChange(NRPN_DATA_ENTRY_COARSE, value);
}

TEST(presets_nrpn_119_to_122_turn_the_play_knobs)
{
	/* LICHOMAT v0.14: voi, col, snd, dub. fw 1.7 wrote the menu's copies of the roll rate, the morph, the active step
	 * (0-127: past the 64 steps, E4.8) and its volume, and nothing followed them */
	static const uint16_t knob[4] = { PAR_FX_VOID, PAR_BED_COLOUR, PAR_BED_SOUND, PAR_FX_DUB };
	for (int k = 0; k < 4; k++)
		for (int v = 0; v < 128; v += 7) {
			reset();
			for (int p = 0; p < NUM_PARAMS; p++)
				activeParameters[p] = (uint8_t)(p & 0x3f);
			nrpn((uint16_t)(119 + k), (uint8_t)v);
			for (int p = 0; p < NUM_PARAMS; p++)
				if (p < 95 || p > 100)		/* the NRPN's own CCs, as their parameters */
					ASSERT_EQ(activeParameters[p], p == knob[k] ? v : p == NRPN_DATA_ENTRY_COARSE - 1 ? v : (p & 0x3f));
		}
}

TEST(presets_nrpn_to_the_kit_block_is_ignored)
{
	/* LICHOMAT v0.4: NRPN 174-180 would be the kit block's parameters 302-308 (plan D34),
	 * which only the menu sets, checked, through atmo_setParam(); an NRPN to them changes
	 * nothing, as before v0.4 (180 = 6 showed sync 4t with the delay free) */
	static const uint8_t values[] = { 0, 6, 9, 10, 64, 127 };
	uint8_t before[NUM_PARAMS];
	for (uint16_t p = END_OF_GLOBALS; p < NUM_PARAMS; p++) {
		for (unsigned k = 0; k < sizeof values; k++) {
			reset();
			memset(activeParameters, 0x3C, sizeof activeParameters);
			memcpy(before, activeParameters, sizeof before);
			nrpn((uint16_t)(p - 128), values[k]);
			/* the three CCs set their own parameters, as in fw 1.7 */
			before[NRPN_COARSE - 1] = (uint8_t)((p - 128) >> 7);
			before[NRPN_FINE - 1] = (uint8_t)((p - 128) & 0x7f);
			before[NRPN_DATA_ENTRY_COARSE - 1] = values[k];
			ASSERT_EQ(memcmp(activeParameters, before, sizeof before), 0);
		}
	}
	/* the last global, NRPN 173, is set as before */
	reset();
	nrpn(END_OF_GLOBALS - 1 - 128, 1);
	ASSERT_EQ(activeParameters[END_OF_GLOBALS - 1], 1);
}

//------------------------------------------------------------------------------
// The morph flag (stage 1b F10): preset_morphBusy() is 1 while
// preset_morph_tick() still has sound parameters to send
//------------------------------------------------------------------------------
/** preset_morph_tick() until no morph runs, at most limit times; the ticks made */
static int morphUntilIdle(int limit)
{
	int ticks = 0;
	while (preset_morphBusy() && ticks < limit) {
		preset_morph_tick();
		ticks++;
	}
	return ticks;
}

TEST(presets_morph_busy_while_a_morph_runs)
{
	reset();
	morphUntilIdle(END_OF_SOUND_PARAMETERS);	/* a morph that an earlier test started */
	ASSERT_EQ(preset_morphBusy(), 0);
	preset_morph(64);
	ASSERT_EQ(preset_morphBusy(), 1);
	ASSERT_EQ(morphUntilIdle(1000), END_OF_SOUND_PARAMETERS);	/* one tick per sound parameter */
	ASSERT_EQ(preset_morphBusy(), 0);
}

extern uint8_t *morphParameters;
static uint8_t ccSent[NUM_PARAMS];	/* the times each parameter went out as a CC, and its last value */
static uint8_t ccValue[NUM_PARAMS];

/** LICHOMAT v0.14: bytes 5, 97 and 98 of a kit are the value of an NRPN and its number. As on fw 1.7 a kit that loads writes
 * the value to the number that the kit before it has left, whether that one came at once or as a morph does; but none of the
 * three goes out as MIDI's own: a kit's 0 went to what MIDI had set last, a PLAY knob above all */
TEST(presets_a_kit_has_an_nrpn_of_its_own)
{
	enum { VALUE = 5, FINE = 97, COARSE = 98, TO = 74 };	/* to 128 + 74, the click of voice 6 */
	for (int p = 0; p < END_OF_SOUND_PARAMETERS; p++)	/* the value after what it is for, as the kick's drive in the list, and */
		parameterOrder[p] = (uint8_t)((p + 128) % END_OF_SOUND_PARAMETERS);	/* before the number */
	for (int asMorph = 0; asMorph < 2; asMorph++) {
		reset();
		morphUntilIdle(1000);
		for (int kit = 0; kit < 3; kit++) {
			const uint8_t before = kit ? TO : 0;
			activeParameters[VALUE] = morphParameters[VALUE] = (uint8_t)(33 + kit);
			activeParameters[FINE] = morphParameters[FINE] = TO;
			activeParameters[COARSE] = morphParameters[COARSE] = 0;
			activeParameters[128] = morphParameters[128] = 68;
			activeParameters[128 + TO] = morphParameters[128 + TO] = 90;
			memset(ccSent, 0, sizeof ccSent);
			/* the first of a project comes as a morph does */
			const int morph = asMorph && !kit;
			if (morph) {
				preset_morph(0);
				morphUntilIdle(1000);
			} else
				preset_sendDrumsetParametersImmediate();
			for (int p = 0; p < END_OF_SOUND_PARAMETERS; p++) {
				const int own = (p == VALUE) || (p == FINE) || (p == COARSE);
				ASSERT_EQ(ccSent[p], own ? 0 : (!morph && (p == 128 + before)) ? 2 : 1);
				ASSERT_EQ(ccValue[p], own ? ccValue[p] : (!morph && (p == 128 + before)) ? 33 + kit : activeParameters[p]);
			}
			if (asMorph && (kit == 1))
				ASSERT_EQ(ccValue[128], 68);	/* the first has left its number */
		}
		/* a number of a PLAY knob is none, as on fw 1.7 */
		for (int nr = 119; nr <= 127; nr++) {
			activeParameters[FINE] = (uint8_t)nr;
			preset_sendDrumsetParametersImmediate();
			memset(ccSent, 0, sizeof ccSent);
			preset_sendDrumsetParametersImmediate();
			for (int p = 0; p < NUM_PARAMS; p++)
				ASSERT_TRUE(ccSent[p] <= (p < END_OF_SOUND_PARAMETERS));
		}
		activeParameters[FINE] = activeParameters[COARSE] = 0;
		preset_sendDrumsetParametersImmediate();
	}
}

/** LICHOMAT v0.14: 8 and 16 bars stand behind 1/32 in the list of an LFO's sync. On the way from such a kit to another
 * there is no way through the list, which was a rate of a 1/32 on the bed: the nearer kit's counts */
TEST(presets_morph_and_the_slow_syncs)
{
	reset();
	morphParameters = mainParameters[0];
	static const uint8_t pair[][2] = { { 13, 0 }, { 0, 13 }, { 12, 13 }, { 12, 4 }, { 11, 12 } };
	for (int lfo = PAR_SYNC_LFO1; lfo <= PAR_SYNC_LFO6; lfo++)
		for (unsigned k = 0; k < sizeof pair / sizeof pair[0]; k++) {
			activeParameters[lfo] = pair[k][0];
			morphParameters[lfo] = pair[k][1];
			for (int m = 0; m < 256; m++)
				ASSERT_EQ(preset_getMorphValue((uint16_t)lfo, (uint8_t)m), pair[k][m >= 128]);
			activeParameters[PAR_MORPH] = 60;
			preset_morph(60);
			morphUntilIdle(1000);
			ASSERT_EQ(ccValue[lfo], pair[k][0]);
		}
	/* the others go through theirs as before */
	activeParameters[PAR_SYNC_LFO1] = 0;
	morphParameters[PAR_SYNC_LFO1] = 10;
	ASSERT_EQ(preset_getMorphValue(PAR_SYNC_LFO1, 128), 5);
	activeParameters[PAR_FILTER_FREQ_1] = 100;
	morphParameters[PAR_FILTER_FREQ_1] = 20;
	ASSERT_EQ(preset_getMorphValue(PAR_FILTER_FREQ_1, 128), 60);
	activeParameters[PAR_MORPH] = 0;
}

//------------------------------------------------------------------------------
// LICHOMAT v0.2 (plan V1): the extension block after the PatV03 data
//------------------------------------------------------------------------------
#define PAT_V03_SIZE 3663	/* name 8, tag 6, 7 x (448 + 64), 56, shuffle, 7 lengths, kit */
#define PAT_EXT_SIZE 34		/* "LCHM", version 1, 7 tracks, 7 x 4 */

static const TrackGroove noGroove[NUM_TRACKS];	/* the defaults */

/** pattern p with data in every field of the PatV03 part, and settings on every track */
static void fillPattern(uint8_t p, uint8_t salt)
{
	uint8_t *steps = (uint8_t *)seq_patternSet.seq_subStepPattern[p];
	for (size_t i = 0; i < sizeof seq_patternSet.seq_subStepPattern[p]; i++)
		steps[i] = (uint8_t)(i * 7 + salt);
	uint8_t *timing = (uint8_t *)seq_patternSet.seq_stepTiming[p];
	for (size_t i = 0; i < sizeof seq_patternSet.seq_stepTiming[p]; i++)
		timing[i] = (uint8_t)(i * 3 + salt);
	for (int b = 0; b < NUM_BARS; b++)
		for (int t = 0; t < NUM_TRACKS; t++)
			seq_patternSet.seq_mainSteps[b][p][t] = (uint16_t)(0x1234 * (b + 1) + t + salt);
	seq_patternSet.shuffle[p] = (uint8_t)(77 + salt);
	seq_patternSet.kitNr[p] = 9;
	for (int t = 0; t < NUM_TRACKS; t++)
	{
		seq_patternSet.length[p][t] = (uint8_t)(3 + 9 * t);
		seq_patternSet.groove[p][t] = (TrackGroove){ .tempo = (int8_t)(t - 5), .humTime = (uint8_t)t,
			.humVol = (uint8_t)(3 * t + salt % 2), .delay = (int8_t)(4 * t - 15) };
	}
}

typedef struct {
	Step steps[NUM_TRACKS][NUM_STEPS];
	StepTiming timing[NUM_TRACKS][NUM_STEPS];
	uint16_t mainSteps[NUM_BARS][NUM_TRACKS];
	uint8_t length[NUM_TRACKS], shuffle, kit;
	TrackGroove groove[NUM_TRACKS];
} Slot;

static void snap(uint8_t p, Slot *s)
{
	memcpy(s->steps, seq_patternSet.seq_subStepPattern[p], sizeof s->steps);
	memcpy(s->timing, seq_patternSet.seq_stepTiming[p], sizeof s->timing);
	for (int b = 0; b < NUM_BARS; b++)
		memcpy(s->mainSteps[b], seq_patternSet.seq_mainSteps[b][p], sizeof s->mainSteps[b]);
	memcpy(s->length, seq_patternSet.length[p], sizeof s->length);
	s->shuffle = seq_patternSet.shuffle[p];
	s->kit = seq_patternSet.kitNr[p];
	memcpy(s->groove, seq_patternSet.groove[p], sizeof s->groove);
}

/** the card entry of the one file whose path starts with prefix (8.3 names: any case) */
static CardEntry *fileStarting(const char *prefix)
{
	CardEntry *found = NULL;
	const size_t n = strlen(prefix);
	for (int i = 0; i < CARD_ENTRIES; i++)
	{
		if (!card[i].used || card[i].isDir || strlen(card[i].path) < n)
			continue;
		size_t k = 0;
		while (k < n && lowerChar((unsigned char)card[i].path[k]) == lowerChar((unsigned char)prefix[k]))
			k++;
		if (k == n)
		{
			if (found)
				return NULL;
			found = &card[i];
		}
	}
	return found;
}

/** a fresh card with /proj00 as the current folder and pattern 5 saved from
 * fillPattern(5, salt); its file, or NULL (each test asserts it) */
static CardEntry *savedPattern5(uint8_t salt)
{
	reset();
	if (f_mkdir("/proj00") != FR_OK || f_chdir("/proj00") != FR_OK)
		return NULL;
	fillPattern(5, salt);
	if (preset_savePatternSD(5) != FR_OK)
		return NULL;
	return fileStarting("/proj00/05-");
}

TEST(presets_pattern_ext_block_follows_the_v03_part)
{
	CardEntry *e = savedPattern5(0);
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE);
	static const uint8_t head[6] = { 'L', 'C', 'H', 'M', 1, 7 };
	ASSERT_EQ(memcmp(e->data + PAT_V03_SIZE, head, sizeof head), 0);
	ASSERT_EQ(memcmp(e->data + PAT_V03_SIZE + 6, seq_patternSet.groove[5], 28), 0);
	/* the PatV03 part is the same whatever the settings are */
	static uint8_t first[PAT_V03_SIZE];
	memcpy(first, e->data, PAT_V03_SIZE);
	memset(seq_patternSet.groove[5], 0, sizeof seq_patternSet.groove[5]);
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(memcmp(e->data, first, PAT_V03_SIZE), 0);
	ASSERT_EQ(memcmp(e->data + PAT_V03_SIZE + 6, noGroove, sizeof noGroove), 0);
}

TEST(presets_pattern_ext_block_is_invisible_to_the_v03_reading)
{
	CardEntry *e = savedPattern5(1);
	ASSERT_TRUE(e != NULL);
	static uint8_t file[PAT_V03_SIZE + PAT_EXT_SIZE];
	memcpy(file, e->data, sizeof file);
	static Slot with, without, saved;
	snap(5, &saved);
	memset(&seq_patternSet, 0, sizeof seq_patternSet);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	snap(5, &with);
	/* the same file as fw 1.7 writes it, and stale settings in the slot */
	cardPut(e->path, file, PAT_V03_SIZE);
	memset(&seq_patternSet, 0x5A, sizeof seq_patternSet);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	snap(5, &without);
	/* everything fw 1.7 reads is the same; the settings are the file's or the defaults */
	ASSERT_EQ(memcmp(&with, &without, offsetof(Slot, groove)), 0);
	ASSERT_EQ(memcmp(&with, &saved, sizeof with), 0);
	ASSERT_EQ(memcmp(without.groove, noGroove, sizeof noGroove), 0);
}

TEST(presets_pattern_ext_block_unknown_or_out_of_range)
{
	CardEntry *e = savedPattern5(0);
	ASSERT_TRUE(e != NULL);
	static uint8_t file[PAT_V03_SIZE + PAT_EXT_SIZE], f[PAT_V03_SIZE + PAT_EXT_SIZE];
	memcpy(file, e->data, sizeof file);
	/* another version, another magic, another track count, a short block: the defaults */
	static const struct { int at; uint8_t value; UINT len; } bad[4] = {
		{ PAT_V03_SIZE + 4, 2, sizeof file }, { PAT_V03_SIZE, 'X', sizeof file },
		{ PAT_V03_SIZE + 5, 6, sizeof file }, { -1, 0, PAT_V03_SIZE + 20 },
	};
	for (unsigned k = 0; k < 4; k++)
	{
		memcpy(f, file, sizeof f);
		if (bad[k].at >= 0)
			f[bad[k].at] = bad[k].value;
		cardPut(e->path, f, bad[k].len);
		fillPattern(5, 0);		/* stale settings */
		ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
		ASSERT_EQ(memcmp(seq_patternSet.groove[5], noGroove, sizeof noGroove), 0);
	}
	/* a field out of range takes its default, the others stay */
	memcpy(f, file, sizeof f);
	uint8_t *g = f + PAT_V03_SIZE + 6;
	g[0] = 6;			/* track 0: tempo index 11 */
	g[4 + 1] = 9;			/* track 1: humanize time 9 ms */
	g[8 + 2] = 26;			/* track 2: humanize volume 26 % */
	g[12 + 3] = 31;			/* track 3: delay +31 ms */
	g[16 + 3] = (uint8_t)-16;	/* track 4: delay -16 ms */
	cardPut(e->path, f, sizeof f);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	TrackGroove want[NUM_TRACKS];
	fillPattern(6, 0);
	memcpy(want, seq_patternSet.groove[6], sizeof want);
	want[0].tempo = 0;
	want[1].humTime = 0;
	want[2].humVol = 0;
	want[3].delay = 0;
	want[4].delay = 0;
	ASSERT_EQ(memcmp(seq_patternSet.groove[5], want, sizeof want), 0);
}

TEST(presets_tmp_pattern_keeps_the_settings)
{
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	menu_playedPattern = 3;
	fillPattern(3, 1);
	TrackGroove saved[NUM_TRACKS];
	memcpy(saved, seq_patternSet.groove[3], sizeof saved);
	ASSERT_EQ(preset_saveTmpPat(), FR_OK);
	const int i = find("/tmp/tmp.pat");
	ASSERT_TRUE(i >= 0);
	ASSERT_EQ(card[i].len, 1 + PAT_V03_SIZE - 14 + PAT_EXT_SIZE);
	memset(seq_patternSet.groove[3], 0x11, sizeof saved);
	ASSERT_EQ(preset_LoadTmpPat(), FR_OK);
	ASSERT_EQ(memcmp(seq_patternSet.groove[3], saved, sizeof saved), 0);
	/* tmp.pat of fw 1.7, without the block: the defaults */
	static uint8_t old[1 + PAT_V03_SIZE - 14];
	memcpy(old, card[i].data, sizeof old);
	cardPut("/tmp/tmp.pat", old, sizeof old);
	memset(seq_patternSet.groove[3], 0x11, sizeof saved);
	ASSERT_EQ(preset_LoadTmpPat(), FR_OK);
	ASSERT_EQ(memcmp(seq_patternSet.groove[3], noGroove, sizeof noGroove), 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.3 (plan P7): the mute scenes after the project name in prj.nfo
//------------------------------------------------------------------------------
static const uint8_t nfo22[22] = { 'A', 'c', 'i', 'd', ' ', '3', '0', '3', 'L', 'C', 'H', 'M', 1, 8,
				   0x80, 0, 0x85, 0, 0, 0, 0, 0x05 };

static int clearScenesCalls;		/* seq_clearMuteScenes() */
static int sceneQuant = -1;		/* seq_setMuteSceneQuant() */

static void readNfo(const uint8_t *file, UINT len)
{
	char name[8];
	UINT br;
	cardReset();
	cardPut("/prj.nfo", file, len);
	memset(seq_muteScenes, 0x55, MUTE_SCENES);
	ASSERT_EQ(f_open((FIL*)&SDFile, "prj.nfo", FA_OPEN_EXISTING | FA_READ), FR_OK);
	ASSERT_EQ(f_read((FIL*)&SDFile, name, 8, &br), FR_OK);
	preset_readSceneBlock();
	f_close((FIL*)&SDFile);
}

TEST(presets_scene_block_follows_the_project_name)
{
	static const uint8_t scenes[8] = { 0x80, 0, 0x85, 0, 0, 0, 0, 0xFF };
	UINT bw;
	cardReset();
	memcpy(seq_muteScenes, scenes, MUTE_SCENES);
	ASSERT_EQ(f_open((FIL*)&SDFile, "prj.nfo", FA_CREATE_ALWAYS | FA_WRITE), FR_OK);
	ASSERT_EQ(f_write((FIL*)&SDFile, "Acid 303", 8, &bw), FR_OK);
	preset_writeSceneBlock();
	f_close((FIL*)&SDFile);
	const int i = findAbsolute("/prj.nfo");
	ASSERT_TRUE(i >= 0);
	ASSERT_EQ(card[i].len, 22u);
	ASSERT_EQ(memcmp(card[i].data, "Acid 303", 8), 0);
	ASSERT_EQ(memcmp(card[i].data + 8, "LCHM\x01\x08", 6), 0);
	ASSERT_EQ(memcmp(card[i].data + 14, scenes, 8), 0);
}

TEST(presets_scene_block_read_back_and_defaults)
{
	static const uint8_t want[8] = { 0x80, 0, 0x85, 0, 0, 0, 0, 0 };	/* 0x05: not stored */
	readNfo(nfo22, sizeof nfo22);
	ASSERT_EQ(memcmp(seq_muteScenes, want, MUTE_SCENES), 0);
	/* fw 1.7's 8-byte file, a short block, version 2, a count of 7: no scenes */
	static const UINT lens[4] = { 8, 17, 22, 22 };
	for (int k = 0; k < 4; k++)
	{
		uint8_t f[22];
		memcpy(f, nfo22, sizeof f);
		if (k == 2) f[12] = 2;
		if (k == 3) f[13] = 7;
		readNfo(f, lens[k]);
		for (int s = 0; s < MUTE_SCENES; s++)
			ASSERT_EQ(seq_muteScenes[s], 0);
	}
}

// the P5-P8 review: a project load clears the scenes through the sequencer, which drops a
// waiting recall; a new project also sets scn to bar in the sequencer, as its menu shows
TEST(presets_scene_block_read_clears_through_the_sequencer)
{
	const int before = clearScenesCalls;
	readNfo(nfo22, sizeof nfo22);
	ASSERT_EQ(clearScenesCalls, before + 1);
}

TEST(presets_new_project_scene_quant_is_bar)
{
	cardReset();
	sceneQuant = 1;
	ASSERT_EQ(preset_createProject(3), FR_OK);
	ASSERT_EQ(sceneQuant, 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.4 (plan A3, D33-D35): the kit extension block and its guard
//------------------------------------------------------------------------------
#define KIT_FW17_SIZE (8 + KIT_SIZE)		/* the name, then the 247 parameters */
#define KIT_BLOCK_COUNT (END_OF_KIT_BLOCK - END_OF_GLOBALS)
#define KIT_V04_SIZE (KIT_FW17_SIZE + 6 + KIT_BLOCK_COUNT)

extern uint8_t lchmKit[NUM_KIT_SLOTS][KIT_BLOCK_COUNT];	/* presetManager.c */

static const uint8_t kitBlockDefaults[KIT_BLOCK_COUNT] = { 100, 64, 10, 40, 0, 100, 0 };

/** a fresh card with /proj00 as the current folder */
static void kitCard(void)
{
	reset();
	ASSERT_EQ(f_mkdir("/proj00"), FR_OK);
	ASSERT_EQ(f_chdir("/proj00"), FR_OK);
}

/** /proj00/05-KIT.SND as fw 1.7 writes it (255 bytes: 0x11, and 36, 40, 45, 50 in the four
 * fw 1.7 PAR_UNUSED slots, 0 in the old reverb type), then the extra bytes */
static void putKit5(const uint8_t *extra, UINT extraLen)
{
	uint8_t file[KIT_FW17_SIZE + 32];
	memcpy(file, "KIT     ", 8);
	memset(file + 8, 0x11, KIT_SIZE);
	file[8 + PAR_DJ_FILTER] = 36;
	file[8 + PAR_DJ_RESO] = 40;
	file[8 + PAR_REV_LEVEL] = 45;
	file[8 + PAR_REV_FREEZE] = 50;
	file[8 + PAR_REV_DECAY] = 0;
	ASSERT_TRUE(extraLen <= 32);
	memcpy(file + KIT_FW17_SIZE, extra, extraLen);
	cardPut("/proj00/05-KIT.SND", file, KIT_FW17_SIZE + extraLen);
}

/** loads kit 5 from the card into its slot and then into the edit buffer; the slot and the
 * block start stale, and the live DJ filter and freeze are 20 and 1 */
static void loadKit5(void)
{
	memset(mainParameters[5], 0x5A, KIT_SIZE);
	memset(lchmKit[5], 0x5A, KIT_BLOCK_COUNT);
	ASSERT_EQ(preset_loadDrumsetSD(5, 0), FR_OK);
	activeParameters[PAR_DJ_FILTER] = 20;
	activeParameters[PAR_REV_FREEZE] = 1;
	preset_loadDrumsetRam(5, 0, 0);
}

/** kit 5 took the D35 defaults: the five slots and the block */
static void assertKit5Defaults(void)
{
	ASSERT_EQ(mainParameters[5][PAR_DJ_FILTER], 64);
	ASSERT_EQ(mainParameters[5][PAR_DJ_RESO], 0);
	ASSERT_EQ(mainParameters[5][PAR_REV_LEVEL], 0);
	ASSERT_EQ(mainParameters[5][PAR_REV_FREEZE], 0);
	ASSERT_EQ(mainParameters[5][PAR_REV_DECAY], 64);
	ASSERT_EQ(mainParameters[5][PAR_FX_P1], 0x11);	/* the rest is the file's */
	ASSERT_EQ(memcmp(lchmKit[5], kitBlockDefaults, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(activeParameters[PAR_DJ_RESO], 0);
	ASSERT_EQ(activeParameters[PAR_REV_LEVEL], 0);
	ASSERT_EQ(activeParameters[PAR_REV_DECAY], 64);
	ASSERT_EQ(memcmp(&activeParameters[END_OF_GLOBALS], kitBlockDefaults, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 20);	/* live */
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 1);
}

TEST(presets_kit_block_round_trip)
{
	kitCard();
	static const uint8_t block[KIT_BLOCK_COUNT] = { 11, 22, 33, 44, 3, 55, 7 };
	memcpy(&activeParameters[PAR_REV_SIZE], block, KIT_BLOCK_COUNT);
	activeParameters[PAR_DJ_RESO] = 90;
	activeParameters[PAR_REV_LEVEL] = 80;
	activeParameters[PAR_REV_DECAY] = 70;
	activeParameters[PAR_DJ_FILTER] = 20;
	activeParameters[PAR_REV_FREEZE] = 1;
	memcpy(savefileNames[5][KIT_NAMES], "KIT     ", 8);
	preset_saveDrumsetRam(5, 0);
	ASSERT_EQ(preset_saveDrumsetSD(5, 0), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, KIT_V04_SIZE);
	ASSERT_EQ(KIT_V04_SIZE, 268);
	static const uint8_t tail[13] = { 'L', 'C', 'H', 'M', 1, 7, 11, 22, 33, 44, 3, 55, 7 };
	ASSERT_EQ(memcmp(e->data + 255, tail, sizeof tail), 0);
	ASSERT_EQ(e->data[8 + 224], 64);	/* the DJ filter is saved flat */
	ASSERT_EQ(e->data[8 + 227], 0);		/* and freeze off */
	ASSERT_EQ(e->data[8 + PAR_DJ_RESO], 90);
	/* load it back over other values */
	memset(&activeParameters[PAR_REV_SIZE], 0, KIT_BLOCK_COUNT);
	activeParameters[PAR_DJ_RESO] = activeParameters[PAR_REV_LEVEL] = activeParameters[PAR_REV_DECAY] = 0;
	memset(mainParameters[5], 0x5A, KIT_SIZE);
	memset(lchmKit[5], 0x5A, KIT_BLOCK_COUNT);
	ASSERT_EQ(preset_loadDrumsetSD(5, 0), FR_OK);
	preset_loadDrumsetRam(5, 0, 0);
	ASSERT_EQ(memcmp(&activeParameters[PAR_REV_SIZE], block, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(activeParameters[PAR_DJ_RESO], 90);
	ASSERT_EQ(activeParameters[PAR_REV_LEVEL], 80);
	ASSERT_EQ(activeParameters[PAR_REV_DECAY], 70);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 20);	/* the live values stay */
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 1);
	ASSERT_EQ(kitsGuardChanged(), 0);
}

TEST(presets_kit_fw17_length_takes_defaults)
{
	kitCard();
	putKit5(NULL, 0);
	loadKit5();
	assertKit5Defaults();
}

TEST(presets_kit_block_other_version)
{
	kitCard();
	static const uint8_t block[13] = { 'L', 'C', 'H', 'M', 2, 7, 11, 22, 33, 44, 3, 55, 7 };
	putKit5(block, sizeof block);
	loadKit5();
	assertKit5Defaults();
	/* a short block too */
	putKit5(block, 9);
	loadKit5();
	assertKit5Defaults();
}

TEST(presets_kit_block_longer_count)
{
	kitCard();
	static const uint8_t block[15] = { 'L', 'C', 'H', 'M', 1, 9, 11, 22, 33, 44, 3, 55, 7, 99, 98 };
	putKit5(block, sizeof block);
	loadKit5();
	static const uint8_t first7[KIT_BLOCK_COUNT] = { 11, 22, 33, 44, 3, 55, 7 };
	ASSERT_EQ(memcmp(lchmKit[5], first7, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(memcmp(&activeParameters[END_OF_GLOBALS], first7, KIT_BLOCK_COUNT), 0);
	/* with a valid block the five slots are the file's */
	ASSERT_EQ(mainParameters[5][PAR_DJ_RESO], 40);
	ASSERT_EQ(mainParameters[5][PAR_REV_LEVEL], 45);
	ASSERT_EQ(mainParameters[5][PAR_REV_DECAY], 0);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 20);	/* live */
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 1);
}

TEST(presets_kit_block_values_out_of_range)
{
	/* each value past its maximum (127, 127, 127, 127, 6, 127, 9) takes its default */
	kitCard();
	static const uint8_t block[13] = { 'L', 'C', 'H', 'M', 1, 7, 128, 127, 255, 0, 7, 6, 10 };
	putKit5(block, sizeof block);
	loadKit5();
	static const uint8_t checked[KIT_BLOCK_COUNT] = { 100, 127, 10, 0, 0, 6, 0 };
	ASSERT_EQ(memcmp(lchmKit[5], checked, KIT_BLOCK_COUNT), 0);
	/* the largest values are kept */
	static const uint8_t top[13] = { 'L', 'C', 'H', 'M', 1, 7, 127, 127, 127, 127, 6, 127, 9 };
	putKit5(top, sizeof top);
	loadKit5();
	ASSERT_EQ(memcmp(lchmKit[5], top + 6, KIT_BLOCK_COUNT), 0);
}

/** tmp.snd as preset_saveTmpKit() writes it: the slot, the 247 parameters, the block */
#define TMP_KIT_V04_SIZE (1 + KIT_SIZE + 6 + KIT_BLOCK_COUNT)

TEST(presets_tmp_kit_block_round_trip)
{
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	static const uint8_t block[KIT_BLOCK_COUNT] = { 11, 22, 33, 44, 3, 55, 7 };
	memcpy(&activeParameters[END_OF_GLOBALS], block, KIT_BLOCK_COUNT);
	activeParameters[PAR_DJ_RESO] = 90;
	activeParameters[PAR_REV_LEVEL] = 80;
	activeParameters[PAR_REV_DECAY] = 70;
	activeParameters[PAR_DJ_FILTER] = 20;
	activeParameters[PAR_REV_FREEZE] = 1;
	menu_selectedPresetNr[SAVE_TYPE_KIT] = 9;
	ASSERT_EQ(preset_saveTmpKit(), FR_OK);
	const CardEntry *e = &card[find("/tmp/tmp.snd")];
	ASSERT_EQ(e->len, TMP_KIT_V04_SIZE);
	ASSERT_EQ(e->data[0], 9);
	ASSERT_EQ(e->data[1 + PAR_DJ_FILTER], 64);	/* saved flat */
	ASSERT_EQ(e->data[1 + PAR_REV_FREEZE], 0);	/* and off (plan D33) */
	ASSERT_EQ(e->data[1 + PAR_DJ_RESO], 90);
	static const uint8_t tail[13] = { 'L', 'C', 'H', 'M', 1, 7, 11, 22, 33, 44, 3, 55, 7 };
	ASSERT_EQ(memcmp(e->data + 1 + KIT_SIZE, tail, sizeof tail), 0);
	/* read back over other values; the live DJ filter and freeze are not the file's */
	memset(&activeParameters[END_OF_GLOBALS], 0, KIT_BLOCK_COUNT);
	activeParameters[PAR_DJ_RESO] = activeParameters[PAR_REV_LEVEL] = activeParameters[PAR_REV_DECAY] = 0;
	activeParameters[PAR_DJ_FILTER] = 30;
	activeParameters[PAR_REV_FREEZE] = 1;
	ASSERT_EQ(preset_LoadTmpKit(), FR_OK);
	ASSERT_EQ(menu_selectedPresetNr[SAVE_TYPE_KIT], 9);
	ASSERT_EQ(memcmp(&activeParameters[END_OF_GLOBALS], block, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(activeParameters[PAR_DJ_RESO], 90);
	ASSERT_EQ(activeParameters[PAR_REV_LEVEL], 80);
	ASSERT_EQ(activeParameters[PAR_REV_DECAY], 70);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 30);	/* live */
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 1);
}

TEST(presets_tmp_kit_fw17_length_takes_defaults)
{
	/* tmp.snd of fw 1.7: the slot and the 247 parameters (0x22, also in the five v0.4 slots) */
	reset();
	putTmpKit(12);
	ASSERT_EQ(card[find("/tmp/tmp.snd")].len, 1 + KIT_SIZE);
	memset(&activeParameters[END_OF_GLOBALS], 0x5A, KIT_BLOCK_COUNT);
	activeParameters[PAR_DJ_FILTER] = 20;
	activeParameters[PAR_REV_FREEZE] = 1;
	ASSERT_EQ(preset_LoadTmpKit(), FR_OK);
	ASSERT_EQ(memcmp(&activeParameters[END_OF_GLOBALS], kitBlockDefaults, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(activeParameters[PAR_DJ_RESO], 0);
	ASSERT_EQ(activeParameters[PAR_REV_LEVEL], 0);
	ASSERT_EQ(activeParameters[PAR_REV_DECAY], 64);
	ASSERT_EQ(activeParameters[PAR_FX_P1], 0x22);	/* the rest is the file's */
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 20);	/* live */
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 1);
}

TEST(presets_morph_save_writes_the_edit_buffers_block)
{
	/* a morph save writes the morphed parameters and the edit buffer's block, which morph
	 * does not touch (plan D34): not the slot's block, nor the morph source's */
	kitCard();
	static const uint8_t block[KIT_BLOCK_COUNT] = { 11, 22, 33, 44, 3, 55, 7 };
	memcpy(&activeParameters[END_OF_GLOBALS], block, KIT_BLOCK_COUNT);
	memset(lchmKit[5], 0x5A, KIT_BLOCK_COUNT);
	memset(lchmKit[6], 0x66, KIT_BLOCK_COUNT);
	morphParameters = mainParameters[6];
	activeParameters[PAR_MORPH] = 255;		/* all the way to the morph source */
	activeParameters[PAR_DJ_FILTER] = 20;
	activeParameters[PAR_REV_FREEZE] = 1;
	memcpy(savefileNames[5][KIT_NAMES], "MORPH   ", 8);
	ASSERT_EQ(preset_saveDrumsetSD(5, 1), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, KIT_V04_SIZE);
	static const uint8_t tail[13] = { 'L', 'C', 'H', 'M', 1, 7, 11, 22, 33, 44, 3, 55, 7 };
	ASSERT_EQ(memcmp(e->data + KIT_FW17_SIZE, tail, sizeof tail), 0);
	ASSERT_EQ(e->data[8 + PAR_FX_P1], 6);		/* morphed */
	ASSERT_EQ(e->data[8 + PAR_DJ_FILTER], 64);	/* saved flat */
	ASSERT_EQ(e->data[8 + PAR_REV_FREEZE], 0);
	/* into the RAM slot too */
	preset_saveDrumsetRam(5, 1);
	ASSERT_EQ(memcmp(lchmKit[5], block, KIT_BLOCK_COUNT), 0);
	ASSERT_EQ(mainParameters[5][PAR_FX_P1], 6);
	/* a morph source loaded from the card keeps its block out of the slots and the edit buffer */
	kitCard();
	memcpy(&activeParameters[END_OF_GLOBALS], block, KIT_BLOCK_COUNT);
	memset(lchmKit[5], 0x5A, KIT_BLOCK_COUNT);
	memset(lchmKit[6], 0x66, KIT_BLOCK_COUNT);
	static const uint8_t other[13] = { 'L', 'C', 'H', 'M', 1, 7, 1, 2, 3, 4, 5, 6, 7 };
	putKit5(other, sizeof other);
	morphParameters = mainParameters[6];
	ASSERT_EQ(preset_loadDrumsetSD(5, 1), FR_OK);
	ASSERT_EQ(morphParameters[PAR_FX_P1], 0x11);	/* the file's parameters are the morph source */
	for (int i = 0; i < KIT_BLOCK_COUNT; i++) {
		ASSERT_EQ(lchmKit[5][i], 0x5A);
		ASSERT_EQ(lchmKit[6][i], 0x66);
	}
	ASSERT_EQ(memcmp(&activeParameters[END_OF_GLOBALS], block, KIT_BLOCK_COUNT), 0);
}

TEST(presets_glo_cfg_stays_30_bytes)
{
	reset();
	ASSERT_EQ(f_chdir("/"), FR_OK);
	for (int i = PAR_BEGINNING_OF_GLOBALS; i < NUM_PARAMS; i++)
		activeParameters[i] = (uint8_t)i;
	ASSERT_EQ(preset_saveGlobals(), FR_OK);
	const int g = find("/glo.cfg");
	ASSERT_TRUE(g >= 0);
	ASSERT_EQ(card[g].len, 30);
	ASSERT_EQ(card[g].data[29], (uint8_t)PAR_PATTERN_MODE);
	/* a 30-byte glo.cfg loads, and leaves the kit block alone */
	for (int i = PAR_BEGINNING_OF_GLOBALS; i < NUM_PARAMS; i++)
		activeParameters[i] = 0;
	ASSERT_EQ(preset_loadGlobals(), 1);
	ASSERT_EQ(activeParameters[PAR_BPM], (uint8_t)PAR_BPM);
	ASSERT_EQ(activeParameters[PAR_PATTERN_MODE], (uint8_t)PAR_PATTERN_MODE);
	ASSERT_EQ(activeParameters[PAR_REV_SIZE], 0);
}

TEST(presets_glo_cfg_byte_9_is_the_trigger_timing)
{
	/* LICHOMAT v0.5 (plan Task 8, S18): glo.cfg's byte 9, fw 1.7's unused quantisation byte,
	 * holds trg: 0 smp (fw 1.7 writes 0 there), 1 blk; the file stays 30 bytes */
	reset();
	ASSERT_EQ(f_chdir("/"), FR_OK);
	ASSERT_EQ(PAR_TRIG_TIMING - PAR_BEGINNING_OF_GLOBALS, 9);
	preset_loadDefaultGlobals();
	ASSERT_EQ(activeParameters[PAR_TRIG_TIMING], 0);
	activeParameters[PAR_TRIG_TIMING] = 1;
	ASSERT_EQ(preset_saveGlobals(), FR_OK);
	const int g = find("/glo.cfg");
	ASSERT_TRUE(g >= 0);
	ASSERT_EQ(card[g].len, 30);
	ASSERT_EQ(card[g].data[9], 1);
	activeParameters[PAR_TRIG_TIMING] = 0;
	ASSERT_EQ(preset_loadGlobals(), 1);
	ASSERT_EQ(activeParameters[PAR_TRIG_TIMING], 1);
	card[g].data[9] = 0;					/* a glo.cfg of fw 1.7 */
	ASSERT_EQ(preset_loadGlobals(), 1);
	ASSERT_EQ(activeParameters[PAR_TRIG_TIMING], 0);
}

TEST(presets_glo_cfg_byte_19_is_rec_quant)
{
	/* LICHOMAT v0.6 (plan Task 6, M22): glo.cfg's byte 19, fw 1.7's unused trigger gate mode,
	 * holds rqn: 0 off (fw 1.7 writes 0 there), 1 on; the file stays 30 bytes */
	reset();
	ASSERT_EQ(f_chdir("/"), FR_OK);
	ASSERT_EQ(PAR_REC_QUANT - PAR_BEGINNING_OF_GLOBALS, 19);
	preset_loadDefaultGlobals();
	ASSERT_EQ(activeParameters[PAR_REC_QUANT], 0);
	activeParameters[PAR_REC_QUANT] = 1;
	ASSERT_EQ(preset_saveGlobals(), FR_OK);
	const int g = find("/glo.cfg");
	ASSERT_TRUE(g >= 0);
	ASSERT_EQ(card[g].len, 30);
	ASSERT_EQ(card[g].data[19], 1);
	activeParameters[PAR_REC_QUANT] = 0;
	ASSERT_EQ(preset_loadGlobals(), 1);
	ASSERT_EQ(activeParameters[PAR_REC_QUANT], 1);
	card[g].data[19] = 0;					/* a glo.cfg of fw 1.7 */
	ASSERT_EQ(preset_loadGlobals(), 1);
	ASSERT_EQ(activeParameters[PAR_REC_QUANT], 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.6 (plan v0.6 Task 5, spec 10.1 pattern_block2): block 2, the templates and the
// fine microtiming, after block 1
//------------------------------------------------------------------------------
#define PAT_BLOCK2_SIZE 244	/* "LCHM", 2, 7, 7 x 2 template bytes, 7 x 32 nibble bytes */
#define PAT_TIMING_AT(t, s) (14 + (t) * (448 + 64) + 448 + (s))	/* a step's StepTiming byte, as fw 1.7 reads it */

typedef struct {
	StepTiming timing[NUM_TRACKS][NUM_STEPS];
	uint8_t fine[NUM_TRACKS][STEP_FINE_BYTES];
	TrackTemplate tmpl[NUM_TRACKS];
} TimingSlot;

static void snapTiming(uint8_t p, TimingSlot *s)
{
	memcpy(s->timing, seq_patternSet.seq_stepTiming[p], sizeof s->timing);
	memcpy(s->fine, seq_patternSet.seq_stepFine[p], sizeof s->fine);
	memcpy(s->tmpl, seq_patternSet.tmpl[p], sizeof s->tmpl);
}

/** T of step s of track t in fillTiming(): every value -84..+84 occurs */
static int fillMicro(uint8_t t, uint8_t s, uint8_t salt)
{
	return ((t * NUM_STEPS + s) * 7 + salt) % 169 - 84;
}

/** pattern p's templates (ids 0..6, amounts -90..+90) and every step's microtiming,
 * canonically split, over fillPattern()'s flams */
static void fillTiming(uint8_t p, uint8_t salt)
{
	for (uint8_t t = 0; t < NUM_TRACKS; t++)
	{
		seq_patternSet.tmpl[p][t] = (TrackTemplate){ .id = (uint8_t)((t + salt) % TEMPLATE_COUNT),
			.amount = (int8_t)(30 * t - 90) };
		for (uint8_t s = 0; s < NUM_STEPS; s++)
			stepFine_set(seq_patternSet.seq_stepFine[p][t], s,
					stepMicro_split(fillMicro(t, s, salt), &seq_patternSet.seq_stepTiming[p][t][s]));
	}
}

/** a fresh card with /proj00 as the current folder and pattern 5 saved with fillPattern() and
 * fillTiming(); its file, or NULL */
static CardEntry *savedTiming5(uint8_t salt)
{
	reset();
	if (f_mkdir("/proj00") != FR_OK || f_chdir("/proj00") != FR_OK)
		return NULL;
	fillPattern(5, salt);
	fillTiming(5, salt);
	if (preset_savePatternSD(5) != FR_OK)
		return NULL;
	return fileStarting("/proj00/05-");
}

TEST(pattern_block2_round_trip)
{
	CardEntry *e = savedTiming5(3);
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE);
	static const uint8_t head[6] = { 'L', 'C', 'H', 'M', 2, 7 };
	const uint8_t *b2 = e->data + PAT_V03_SIZE + PAT_EXT_SIZE;
	ASSERT_EQ(memcmp(b2, head, sizeof head), 0);
	ASSERT_EQ(memcmp(b2 + 6, seq_patternSet.tmpl[5], 14), 0);
	ASSERT_EQ(memcmp(b2 + 20, seq_patternSet.seq_stepFine[5], 224), 0);
	static TimingSlot saved, loaded;
	static Slot savedRest, loadedRest;
	snapTiming(5, &saved);
	snap(5, &savedRest);
	memset(&seq_patternSet, 0x5A, sizeof seq_patternSet);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	snapTiming(5, &loaded);
	snap(5, &loadedRest);
	ASSERT_EQ(memcmp(&loaded, &saved, sizeof saved), 0);
	ASSERT_EQ(memcmp(&loadedRest, &savedRest, sizeof savedRest), 0);
	for (uint8_t t = 0; t < NUM_TRACKS; t++)
		for (uint8_t s = 0; s < NUM_STEPS; s++)
			ASSERT_EQ(stepMicro(seq_patternSet.seq_stepTiming[5][t][s], stepFine_get(seq_patternSet.seq_stepFine[5][t], s)),
					fillMicro(t, s, 3));
}

TEST(pattern_block2_absent_without_data)
{
	/* fine 0 and every template off: block 1 only, v0.5's 3,697 bytes; its load sets the
	 * defaults over stale values */
	CardEntry *e = savedPattern5(1);
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE);
	memset(&seq_patternSet, 0x5A, sizeof seq_patternSet);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	static const uint8_t zero[NUM_TRACKS * STEP_FINE_BYTES];
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[5], zero, sizeof zero), 0);
	ASSERT_EQ(memcmp(seq_patternSet.tmpl[5], zero, sizeof seq_patternSet.tmpl[5]), 0);
	/* one template on is enough for block 2 */
	fillPattern(5, 1);
	memset(seq_patternSet.seq_stepFine[5], 0, sizeof zero);
	memset(seq_patternSet.tmpl[5], 0, sizeof seq_patternSet.tmpl[5]);
	seq_patternSet.tmpl[5][6].id = 1;
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE);
}

TEST(pattern_block2_written_for_microtiming_alone)
{
	/* review of Tasks 4-5: every template off and one fine part, the last nibble of the last
	 * byte (track 6, step 63, -1 over shift 7: T = -1): block 2 is written, the nibble comes back */
	CardEntry *e = savedPattern5(1);
	ASSERT_TRUE(e != NULL);
	static uint8_t want[NUM_TRACKS][STEP_FINE_BYTES];
	memset(seq_patternSet.seq_stepFine[5], 0, sizeof want);
	memset(seq_patternSet.tmpl[5], 0, sizeof seq_patternSet.tmpl[5]);
	seq_patternSet.seq_stepTiming[5][6][63].shift = 7;
	stepFine_set(seq_patternSet.seq_stepFine[5][6], 63, -1);
	stepFine_set(want[6], 63, -1);
	ASSERT_EQ(seq_patternSet.seq_stepFine[5][6][31], 0xF0);
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE);
	memset(seq_patternSet.seq_stepFine[5], 0x11, sizeof want);	/* stale values */
	memset(seq_patternSet.tmpl[5], 0x11, sizeof seq_patternSet.tmpl[5]);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[5], want, sizeof want), 0);
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[5][6], 63), -1);
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][6][63].shift, 7);
	static const uint8_t zero[sizeof seq_patternSet.tmpl[5]];
	ASSERT_EQ(memcmp(seq_patternSet.tmpl[5], zero, sizeof zero), 0);
}

TEST(pattern_block2_tmp_pat_round_trip)
{
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	menu_playedPattern = 3;
	fillPattern(3, 2);
	fillTiming(3, 2);
	static TimingSlot saved, loaded;
	snapTiming(3, &saved);
	ASSERT_EQ(preset_saveTmpPat(), FR_OK);
	const int i = find("/tmp/tmp.pat");
	ASSERT_TRUE(i >= 0);
	ASSERT_EQ(card[i].len, 1 + PAT_V03_SIZE - 14 + PAT_EXT_SIZE + PAT_BLOCK2_SIZE);
	memset(seq_patternSet.seq_stepFine[3], 0x11, sizeof saved.fine);
	memset(seq_patternSet.tmpl[3], 0x11, sizeof saved.tmpl);
	ASSERT_EQ(preset_LoadTmpPat(), FR_OK);
	snapTiming(3, &loaded);
	ASSERT_EQ(memcmp(&loaded, &saved, sizeof saved), 0);
	/* a tmp.pat of v0.5, block 1 only: the defaults */
	static uint8_t v05[1 + PAT_V03_SIZE - 14 + PAT_EXT_SIZE];
	memcpy(v05, card[i].data, sizeof v05);
	cardPut("/tmp/tmp.pat", v05, sizeof v05);
	memset(seq_patternSet.tmpl[3], 0x11, sizeof saved.tmpl);
	ASSERT_EQ(preset_LoadTmpPat(), FR_OK);
	static const uint8_t zero[sizeof saved.fine];
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[3], zero, sizeof zero), 0);
	ASSERT_EQ(memcmp(seq_patternSet.tmpl[3], zero, sizeof saved.tmpl), 0);
}

TEST(pattern_block2_left_out_keeps_the_defaults)
{
	CardEntry *e = savedTiming5(0);
	ASSERT_TRUE(e != NULL);
	static uint8_t file[PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE], f[sizeof file];
	memcpy(file, e->data, sizeof file);
	/* v0.5's file (block 1 only), fw 1.7's (no block), an invalid block 1 before a valid
	 * block 2, a short block 2, block number 3, a track count of 6 */
	static const struct { int at; uint8_t value; UINT len; } cases[6] = {
		{ -1, 0, PAT_V03_SIZE + PAT_EXT_SIZE }, { -1, 0, PAT_V03_SIZE },
		{ PAT_V03_SIZE + 4, 9, sizeof file }, { -1, 0, sizeof file - 1 },
		{ PAT_V03_SIZE + PAT_EXT_SIZE + 4, 3, sizeof file }, { PAT_V03_SIZE + PAT_EXT_SIZE + 5, 6, sizeof file },
	};
	static const uint8_t zero[NUM_TRACKS * STEP_FINE_BYTES];
	for (unsigned k = 0; k < 6; k++)
	{
		memcpy(f, file, sizeof f);
		if (cases[k].at >= 0)
			f[cases[k].at] = cases[k].value;
		cardPut(e->path, f, cases[k].len);
		fillTiming(5, 1);			/* stale values */
		ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
		ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[5], zero, sizeof zero), 0);
		ASSERT_EQ(memcmp(seq_patternSet.tmpl[5], zero, sizeof seq_patternSet.tmpl[5]), 0);
	}
}

TEST(pattern_block2_gated_on_block_1)
{
	/* review of Tasks 4-5: the v0.3 part, block 1's head with version 9 (no body), then a valid
	 * block 2 right where a reader past that head would look: block 2 is not read */
	CardEntry *e = savedTiming5(2);
	ASSERT_TRUE(e != NULL);
	static uint8_t f[PAT_V03_SIZE + 6 + PAT_BLOCK2_SIZE];
	static const uint8_t head1[6] = { 'L', 'C', 'H', 'M', 9, 7 };
	memcpy(f, e->data, PAT_V03_SIZE);
	memcpy(f + PAT_V03_SIZE, head1, sizeof head1);
	memcpy(f + PAT_V03_SIZE + 6, e->data + PAT_V03_SIZE + PAT_EXT_SIZE, PAT_BLOCK2_SIZE);
	ASSERT_EQ(memcmp(f + PAT_V03_SIZE + 6, "LCHM\x02\x07", 6), 0);
	uint8_t tmplOn = 0;
	for (uint8_t t = 0; t < NUM_TRACKS; t++)
		tmplOn |= seq_patternSet.tmpl[5][t].id;
	ASSERT_TRUE(tmplOn != 0);			/* the block holds templates */
	cardPut(e->path, f, sizeof f);
	fillTiming(5, 1);				/* stale values */
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	static const uint8_t zero[NUM_TRACKS * STEP_FINE_BYTES];
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[5], zero, sizeof zero), 0);
	ASSERT_EQ(memcmp(seq_patternSet.tmpl[5], zero, sizeof seq_patternSet.tmpl[5]), 0);
	ASSERT_EQ(memcmp(seq_patternSet.groove[5], zero, sizeof seq_patternSet.groove[5]), 0);
}

TEST(pattern_block2_values_out_of_range)
{
	CardEntry *e = savedTiming5(0);
	ASSERT_TRUE(e != NULL);
	static uint8_t f[PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE];
	memcpy(f, e->data, sizeof f);
	uint8_t *b2 = f + PAT_V03_SIZE + PAT_EXT_SIZE;
	b2[6 + 0] = 12;				/* track 0: template id 12 (LICHOMAT v0.7: 8..11 are us1..us4, plan v0.7 V7-1) */
	b2[6 + 3] = 101;			/* track 1: amount +101 */
	b2[6 + 5] = (uint8_t)-101;		/* track 2: amount -101 */
	b2[20 + 0] = 0x96;			/* track 0: step 0 nibble +6 (6), step 1 -7 (9) */
	b2[20 + 1] = 0x87;			/* steps 2 and 3: +7 and -8 */
	f[PAT_TIMING_AT(1, 4)] = (uint8_t)((f[PAT_TIMING_AT(1, 4)] & 0x0F) | (14 << 4));
	b2[20 + 32 + 2] = (uint8_t)((b2[20 + 32 + 2] & 0xF0) | 5);	/* track 1 step 4: shift +7, fine +5: 89 */
	f[PAT_TIMING_AT(1, 5)] = (uint8_t)((f[PAT_TIMING_AT(1, 5)] & 0x0F) | (0 << 4));
	b2[20 + 32 + 2] = (uint8_t)((b2[20 + 32 + 2] & 0x0F) | (0x0A << 4));	/* step 5: shift -7, fine -6: -90 */
	/* deviation 9 (review of Tasks 4-5): track 3 step 6 shift 15 and fine 0 stays as stored;
	 * step 7 shift 15 (played as 0) and fine +3 is T = 3, split again: shift 7, fine 3 */
	f[PAT_TIMING_AT(3, 6)] = (uint8_t)((f[PAT_TIMING_AT(3, 6)] & 0x0F) | (15 << 4));
	f[PAT_TIMING_AT(3, 7)] = (uint8_t)((f[PAT_TIMING_AT(3, 7)] & 0x0F) | (15 << 4));
	b2[20 + 3 * 32 + 3] = 0x30;		/* step 6 nibble 0, step 7 nibble +3 */
	const uint8_t flam6 = f[PAT_TIMING_AT(3, 6)] & 0x0F, flam7 = f[PAT_TIMING_AT(3, 7)] & 0x0F;
	cardPut(e->path, f, sizeof f);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	ASSERT_EQ(seq_patternSet.tmpl[5][0].id, 0);
	ASSERT_EQ(seq_patternSet.tmpl[5][1].amount, 0);
	ASSERT_EQ(seq_patternSet.tmpl[5][2].amount, 0);
	ASSERT_EQ(seq_patternSet.tmpl[5][3].id, 3);		/* the others stay */
	ASSERT_EQ(seq_patternSet.tmpl[5][3].amount, 0);
	ASSERT_EQ(seq_patternSet.tmpl[5][4].amount, 30);
	for (uint8_t s = 0; s < 4; s++)
		ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[5][0], s), 0);
	ASSERT_EQ(seq_patternSet.seq_stepFine[5][0][0], 0);	/* the nibbles themselves are 0 */
	ASSERT_EQ(seq_patternSet.seq_stepFine[5][0][1], 0);
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][1][4].shift, 14);	/* 89 clamped to 84: +7, fine 0 */
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[5][1], 4), 0);
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][1][5].shift, 0);	/* -90 clamped to -84 */
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[5][1], 5), 0);
	ASSERT_EQ(stepMicro(seq_patternSet.seq_stepTiming[5][2][9], stepFine_get(seq_patternSet.seq_stepFine[5][2], 9)),
			fillMicro(2, 9, 0));				/* a valid step stays */
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][3][6].shift, 15);	/* fine 0: left as stored */
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][3][6].flam, flam6);
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[5][3], 6), 0);
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][3][7].shift, 7);	/* fine +3 over 15: T = 3 */
	ASSERT_EQ(seq_patternSet.seq_stepTiming[5][3][7].flam, flam7);
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[5][3], 7), 3);
}

TEST(pattern_block2_fw17_reads_the_coarse_shift)
{
	/* fw 1.7 reads the StepTiming bytes at their fixed places and stops at the kit number:
	 * each step's shift there is T's nearest unit, ties upwards, and the flam is fillPattern()'s */
	CardEntry *e = savedTiming5(4);
	ASSERT_TRUE(e != NULL);
	for (uint8_t t = 0; t < NUM_TRACKS; t++)
		for (uint8_t s = 0; s < NUM_STEPS; s++)
		{
			const int micro = fillMicro(t, s, 4);
			const uint8_t b = e->data[PAT_TIMING_AT(t, s)];
			ASSERT_EQ((b >> 4) - 7, (int)floor((micro + 6) / 12.0));
			ASSERT_EQ(b & 0x0F, (uint8_t)((t * NUM_STEPS + s) * 3 + 4) & 0x0F);
		}
}

//------------------------------------------------------------------------------
// LICHOMAT v0.7 (plan v0.7 Task 5): block 3, the velocity templates, after block 2 or right
// after block 1 (V7-13); the own templates' USERTPL.LCH (V7-12)
//------------------------------------------------------------------------------
#define PAT_BLOCK3_SIZE 20	/* "LCHM", 3, 7, 7 x 2 */

/** pattern p's velocity templates: ids 0..8, depths -75..+75 */
static void fillDynamics(uint8_t p, uint8_t salt)
{
	for (uint8_t t = 0; t < NUM_TRACKS; t++)
		seq_patternSet.vtpl[p][t] = (TrackTemplate){ .id = (uint8_t)((t + salt) % VEL_TEMPLATE_COUNT),
			.amount = (int8_t)(25 * t - 75) };
}

/** a fresh card with /proj00 as the current folder; 1 if it worked */
static int proj00(void)
{
	reset();
	return f_mkdir("/proj00") == FR_OK && f_chdir("/proj00") == FR_OK;
}

TEST(pattern_block3_after_block_2)
{
	ASSERT_TRUE(proj00());
	fillPattern(5, 2);
	fillTiming(5, 2);
	fillDynamics(5, 2);
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE + PAT_BLOCK3_SIZE);
	static const uint8_t head[6] = { 'L', 'C', 'H', 'M', 3, 7 };
	const uint8_t *b3 = e->data + PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE;
	ASSERT_EQ(memcmp(b3, head, 6), 0);
	ASSERT_EQ(memcmp(b3 + 6, seq_patternSet.vtpl[5], 14), 0);
	static TrackTemplate saved[NUM_TRACKS];
	static TimingSlot savedT, loadedT;
	memcpy(saved, seq_patternSet.vtpl[5], sizeof saved);
	snapTiming(5, &savedT);
	memset(&seq_patternSet, 0x5A, sizeof seq_patternSet);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	ASSERT_EQ(memcmp(seq_patternSet.vtpl[5], saved, sizeof saved), 0);
	snapTiming(5, &loadedT);
	ASSERT_EQ(memcmp(&loadedT, &savedT, sizeof savedT), 0);
}

TEST(pattern_block3_directly_after_block_1)
{
	/* no timing data and one velocity template: block 3 right after block 1, 3,717 bytes. v0.6
	 * reads a header there that is not its "LCHM" 2 7 and keeps its defaults (F8); v0.7 reads
	 * block 3 and leaves block 2's defaults */
	ASSERT_TRUE(proj00());
	fillPattern(5, 4);
	seq_patternSet.vtpl[5][6] = (TrackTemplate){ .id = 1, .amount = -50 };
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK3_SIZE);
	static const uint8_t b3[PAT_BLOCK3_SIZE] = { 'L', 'C', 'H', 'M', 3, 7, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 1, (uint8_t)-50 };
	ASSERT_EQ(memcmp(e->data + PAT_V03_SIZE + PAT_EXT_SIZE, b3, sizeof b3), 0);
	memset(&seq_patternSet, 0x5A, sizeof seq_patternSet);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	ASSERT_EQ(seq_patternSet.vtpl[5][6].id, 1);
	ASSERT_EQ(seq_patternSet.vtpl[5][6].amount, -50);
	ASSERT_EQ(seq_patternSet.vtpl[5][0].id, 0);
	static const uint8_t zero[NUM_TRACKS * STEP_FINE_BYTES];
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[5], zero, sizeof zero), 0);
	ASSERT_EQ(memcmp(seq_patternSet.tmpl[5], zero, sizeof seq_patternSet.tmpl[5]), 0);
}

TEST(pattern_block3_absent_without_data)
{
	/* no velocity template: v0.6's files byte for byte (3,697 B, or 3,941 with block 2); a depth
	 * without a template is enough for block 3 (V7-13) */
	CardEntry *e = savedPattern5(1);
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE);
	e = savedTiming5(2);
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE);
	seq_patternSet.vtpl[5][3] = (TrackTemplate){ .id = 0, .amount = 40 };
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE + PAT_BLOCK3_SIZE);
}

TEST(pattern_block3_tmp_pat_round_trip)
{
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	menu_playedPattern = 3;
	fillPattern(3, 2);
	fillDynamics(3, 2);
	static TrackTemplate saved[NUM_TRACKS];
	memcpy(saved, seq_patternSet.vtpl[3], sizeof saved);
	ASSERT_EQ(preset_saveTmpPat(), FR_OK);
	const int i = find("/tmp/tmp.pat");
	ASSERT_TRUE(i >= 0);
	ASSERT_EQ(card[i].len, 1 + PAT_V03_SIZE - 14 + PAT_EXT_SIZE + PAT_BLOCK3_SIZE);
	memset(seq_patternSet.vtpl[3], 0x11, sizeof saved);
	ASSERT_EQ(preset_LoadTmpPat(), FR_OK);
	ASSERT_EQ(memcmp(seq_patternSet.vtpl[3], saved, sizeof saved), 0);
}

TEST(pattern_block3_left_out_keeps_the_defaults)
{
	/* a v0.6 file (blocks 1 and 2), a short block 3, block number 4, a track count of 6, 8 or 255
	 * (8 and 255: spec review of group B), and a block 2 cut by 10 bytes before a valid block 3:
	 * the velocity templates stay off */
	ASSERT_TRUE(proj00());
	fillPattern(5, 1);
	fillTiming(5, 1);
	fillDynamics(5, 1);
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	enum { B3 = PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE, ALL = B3 + PAT_BLOCK3_SIZE };
	static uint8_t file[ALL], f[ALL];
	memcpy(file, e->data, sizeof file);
	char path[CARD_PATH];
	snprintf(path, sizeof path, "%s", e->path);
	static const struct { int at; uint8_t value; UINT len; } cases[6] = {
		{ -1, 0, B3 }, { -1, 0, ALL - 1 }, { B3 + 4, 4, ALL }, { B3 + 5, 6, ALL }, { B3 + 5, 8, ALL },
		{ B3 + 5, 255, ALL },
	};
	static const TrackTemplate none[NUM_TRACKS];
	for (unsigned k = 0; k < 7; k++)
	{
		UINT len;
		memcpy(f, file, sizeof f);
		if (k < 6)
		{
			if (cases[k].at >= 0)
				f[cases[k].at] = cases[k].value;
			len = cases[k].len;
		}
		else
		{
			memmove(f + B3 - 10, file + B3, PAT_BLOCK3_SIZE);	/* block 2 short by 10 bytes */
			len = ALL - 10;
		}
		cardPut(path, f, len);
		fillDynamics(5, 3);					/* stale values */
		ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
		ASSERT_EQ(memcmp(seq_patternSet.vtpl[5], none, sizeof none), 0);
	}
}

TEST(pattern_block3_values_out_of_range)
{
	ASSERT_TRUE(proj00());
	fillPattern(5, 0);
	fillDynamics(5, 0);
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	static uint8_t f[PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK3_SIZE];
	memcpy(f, e->data, sizeof f);
	uint8_t *v = f + PAT_V03_SIZE + PAT_EXT_SIZE + 6;
	v[0] = 9;				/* track 0: id 9 */
	v[2] = 255;				/* track 1: id 255 */
	v[5] = 101;				/* track 2: depth +101 */
	v[7] = (uint8_t)-101;			/* track 3: depth -101 */
	cardPut(e->path, f, sizeof f);
	ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
	ASSERT_EQ(seq_patternSet.vtpl[5][0].id, 0);
	ASSERT_EQ(seq_patternSet.vtpl[5][1].id, 0);
	ASSERT_EQ(seq_patternSet.vtpl[5][2].amount, 0);
	ASSERT_EQ(seq_patternSet.vtpl[5][3].amount, 0);
	ASSERT_EQ(seq_patternSet.vtpl[5][4].id, 4);		/* the others stay */
	ASSERT_EQ(seq_patternSet.vtpl[5][4].amount, 25);
}

/* spec review of group B (V7-3): the stand-ins of seq_setUserTemplates() and
 * seq_clearUserTemplates() count their calls, so the load tests see that the loader writes the
 * own templates through the setters, which mask interrupts, and not around them */
static int userSetCalls, userClearCalls;

/** the own templates with values over their ranges: timing -84..+84, velocity -42..0 */
static void fillUser(uint8_t salt)
{
	for (int u = 0; u < USER_TEMPLATES; u++)
		for (int q = 0; q < TEMPLATE_STEPS; q++)
		{
			seq_userTemplates[u].timing[q] = (int8_t)(((u * TEMPLATE_STEPS + q) * 11 + salt) % 169 - 84);
			seq_userTemplates[u].vel[q] = (int8_t)-(((u * TEMPLATE_STEPS + q) * 5 + salt) % 43);
		}
}

TEST(user_templates_project_round_trip)
{
	/* V7-12: a project save writes USERTPL.LCH (134 bytes: LCHM 1 4, the templates as in RAM)
	 * into the project folder and clears /tmp; a project load reads it back */
	reset();
	fillUser(3);
	static UserTemplate saved[USER_TEMPLATES];
	memcpy(saved, seq_userTemplates, sizeof saved);
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	const int i = find("/proj00/usertpl.lch");
	ASSERT_TRUE(i >= 0);
	ASSERT_EQ(card[i].len, 134);
	static const uint8_t head[6] = { 'L', 'C', 'H', 'M', 1, 4 };
	ASSERT_EQ(memcmp(card[i].data, head, 6), 0);
	ASSERT_EQ(memcmp(card[i].data + 6, saved, sizeof saved), 0);
	ASSERT_TRUE(find("/tmp/usertpl.lch") < 0);
	memset(seq_userTemplates, 0x11, sizeof seq_userTemplates);
	userSetCalls = userClearCalls = 0;
	ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, saved, sizeof saved), 0);
	ASSERT_EQ(userSetCalls, 1);				/* through the setter */
	ASSERT_EQ(userClearCalls, 0);
}

TEST(a_project_that_is_loaded_counts)
{
	/* LICHOMAT v0.15: it goes on playing meanwhile, and the bed stays over the change: so it must know before the first of it is
	 * there, whatever the numbers of its pattern and its kit are */
	reset();
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	const uint8_t was = preset_projectLoads;
	ASSERT_EQ(preset_loadProject(64, 1), FR_INVALID_PARAMETER);
	ASSERT_EQ(preset_projectLoads, was);
	ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
	ASSERT_EQ(preset_projectLoads, (uint8_t)(was + 1));
}

TEST(user_templates_absent_or_empty)
{
	/* empty templates write no file (the project is v0.6's); a project without the file loads
	 * them empty over stale values; a new project has none */
	reset();
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	ASSERT_TRUE(find("/proj00/usertpl.lch") < 0);
	static const UserTemplate none[USER_TEMPLATES];
	fillUser(1);
	userSetCalls = userClearCalls = 0;
	ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
	ASSERT_EQ(userClearCalls, 1);				/* through the clear */
	ASSERT_EQ(userSetCalls, 0);
	fillUser(2);
	userClearCalls = 0;
	ASSERT_EQ(preset_createProject(0), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
	ASSERT_EQ(userClearCalls, 1);
}

TEST(user_templates_tmp_after_a_capture)
{
	/* /tmp: written after each capture, also when all are empty, read at boot after the project
	 * (loadTmpFolderFiles()); no file there keeps the project's */
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	static UserTemplate saved[USER_TEMPLATES];
	static const UserTemplate none[USER_TEMPLATES];
	fillUser(5);
	memcpy(saved, seq_userTemplates, sizeof saved);
	ASSERT_EQ(preset_saveUserTemplates(1), FR_OK);
	ASSERT_TRUE(find("/tmp/usertpl.lch") >= 0);
	memset(seq_userTemplates, 0, sizeof seq_userTemplates);
	userSetCalls = userClearCalls = 0;
	ASSERT_EQ(loadTmpFolderFiles(), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, saved, sizeof saved), 0);
	ASSERT_EQ(userSetCalls, 1);				/* through the setter */
	memset(seq_userTemplates, 0, sizeof seq_userTemplates);		/* emptied in this session */
	ASSERT_EQ(preset_saveUserTemplates(1), FR_OK);
	ASSERT_EQ(card[find("/tmp/usertpl.lch")].len, 134);
	fillUser(6);
	ASSERT_EQ(loadTmpFolderFiles(), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
	ASSERT_EQ(f_unlink("usertpl.lch"), FR_OK);
	fillUser(7);
	memcpy(saved, seq_userTemplates, sizeof saved);
	userSetCalls = userClearCalls = 0;
	ASSERT_EQ(loadTmpFolderFiles(), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, saved, sizeof saved), 0);
	ASSERT_EQ(userSetCalls + userClearCalls, 0);		/* no file: not touched */
}

TEST(user_templates_bad_files)
{
	/* values out of range read 0 (V7-6, V7-7); another version or count, or a short file, reads
	 * as no file: empty from the project folder */
	reset();
	fillUser(0);
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	const int i = find("/proj00/usertpl.lch");
	ASSERT_TRUE(i >= 0);
	static uint8_t f[134], g[134];
	memcpy(f, card[i].data, sizeof f);
	f[6 + 0] = 85;				/* us1 timing 0..3 */
	f[6 + 1] = (uint8_t)-85;
	f[6 + 2] = 127;
	f[6 + 3] = (uint8_t)-128;
	f[6 + 16] = 1;				/* us1 velocity 0..2 */
	f[6 + 17] = (uint8_t)-43;
	f[6 + 18] = 127;
	cardPut("/proj00/usertpl.lch", f, sizeof f);
	ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
	for (int q = 0; q < 4; q++)
		ASSERT_EQ(seq_userTemplates[0].timing[q], 0);
	for (int q = 0; q < 3; q++)
		ASSERT_EQ(seq_userTemplates[0].vel[q], 0);
	ASSERT_EQ(seq_userTemplates[0].timing[4], (int8_t)f[6 + 4]);		/* a valid value stays */
	ASSERT_EQ(seq_userTemplates[3].vel[15], (int8_t)f[6 + 3 * 32 + 16 + 15]);
	/* version 0 and count 5: spec review of group B */
	static const struct { int at; uint8_t value; UINT len; } cases[5] = { { 4, 2, 134 }, { 5, 3, 134 }, { -1, 0, 133 },
		{ 4, 0, 134 }, { 5, 5, 134 } };
	static const UserTemplate none[USER_TEMPLATES];
	for (int k = 0; k < 5; k++)
	{
		memcpy(g, f, sizeof g);
		if (cases[k].at >= 0)
			g[cases[k].at] = cases[k].value;
		cardPut("/proj00/usertpl.lch", g, cases[k].len);
		fillUser(9);
		ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
		ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
		ASSERT_EQ(cardOpenFile, -1);				/* quality review of group B: closed */
		ASSERT_EQ(f_chdir("/proj00"), FR_OK);			/* the loader alone, too */
		preset_loadUserTemplates(1);
		ASSERT_EQ(cardOpenFile, -1);
	}
}

TEST(pattern_block3_written_for_each_of_its_bytes)
{
	/* implementer of Task 5 (mutants that left the first or the last data byte out of the test
	 * passed the plan's cases): any one of the 14 bytes alone writes block 3, right after block 1,
	 * and reads back */
	for (unsigned i = 0; i < sizeof seq_patternSet.vtpl[5]; i++)
	{
		ASSERT_TRUE(proj00());
		fillPattern(5, 4);
		const uint8_t value = (uint8_t)((i % 2) ? -1 : 1);	/* id 1, or a depth of 99 % */
		uint8_t *v = (uint8_t *)seq_patternSet.vtpl[5];
		v[i] = value;
		ASSERT_EQ(preset_savePatternSD(5), FR_OK);
		CardEntry *e = fileStarting("/proj00/05-");
		ASSERT_TRUE(e != NULL);
		ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK3_SIZE);
		ASSERT_EQ(e->data[PAT_V03_SIZE + PAT_EXT_SIZE + 6 + i], value);
		memset(seq_patternSet.vtpl[5], 0x5A, sizeof seq_patternSet.vtpl[5]);
		ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
		for (unsigned j = 0; j < sizeof seq_patternSet.vtpl[5]; j++)
			ASSERT_EQ(v[j], j == i ? value : 0);
	}
}

TEST(pattern_block3_header_magic_checked)
{
	/* implementer of Task 5: a header with one letter of "LCHM" changed is not block 3, right
	 * after block 1 and after block 2; one in block 2's header is not block 2, so the block 3
	 * after it is not reached and block 2's defaults stay */
	static const TrackTemplate none[NUM_TRACKS];
	static uint8_t file[PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK2_SIZE + PAT_BLOCK3_SIZE], f[sizeof file];
	for (int two = 0; two < 2; two++)
	{
		ASSERT_TRUE(proj00());
		fillPattern(5, 1);
		if (two)
			fillTiming(5, 1);
		fillDynamics(5, 1);
		ASSERT_EQ(preset_savePatternSD(5), FR_OK);
		CardEntry *e = fileStarting("/proj00/05-");
		ASSERT_TRUE(e != NULL);
		const int b2 = PAT_V03_SIZE + PAT_EXT_SIZE;
		const int b3 = b2 + (two ? PAT_BLOCK2_SIZE : 0);
		const UINT len = (UINT)(b3 + PAT_BLOCK3_SIZE);
		ASSERT_EQ(e->len, len);
		memcpy(file, e->data, len);
		char path[CARD_PATH];
		snprintf(path, sizeof path, "%s", e->path);
		for (int k = 0; k < 4 + 4 * two; k++)
		{
			memcpy(f, file, len);
			const int at = (k < 4) ? b3 + k : b2 + (k - 4);
			f[at] = (uint8_t)(f[at] ^ 0x20);		/* 'L' to 'l', and so on */
			cardPut(path, f, len);
			fillDynamics(5, 3);				/* stale values */
			ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
			ASSERT_EQ(memcmp(seq_patternSet.vtpl[5], none, sizeof none), 0);
			if (k >= 4)
				ASSERT_EQ(memcmp(seq_patternSet.tmpl[5], none, sizeof none), 0);
		}
	}
}

TEST(user_templates_written_for_each_of_their_bytes)
{
	/* implementer of Task 5: any one of the 128 bytes alone is not empty and writes the file */
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	for (unsigned i = 0; i < sizeof seq_userTemplates; i++)
	{
		memset(seq_userTemplates, 0, sizeof seq_userTemplates);
		((uint8_t *)seq_userTemplates)[i] = 0xFF;		/* -1: valid in both parts */
		ASSERT_EQ(preset_saveUserTemplates(0), FR_OK);
		const int k = find("/tmp/usertpl.lch");
		ASSERT_TRUE(k >= 0);
		ASSERT_EQ(card[k].len, 134);
		ASSERT_EQ(card[k].data[6 + i], 0xFF);
		ASSERT_EQ(f_unlink("usertpl.lch"), FR_OK);
	}
	memset(seq_userTemplates, 0, sizeof seq_userTemplates);
	ASSERT_EQ(preset_saveUserTemplates(0), FR_OK);
	ASSERT_TRUE(find("/tmp/usertpl.lch") < 0);
}

TEST(user_templates_magic_and_the_last_values_checked)
{
	/* implementer of Task 5: a changed letter of "LCHM" reads as no file; a value out of range at
	 * the last position of us3 and us4 reads 0 too, in both parts */
	reset();
	fillUser(0);
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	const int i = find("/proj00/usertpl.lch");
	ASSERT_TRUE(i >= 0);
	static uint8_t f[134], g[134];
	memcpy(f, card[i].data, sizeof f);
	static const UserTemplate none[USER_TEMPLATES];
	for (int k = 0; k < 4; k++)
	{
		memcpy(g, f, sizeof g);
		g[k] = (uint8_t)(g[k] ^ 0x20);
		cardPut("/proj00/usertpl.lch", g, sizeof g);
		fillUser(9);
		ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
		ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
	}
	memcpy(g, f, sizeof g);
	g[6 + 3 * 32 + 15] = 85;			/* us4 timing 15 */
	g[6 + 3 * 32 + 16 + 15] = 1;			/* us4 velocity 15 */
	g[6 + 2 * 32 + 15] = (uint8_t)-85;		/* us3 timing 15 */
	g[6 + 2 * 32 + 16 + 15] = (uint8_t)-43;		/* us3 velocity 15 */
	cardPut("/proj00/usertpl.lch", g, sizeof g);
	ASSERT_EQ(preset_loadProject(0, 1), FR_OK);
	ASSERT_EQ(seq_userTemplates[3].timing[15], 0);
	ASSERT_EQ(seq_userTemplates[3].vel[15], 0);
	ASSERT_EQ(seq_userTemplates[2].timing[15], 0);
	ASSERT_EQ(seq_userTemplates[2].vel[15], 0);
	ASSERT_EQ(seq_userTemplates[3].timing[14], (int8_t)g[6 + 3 * 32 + 14]);	/* a valid value stays */
	ASSERT_EQ(seq_userTemplates[3].vel[14], (int8_t)g[6 + 3 * 32 + 16 + 14]);
}

TEST(pattern_block3_gated_on_block_1)
{
	/* spec review of group B (V7-13): block 3's defaults hold without a complete block 1, so a
	 * fw 1.7 or v0.3 file loaded after a v0.7 one drops the velocity templates: (a) the v0.3 part
	 * alone, (b) block 1's head with version 9 (no body), then a valid block 3 right where a
	 * reader past that head would look; both over stale values */
	ASSERT_TRUE(proj00());
	fillPattern(5, 4);
	fillDynamics(5, 2);
	ASSERT_EQ(preset_savePatternSD(5), FR_OK);
	CardEntry *e = fileStarting("/proj00/05-");
	ASSERT_TRUE(e != NULL);
	ASSERT_EQ(e->len, PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK3_SIZE);
	char path[CARD_PATH];
	snprintf(path, sizeof path, "%s", e->path);
	static uint8_t file[PAT_V03_SIZE + PAT_EXT_SIZE + PAT_BLOCK3_SIZE], f[PAT_V03_SIZE + 6 + PAT_BLOCK3_SIZE];
	memcpy(file, e->data, sizeof file);
	static const uint8_t head1[6] = { 'L', 'C', 'H', 'M', 9, 7 };
	memcpy(f, file, PAT_V03_SIZE);
	memcpy(f + PAT_V03_SIZE, head1, sizeof head1);
	memcpy(f + PAT_V03_SIZE + 6, file + PAT_V03_SIZE + PAT_EXT_SIZE, PAT_BLOCK3_SIZE);
	ASSERT_EQ(memcmp(f + PAT_V03_SIZE + 6, "LCHM\x03\x07", 6), 0);
	static const TrackTemplate none[NUM_TRACKS];
	const struct { const uint8_t *data; UINT len; } cases[2] = { { file, PAT_V03_SIZE }, { f, sizeof f } };
	for (int k = 0; k < 2; k++)
	{
		cardPut(path, cases[k].data, cases[k].len);
		fillDynamics(5, 3);				/* stale values */
		ASSERT_EQ(preset_loadPatternSD(5), FR_OK);
		ASSERT_EQ(memcmp(seq_patternSet.vtpl[5], none, sizeof none), 0);
	}
}

TEST(user_templates_error_paths)
{
	/* quality review of group B: a failed open, header write or data write is reported and leaves
	 * no file open (with _FS_LOCK 1 an open file would fail every later f_open() until a remount) */
	reset();
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	fillUser(4);
	cardFailOpen = "usertpl";
	ASSERT_EQ(preset_saveUserTemplates(1), FR_DISK_ERR);
	ASSERT_EQ(cardOpenFile, -1);
	cardFailOpen = NULL;
	for (int w = 1; w <= 2; w++)				/* the header, then the templates */
	{
		cardFailWrite = w;
		ASSERT_EQ(preset_saveUserTemplates(1), FR_DISK_ERR);
		ASSERT_EQ(cardOpenFile, -1);
	}
	ASSERT_EQ(preset_saveUserTemplates(1), FR_OK);
	ASSERT_EQ(cardOpenFile, -1);
	ASSERT_EQ(card[find("/tmp/usertpl.lch")].len, 134);
}

TEST(user_templates_full_card_keeps_the_captures)
{
	/* quality review of group B (item 1): on a full card f_write() returns FR_OK and writes fewer
	 * bytes, and with _FS_TINY 0 the bytes reach the card in f_close(), so its result is the real
	 * one. A project save that cannot write /proj00/usertpl.lch reports it and leaves /tmp's copy,
	 * the captures since the last save: k 0 the writes short (FR_DENIED), k 1 f_close() failing */
	static const FRESULT want[2] = { FR_DENIED, FR_DISK_ERR };
	static UserTemplate saved[USER_TEMPLATES];
	for (int k = 0; k < 2; k++)
	{
		reset();
		fillUser(3);
		memcpy(saved, seq_userTemplates, sizeof saved);
		ASSERT_EQ(f_chdir("/tmp"), FR_OK);
		ASSERT_EQ(preset_saveUserTemplates(1), FR_OK);		/* a capture */
		if (k == 0)
			cardFull = "usertpl";
		else
			cardFailClose = "usertpl";
		ASSERT_EQ(preset_saveProject(0), want[k]);
		ASSERT_EQ(strcmp(cardCwd, "/tmp"), 0);			/* the loop's error path */
		ASSERT_EQ(lcd_process_display_interrupt, 1);
		const int i = find("/tmp/usertpl.lch");
		ASSERT_TRUE(i >= 0);					/* the captures stay */
		ASSERT_EQ(card[i].len, 134);
		ASSERT_EQ(memcmp(card[i].data + 6, saved, sizeof saved), 0);
		cardOpenFile = -1;					/* k 1: FatFs keeps a file whose f_close() failed */
		ASSERT_EQ(f_chdir("/tmp"), FR_OK);			/* the function alone */
		ASSERT_EQ(preset_saveUserTemplates(1), want[k]);
		cardFull = cardFailClose = NULL;
	}
	cardOpenFile = -1;
	for (int w = 1; w <= 2; w++)				/* the header short, then the templates */
	{
		cardShortWrite = w;
		ASSERT_EQ(preset_saveUserTemplates(1), FR_DENIED);
		ASSERT_EQ(cardOpenFile, -1);
	}
	cardShortWrite = 2;					/* a short write and a failing f_close(): the first error */
	cardFailClose = "usertpl";
	ASSERT_EQ(preset_saveUserTemplates(1), FR_DENIED);
	cardFailClose = NULL;
	cardOpenFile = -1;
}

TEST(user_templates_load_errors)
{
	/* quality review of group B (item 6): only FR_NO_FILE and bad content read as no file (V7-12;
	 * the loader returns FR_NO_FILE, and clears when asked); another error of the card is returned
	 * and leaves the templates as they are: a project load returns it through the loop's error
	 * path, so its next save does not drop the project's file, and boot's /tmp overlay keeps the
	 * project's templates. No file is left open */
	reset();
	fillUser(0);
	ASSERT_EQ(preset_saveProject(0), FR_OK);
	ASSERT_TRUE(find("/proj00/usertpl.lch") >= 0);
	static UserTemplate stale[USER_TEMPLATES], project[USER_TEMPLATES];
	memcpy(project, seq_userTemplates, sizeof project);
	static const UserTemplate none[USER_TEMPLATES];
	/* the loader alone, in the project folder */
	ASSERT_EQ(f_chdir("/proj00"), FR_OK);
	fillUser(9);
	ASSERT_EQ(preset_loadUserTemplates(1), FR_OK);
	ASSERT_EQ(memcmp(seq_userTemplates, project, sizeof project), 0);
	static const FRESULT errors[2] = { FR_DISK_ERR, FR_TOO_MANY_OPEN_FILES };
	for (int k = 0; k < 2; k++)
	{
		cardFailOpen = "usertpl";
		cardFailOpenResult = errors[k];
		fillUser(9);
		memcpy(stale, seq_userTemplates, sizeof stale);
		ASSERT_EQ(preset_loadUserTemplates(1), errors[k]);
		ASSERT_EQ(memcmp(seq_userTemplates, stale, sizeof stale), 0);	/* not emptied */
		ASSERT_EQ(cardOpenFile, -1);
	}
	cardFailOpenResult = FR_NO_FILE;				/* no file: emptied when asked */
	ASSERT_EQ(preset_loadUserTemplates(0), FR_NO_FILE);
	ASSERT_EQ(memcmp(seq_userTemplates, stale, sizeof stale), 0);
	ASSERT_EQ(preset_loadUserTemplates(1), FR_NO_FILE);
	ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
	cardFailOpen = NULL;
	cardFailOpenResult = FR_DISK_ERR;
	cardFailRead = "usertpl";					/* a read error: kept, closed */
	fillUser(9);
	ASSERT_EQ(preset_loadUserTemplates(1), FR_DISK_ERR);
	ASSERT_EQ(memcmp(seq_userTemplates, stale, sizeof stale), 0);
	ASSERT_EQ(cardOpenFile, -1);
	cardFailRead = NULL;
	cardFailReadNth = 2;					/* the templates' read alone, after the header's */
	fillUser(9);
	ASSERT_EQ(preset_loadUserTemplates(1), FR_DISK_ERR);
	ASSERT_EQ(cardFailReadNth, 0);
	ASSERT_EQ(memcmp(seq_userTemplates, stale, sizeof stale), 0);	/* not emptied */
	ASSERT_EQ(cardOpenFile, -1);
	const int i = find("/proj00/usertpl.lch");			/* bad content: as no file */
	card[i].data[4] = 2;
	ASSERT_EQ(preset_loadUserTemplates(1), FR_NO_FILE);
	ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
	ASSERT_EQ(cardOpenFile, -1);
	card[i].data[4] = 1;
	/* a project load: the error is returned through the loop's error path, the templates kept */
	cardFailOpen = "usertpl";
	fillUser(9);
	ASSERT_EQ(preset_loadProject(0, 1), FR_DISK_ERR);
	ASSERT_EQ(memcmp(seq_userTemplates, stale, sizeof stale), 0);
	ASSERT_EQ(strcmp(cardCwd, "/tmp"), 0);
	ASSERT_EQ(lcd_process_display_interrupt, 1);
	ASSERT_EQ(cardOpenFile, -1);
	cardFailOpen = NULL;
	ASSERT_EQ(preset_loadProject(0, 1), FR_OK);			/* without the error: the project's */
	ASSERT_EQ(memcmp(seq_userTemplates, project, sizeof project), 0);
	/* boot's /tmp overlay: an error keeps the project's templates and is returned */
	ASSERT_EQ(f_chdir("/tmp"), FR_OK);
	fillUser(5);
	ASSERT_EQ(preset_saveUserTemplates(1), FR_OK);		/* a capture */
	memcpy(seq_userTemplates, project, sizeof project);		/* the project, loaded at boot */
	cardFailRead = "usertpl";
	ASSERT_EQ(loadTmpFolderFiles(), FR_DISK_ERR);
	ASSERT_EQ(memcmp(seq_userTemplates, project, sizeof project), 0);
	ASSERT_EQ(cardOpenFile, -1);
	cardFailRead = NULL;
	ASSERT_EQ(loadTmpFolderFiles(), FR_OK);			/* without the error: the capture */
	ASSERT_TRUE(memcmp(seq_userTemplates, project, sizeof project) != 0);
}

TEST_MAIN()

//------------------------------------------------------------------------------
// Firmware state that presetManager.c and frontPanelParser.c read and write
//------------------------------------------------------------------------------
FIL SDFile;
TIM_HandleTypeDef htim2;
volatile uint32_t systick_ticks;
uint8_t lcd_process_display_interrupt;

uint8_t activeParameters[NUM_PARAMS];
uint8_t *morphParameters;
uint8_t parameterOrder[END_OF_SOUND_PARAMETERS];
uint8_t paramToModTarget[END_OF_SOUND_PARAMETERS + 4];
const uint8_t initKit[INIT_KIT_SIZE];
const ModTarg modTargets[256];

PatternSet seq_patternSet;
uint8_t seq_songData[NUM_KIT_SLOTS][MAX_SONG_LENGTH];
uint8_t *seq_activeSong = seq_songData[0];
uint8_t seq_activePattern;
uint8_t seq_pendingPattern;

uint8_t menu_selectedPresetNr[NUM_PRESET_LOCATIONS];
uint8_t menu_loadedPresetNr[NUM_CURRENT];
uint8_t menu_playedPattern;
uint8_t menu_shownPattern;
uint8_t menu_activePage;
uint8_t fxBus_delaySync;	/* FxBus.c; atmo.c sets it (LICHOMAT v0.4, plan A5) */

//------------------------------------------------------------------------------
// Stand-ins for the rest of the firmware
//------------------------------------------------------------------------------
uint32_t HAL_GetTick(void) { return systick_ticks; }
HAL_StatusTypeDef HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_Base_Stop_IT(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }

uint8_t getNumModTargets(void) { return 64; }
void lcd_clear(void) {}
void lcd_home(void) {}
void lcd_setcursor(uint8_t spalte, uint8_t zeile) { (void)spalte; (void)zeile; }
void lcd_string(const char *data) { (void)data; }
uint8_t sendDisplayBuffer(void) { return 0; }
void menu_repaint(void) {}
void menu_repaintAll(void) {}
void menu_sendAllGlobals(void) {}
void menu_setNumSamples(uint8_t num) { (void)num; }
void menu_setShownPattern(uint8_t patternNr) { (void)patternNr; }
void midiParser_ccHandler(MidiMsg msg, uint8_t updateOriginalValue, uint8_t isFloatModulator, float v)
{
	(void)updateOriginalValue; (void)isFloatModulator; (void)v;
	const unsigned p = (msg.status == MIDI_CC) ? ((msg.data1 - 1u) & 0x7fu) : 128u + msg.data1;	/* the sound's CCs are one up */
	if (p < NUM_PARAMS) {
		ccSent[p]++;
		ccValue[p] = msg.data2;
	}
}
void seq_clearPattern(uint8_t pattern) { (void)pattern; }
void seq_forgetRhythm(uint8_t pattern) { (void)pattern; }	/* LICHOMAT v0.11 */
void seq_copyPattern(uint8_t src, uint8_t dst) { (void)src; (void)dst; }
void seq_copyPatternToBackupBuffer(uint8_t patternNr) { (void)patternNr; }
void seq_setNextPattern(const uint8_t patNr) { (void)patNr; }
uint8_t seq_muteScenes[MUTE_SCENES];	/* LICHOMAT v0.3 (plan P7) */
void seq_clearMuteScenes(void) { clearScenesCalls++; memset(seq_muteScenes, 0, MUTE_SCENES); }
void seq_setMuteSceneQuant(uint8_t step) { sceneQuant = step; }
UserTemplate seq_userTemplates[USER_TEMPLATES];	/* LICHOMAT v0.7 (plan v0.7 Task 5) */
void seq_setUserTemplates(const UserTemplate *t) { userSetCalls++; memcpy(seq_userTemplates, t, sizeof seq_userTemplates); }
void seq_clearUserTemplates(void) { userClearCalls++; memset(seq_userTemplates, 0, sizeof seq_userTemplates); }
void soundengine_process(void) {}
void uart_checkAndParse(void) {}
uint8_t buttonHandler_getMode(void) { return 0; }
void buttonHandler_muteVoice(uint8_t voice, uint8_t isMuted) { (void)voice; (void)isMuted; }
void buttonHandler_setRunStopState(uint8_t running) { (void)running; }
void frontParser_parseUartData(unsigned char data) { (void)data; }
void led_clearAllBlinkLeds(void) {}
void led_clearSequencerLeds(void) {}
void led_initPatternSelectLeds(void) {}
void led_pulseLed(uint8_t ledNr) { (void)ledNr; }
void led_setValue(uint8_t val, uint8_t ledNr) { (void)val; (void)ledNr; }
void led_updateSeqLeds(void) {}

/* as in menu.c */
void numtostrpu_2Bytes(char *buf, uint8_t num, char pad)
{
	(void)pad;
	if (num > 99) {
		buf[0] = '>';
		buf[1] = '>';
		return;
	}
	buf[0] = (char)('0' + num / 10);
	buf[1] = (char)('0' + num % 10);
}

void numtostrpu(char *buf, uint8_t num, char pad)
{
	buf[0] = num > 99 ? (char)('0' + num / 100) : pad;
	buf[1] = (num > 9) ? (char)('0' + (num / 10) % 10) : (buf[0] == pad ? pad : '0');
	buf[2] = (char)('0' + num % 10);
}
