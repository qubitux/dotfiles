PREFIX ?= $(HOME)/.local
BINDIR ?= $(PREFIX)/bin
CC     ?= cc
PKGS   := gtk+-3.0 gtk-layer-shell-0 gio-unix-2.0
CFLAGS := -std=c11 -O2 -Wall -Wextra $(shell pkg-config --cflags $(PKGS))
LIBS   := $(shell pkg-config --libs $(PKGS)) -lm

.PHONY: all install clean

all: waybar-calendar-panel waybar-autohide waybar-tray-panel waybar-workspaces-panel

waybar-calendar-panel: calendar-panel.c lunar.h
	$(CC) $(CFLAGS) -o $@ calendar-panel.c $(LIBS)

waybar-autohide: waybar-autohide.c
	$(CC) $(CFLAGS) -o $@ waybar-autohide.c $(LIBS)

waybar-tray-panel: tray-panel.c
	$(CC) $(CFLAGS) -o $@ tray-panel.c $(LIBS)

waybar-workspaces-panel: workspaces-panel.c
	$(CC) $(CFLAGS) -o $@ workspaces-panel.c $(LIBS)

install: all
	install -d "$(BINDIR)"
	install -m 755 waybar-calendar-panel waybar-autohide waybar-tray-panel waybar-workspaces-panel "$(BINDIR)/"

clean:
	rm -f waybar-calendar-panel waybar-autohide waybar-tray-panel waybar-workspaces-panel
