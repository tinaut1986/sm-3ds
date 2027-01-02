// What the 3DS's frontend does with the 3DS's own system (CIA and 3dsx installs, the DSP firmware, the FTP
// server and its remote control) and the PS Vita has no use for, or not yet: the same calls, doing nothing.
#include <stdio.h>

#include "build_config.h"
#include "cia_install.h"
#include "dsp_firm_ui.h"
#include "ftp_server.h"
#include "hb_install.h"
#include "updater.h"
#if DEBUG_TOOLS
#include <3ds.h>
#include "debug_link.h"
#endif

const char *DspFirmUi_Ensure(void) { return "not needed"; }

bool HbInstall_IsHomebrew(void) { return false; }
const char *HbInstall_Path(void) { return ""; }
void HbInstall_MainTick(void) {}
bool HbInstall_RomfsClosed(void) { return false; }
bool HbInstall_SetRelaunch(void) { return false; }
bool HbInstall_CanRelaunch(void) { return false; }

bool FtpServer_Start(void) { return false; }
bool FtpServer_StartInstallOnly(void) { return false; }
bool FtpServer_InstallOnly(void) { return false; }
void FtpServer_Cancel(void) {}
void FtpServer_Stop(void) {}
bool FtpServer_Running(void) { return false; }
void FtpServer_Address(char *out, unsigned cap) { snprintf(out, cap, "-"); }
void FtpServer_Stats(unsigned *sent, unsigned *received, bool *connected) { *sent = *received = 0, *connected = false; }
const char *FtpServer_Notice(void) { return NULL; }
int FtpServer_Progress(unsigned long long *done, unsigned long long *total) { *done = *total = 0; return 0; }
void FtpServer_Tick(void) {}
bool FtpServer_TakeRelaunch(void) { return false; }

// The updater is not ported yet: there is no Vita release to look for.
void Updater_Init(bool auto_check, bool beta) { (void)auto_check, (void)beta; }
void Updater_SetBeta(bool beta) { (void)beta; }
void Updater_CheckNow(void) {}
UpdState Updater_State(void) { return UPD_IDLE; }
UpdPrompt Updater_Prompt(void) { return UPD_PROMPT_NONE; }
void Updater_AnswerPrompt(bool yes) { (void)yes; }
int Updater_Progress(void) { return 0; }
const char *Updater_RemoteTag(void) { return ""; }
const char *Updater_Message(void) { return ""; }
bool Updater_KeptCia(void) { return false; }
bool Updater_QuitsToLauncher(void) { return true; }
size_t Updater_CopyNotes(char *out, size_t cap) { if (cap) out[0] = 0; return 0; }
uint32_t Updater_Version(void) { return 0; }

#if DEBUG_TOOLS
void DebugLink_Poll(uint32_t *down, uint32_t *up, uint64_t frame) { (void)down, (void)up, (void)frame; }
void DebugLink_StateDone(bool ok) { (void)ok; }
#endif
