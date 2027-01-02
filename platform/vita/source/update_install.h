// Installing a downloaded update (update_install.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>

// At start: clears what an update left and uninstalls the helper.
void VitaInstall_Boot(void);
// Unpacks the VPK and installs the helper that will put it in place. `progress` goes from 70 to 95; false: why, in
// `error`, and nothing has changed.
bool VitaInstall_Stage(const char *vpk, volatile int *progress, char *error, size_t error_size);
// The last thing the game does before it closes: opens the helper, if an update is staged.
void VitaInstall_Launch(void);
