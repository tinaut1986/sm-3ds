#!/usr/bin/env python3
"""Commands to a running PS Vita DEBUG_TOOLS build (platform/vita/source/link_vita.c, TCP 1342).

  python tools/sm-link/vita-link.py <ip> "STATE" "DOORTOUR 20" "WAIT 2" "CHECK" ...

Each argument is a line of source/debug_link.h's commands without SITE; WAIT n waits n seconds here.
"CHECKS n [seconds]" repeats CHECK n times and prints only the frames with a difference, and a count.
"""
import socket
import sys
import time


class Link:
    def __init__(self, ip):
        self.s = socket.create_connection((ip, 1342), timeout=25)
        self.f = self.s.makefile("r", encoding="utf-8")

    def cmd(self, text):
        self.s.sendall(text.encode() + b"\n")
        return self.f.readline().strip()


def main():
    link = Link(sys.argv[1])
    for text in sys.argv[2:]:
        word = text.split()
        if word[0] == "WAIT":
            time.sleep(float(word[1]))
        elif word[0] == "CHECKS":
            bad, rooms = 0, set()
            for _ in range(int(word[1])):
                r = link.cmd("CHECK")
                rooms.add(r.rsplit("room=", 1)[-1])
                if "differ=0 " not in r:
                    bad += 1
                    print(r)
                time.sleep(float(word[2]) if len(word) > 2 else 0.2)
            print(f"{bad} of {word[1]} frames with a difference, {len(rooms)} rooms")
        else:
            print(link.cmd(text))


if __name__ == "__main__":
    main()
