// PS Vita pieces shared by platform/vita/source.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_paths.h"

#define VITA_DATA_DIR APP_DATA_DIR
// stdout and stderr of the last run, in that folder.
#define VITA_LOG_FILE VITA_DATA_DIR "/sm-log.txt"

// The clocks, the data folder and the log. First thing in main().
void Vita_Init(void);
// The network stack, started on first use; false when it cannot be.
bool Vita_NetStart(void);
