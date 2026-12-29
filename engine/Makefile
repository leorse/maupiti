# Construction avec MSYS2 (environnement MINGW64, ou UCRT64 comme ci-dessous) : g++ et SDL2.
#   pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-SDL2
#   make            -> build/maupiti.exe
#   make run        -> lance le jeu (données dans ../data, extraites de ../originals au besoin)
#   make controles  -> rejoue les contrôles et compare le jeu à ses empreintes (controles/lancer.sh)
#   make dist       -> ../dist/Maupiti : dossier à diffuser, sans les données du jeu (exe, DLL, voix .ogg)
#   make dist-zip   -> ../dist/Maupiti-<version>.zip : le même, compressé (version : src/version.hpp)
#   make dist-perso -> ../dist/Maupiti-perso et son .zip : avec les données du jeu, à garder pour soi

# Lancé depuis PowerShell ou cmd : les outils Unix de MSYS2 (sh, rm, cp, cygpath...) sont ajoutés ici au PATH,
# après ceux de MinGW : usr/bin peut contenir un autre g++, qui ne convient pas.
# MSYS2 installé ailleurs : mingw32-make MSYS2=D:/msys64
MSYS2    ?= C:/msys64
ifneq ($(wildcard $(MSYS2)/usr/bin/sh.exe),)
MINGW_BIN   := $(patsubst %/g++.exe,%,$(firstword $(wildcard $(MSYS2)/mingw64/bin/g++.exe $(MSYS2)/ucrt64/bin/g++.exe)))
SHELL       := $(MSYS2)/usr/bin/sh.exe
export PATH := $(if $(MINGW_BIN),$(MINGW_BIN);)$(MSYS2)/usr/bin;$(PATH)
CYGPATH     := $(MSYS2)/usr/bin/cygpath.exe
endif
CYGPATH  ?= cygpath

CXX      ?= g++
SDL_CFG  ?= sdl2-config
CXXFLAGS ?= -std=c++20 -O2 -pipe -Wall -Wextra -Wpedantic
CXXFLAGS += $(shell $(SHELL) -c "$(SDL_CFG) --cflags")
LDLIBS   += $(shell $(SHELL) -c "$(SDL_CFG) --libs") -static-libgcc -static-libstdc++

# Les outils MinGW ont besoin d'un dossier temporaire inscriptible (sinon : C:\WINDOWS).
BUILD_DIR_WIN := $(shell $(CYGPATH) -m "$(CURDIR)/build" 2>/dev/null || echo "$(CURDIR)/build")
export TMP    := $(BUILD_DIR_WIN)
export TEMP   := $(BUILD_DIR_WIN)
export TMPDIR := $(BUILD_DIR_WIN)

ifeq ($(origin CC),default)
CC       := gcc
endif
SRC := $(wildcard src/*.cpp src/logic/*.cpp)
OBJ := $(SRC:src/%.cpp=build/%.o) build/stb_vorbis.o
BIN := build/maupiti.exe
DATA ?= ../data

all: $(BIN)

build/%.o: src/%.cpp $(wildcard src/*.hpp src/logic/*.hpp) | build
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# décodeur OGG Vorbis (domaine public, https://github.com/nothings/stb) : compilé en C, sans avertissements
build/stb_vorbis.o: third_party/stb_vorbis.c | build
	$(CC) -O2 -w -DSTB_VORBIS_NO_PUSHDATA_API -c $< -o $@

$(BIN): $(OBJ)
	$(CXX) $(OBJ) -o $@ $(LDLIBS)
	@for dll in SDL2.dll libwinpthread-1.dll; do \
	  cp -u "$(shell dirname "$(shell which $(SDL_CFG))")/$$dll" build/ 2>/dev/null || true; done

build:
	mkdir -p build

run: $(BIN)
	cd .. && engine/$(BIN) --data "$(abspath $(DATA))"

controles: $(BIN)
	bash controles/lancer.sh

# Paquets pour un autre PC. La partie lit les voix .ogg du dépôt (../voix), placées dans voix/ à côté de l'exe.
# Les fichiers sont recopiés par-dessus un dossier existant (rien n'est supprimé).
DIST       ?= ../dist/Maupiti
DIST_PERSO ?= $(DIST)-perso
VOIX       ?= ../voix
PAQUET     := build/paquet/Maupiti
VERSION    := $(shell $(SHELL) -c "sed -n 's/^.define MAUPITI_VERSION .\([0-9.]*\).*/\1/p' src/version.hpp")

# $(call paquet,dossier,lisezmoi)
define paquet
	mkdir -p "$(1)/data/maupiti" "$(1)/voix"
	cp $(BIN) build/SDL2.dll build/libwinpthread-1.dll "$(1)/"
	cp -r "$(VOIX)/personnages" "$(VOIX)/speakers.txt" "$(VOIX)/voix manquante.ogg" "$(1)/voix/"
	sed "s/@VERSION@/$(VERSION)/g" $(2) > "$(1)/LISEZMOI.txt"
	cp ../LICENSE "$(1)/LICENCE.txt"
endef
# $(call zip,dossier,fichier.zip)
define zip
	mkdir -p "$(dir $(2))"
	powershell.exe -NoProfile -Command "Compress-Archive -Force -Path '$(shell $(CYGPATH) -w "$(abspath $(1))")' -DestinationPath '$(shell $(CYGPATH) -w "$(abspath $(2))")'"
	@du -sh "$(2)"
endef

# À diffuser : sans les données du jeu original, que le joueur extrait de ses disquettes (data/maupiti).
dist: $(BIN)
	$(call paquet,$(DIST),LISEZMOI-dist.txt)
	@if [ -n "$$(find "$(DIST)/data" "$(DIST)/sauvegardes" -type f 2>/dev/null | head -1)" ]; then \
	  echo "ATTENTION : $(DIST) contient des fichiers du jeu original ou des parties. Ne pas diffuser ce dossier, mais le zip (make dist-zip)."; fi

# Préparé dans un dossier neuf : jamais de données ni de parties, même si l'on a joué dans $(DIST).
dist-zip: $(BIN)
	rm -rf build/paquet
	$(call paquet,$(PAQUET),LISEZMOI-dist.txt)
	$(call zip,$(PAQUET),$(DIST)-$(VERSION).zip)

# Pour soi : prêt à jouer, avec les données extraites des disquettes Atari.
dist-perso: $(BIN)
	$(call paquet,$(DIST_PERSO),LISEZMOI-perso.txt)
	$(BIN) --extract --data "$(DIST_PERSO)/data" --originals ../originals
	$(call zip,$(DIST_PERSO),$(DIST_PERSO)-$(VERSION).zip)

clean:
	rm -rf build

.PHONY: all run controles clean dist dist-zip dist-perso
