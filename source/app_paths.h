// Where the port finds its files: the folder on the card (the ROM, the saves and everything the port writes) and the
// files that come inside the package.
#pragma once

#ifdef __vita__
#define APP_DATA_DIR "ux0:data/supermetroid"
#define APP_FILES "app0:romfs"
#else
#define APP_DATA_DIR "sdmc:/3ds/Super Metroid 3DS"
#define APP_FILES "romfs:"
#endif
