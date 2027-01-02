// What the 3DS's frontend does with the 3DS's own system (CIA and 3dsx installs, the DSP firmware, the FTP
// server: link_vita.c has the rest of its calls) and the PS Vita has no use for, or not yet: the same calls, doing nothing.
#include <stdio.h>

#include "build_config.h"
#include "cia_install.h"
#include "dsp_firm_ui.h"
#include "ftp_server.h"
#include "hb_install.h"
#include "vita_support.h"

const char *DspFirmUi_Ensure(void) { return "not needed"; }

bool HbInstall_IsHomebrew(void) { return false; }
const char *HbInstall_Path(void) { return ""; }
void HbInstall_MainTick(void) {}
bool HbInstall_RomfsClosed(void) { return false; }
bool HbInstall_SetRelaunch(void) { return false; }
bool HbInstall_CanRelaunch(void) { return false; }

int FtpServer_Progress(unsigned long long *done, unsigned long long *total) { *done = *total = 0; return 0; }
void FtpServer_Tick(void) {}
bool FtpServer_TakeRelaunch(void) { return false; }

// The updater's network (source/net_service.h): started once, kept until the exit.
bool Net3DS_Acquire(void) { return Vita_NetStart(); }
void Net3DS_Release(void) {}
