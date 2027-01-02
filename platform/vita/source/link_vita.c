// The remote control of a DEBUG_TOOLS build (source/debug_link.h) on the PS Vita: the commands of the 3DS's SITE
// verbs, one a line, over TCP port 1342, with a line back for each. It stands in for the 3DS's FTP server (its switch
// in the DEBUG TOOLS, its calls); files are moved with VSA's developer plugin. tools/sm-link/vita-link.py is the client.
#include "ftp_server.h"

#include <stdio.h>
#include <string.h>

#include <3ds.h>

#include "build_config.h"

bool FtpServer_StartInstallOnly(void) { return false; }
bool FtpServer_InstallOnly(void) { return false; }
void FtpServer_Cancel(void) {}
const char *FtpServer_Notice(void) { return NULL; }
void FtpServer_Stats(unsigned *sent, unsigned *received, bool *connected) { *sent = *received = 0, *connected = false; }

#if DEBUG_TOOLS
#include <arpa/inet.h>
#include <ctype.h>
#include <netinet/in.h>
#include <psp2/net/netctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "debug_link.h"
#include "vita_support.h"

enum { kPort = 1342 };
static Thread g_thread;
static volatile bool g_run;
static int g_listen = -1;

// Something to read, in slices so that a stop is seen; false after `tenths` without (0: no limit), so that a client
// that vanished does not keep the only place.
static bool Ready(int fd, int tenths) {
  for (int i = 0; g_run && (!tenths || i < tenths); i++) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = { 0, 100000 };
    const int n = select(fd + 1, &set, NULL, NULL, &tv);
    if (n != 0) return n > 0;
  }
  return false;
}

static void Serve(int fd) {
  char line[700], reply[700];
  unsigned n = 0;
  while (Ready(fd, 300)) {
    char c;
    if (recv(fd, &c, 1, 0) != 1) return;
    if (c != '\n') {
      if (c != '\r' && n + 1 < sizeof(line)) line[n++] = c;
      continue;
    }
    line[n] = 0;
    n = 0;
    char *args = line;
    while (*args && *args != ' ') *args = (char)toupper((unsigned char)*args), args++;
    if (*args) *args++ = 0;
    if (!DebugLink_Command(line, args, reply, sizeof(reply) - 2)) snprintf(reply, sizeof(reply), "500 %.40s?", line);
    strcat(reply, "\n");
    if (send(fd, reply, strlen(reply), 0) < 0) return;
  }
}

static void LinkThread(void *arg) {
  (void)arg;
  while (Ready(g_listen, 0)) {
    const int fd = accept(g_listen, NULL, NULL);
    if (fd < 0) continue;
    Serve(fd);
    close(fd);
  }
  close(g_listen);
  g_listen = -1;
}

bool FtpServer_Start(void) {
  int st = 0;
  if (g_run) return true;
  if (!Vita_NetStart() || sceNetCtlInetGetState(&st) < 0 || st != SCE_NETCTL_STATE_CONNECTED) return false;
  struct sockaddr_in at;
  memset(&at, 0, sizeof(at));
  at.sin_family = AF_INET;
  at.sin_port = htons(kPort);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  const int yes = 1;
  g_listen = socket(AF_INET, SOCK_STREAM, 0);
  if (g_listen < 0) return false;
  setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  if (bind(g_listen, (struct sockaddr *)&at, sizeof(at)) < 0 || listen(g_listen, 1) < 0) {
    close(g_listen);
    g_listen = -1;
    return false;
  }
  g_run = true;
  g_thread = threadCreate(LinkThread, NULL, 64 * 1024, 0x30, -2, false);
  if (!g_thread) {
    close(g_listen);
    g_listen = -1;
    g_run = false;
  }
  return g_run;
}

void FtpServer_Stop(void) {
  if (!g_run) return;
  g_run = false;
  threadJoin(g_thread, U64_MAX);
  threadFree(g_thread);
  g_thread = NULL;
}
bool FtpServer_Running(void) { return g_run; }

void FtpServer_Address(char *out, unsigned cap) {
  SceNetCtlInfo info;
  if (Vita_NetStart() && sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0)
    snprintf(out, cap, "%s:%d", info.ip_address, kPort);
  else snprintf(out, cap, "-");
}
#else
bool FtpServer_Start(void) { return false; }
void FtpServer_Stop(void) {}
bool FtpServer_Running(void) { return false; }
void FtpServer_Address(char *out, unsigned cap) { snprintf(out, cap, "-"); }
#endif
