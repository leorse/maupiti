# Construction avec MSYS2 (environnement UCRT64) : g++ et SDL2.
#   pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-SDL2
#   make            -> build/maupiti.exe
#   make run        -> lance le jeu (données dans ../data, extraites de ../originals au besoin)
#   make dist       -> ../dist/Maupiti : dossier à copier sur un autre PC (exe, DLL, données, voix .ogg)
#   make dist-zip   -> ../dist/Maupiti.zip

CXX      ?= g++
SDL_CFG  ?= sdl2-config
CXXFLAGS ?= -std=c++20 -O2 -pipe -Wall -Wextra -Wpedantic
CXXFLAGS += $(shell $(SDL_CFG) --cflags)
# Musashi (émulateur 68000, licence MIT) : configuration du projet dans src/m68kconf_maupiti.h
MUSASHI  := third_party/musashi
M68KDEFS := -I$(MUSASHI) -Isrc -DMUSASHI_CNF='"m68kconf_maupiti.h"'
CXXFLAGS += $(M68KDEFS)
LDLIBS   += $(shell $(SDL_CFG) --libs) -static-libgcc -static-libstdc++

# Les outils MinGW ont besoin d'un dossier temporaire inscriptible (sinon : C:\WINDOWS).
BUILD_DIR_WIN := $(shell cygpath -m "$(CURDIR)/build" 2>/dev/null || echo "$(CURDIR)/build")
export TMP    := $(BUILD_DIR_WIN)
export TEMP   := $(BUILD_DIR_WIN)
export TMPDIR := $(BUILD_DIR_WIN)

ifeq ($(origin CC),default)
CC       := gcc
endif
SRC := $(wildcard src/*.cpp src/logic/*.cpp)
M68KOBJ := build/m68kcpu.o build/m68kops.o build/m68kdasm.o build/softfloat.o
OBJ := $(SRC:src/%.cpp=build/%.o) build/stb_vorbis.o $(M68KOBJ)
BIN := build/maupiti.exe
DATA ?= ../data

all: $(BIN)

build/%.o: src/%.cpp $(wildcard src/*.hpp src/logic/*.hpp) | build
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# décodeur OGG Vorbis (domaine public, https://github.com/nothings/stb) : compilé en C, sans avertissements
build/stb_vorbis.o: third_party/stb_vorbis.c | build
	$(CC) -O2 -w -DSTB_VORBIS_NO_PUSHDATA_API -c $< -o $@

build/m68k%.o: $(MUSASHI)/m68k%.c src/m68kconf_maupiti.h | build
	$(CC) -O2 -w $(M68KDEFS) -c $< -o $@

build/softfloat.o: $(MUSASHI)/softfloat/softfloat.c | build
	$(CC) -O2 -w $(M68KDEFS) -c $< -o $@

# tables d'instructions de Musashi, produites par son générateur
$(MUSASHI)/m68kops.c $(MUSASHI)/m68kops.h: $(MUSASHI)/m68k_in.c $(MUSASHI)/m68kmake.c | build
	$(CC) -O2 -w -o build/m68kmake.exe $(MUSASHI)/m68kmake.c
	build/m68kmake.exe $(MUSASHI) $(MUSASHI)/m68k_in.c

build/m68kcpu.o: $(MUSASHI)/m68kops.h

$(BIN): $(OBJ)
	$(CXX) $(OBJ) -o $@ $(LDLIBS)
	@for dll in SDL2.dll libwinpthread-1.dll; do \
	  cp -u "$(shell dirname "$(shell which $(SDL_CFG))")/$$dll" build/ 2>/dev/null || true; done

build:
	mkdir -p build

run: $(BIN)
	cd .. && engine/$(BIN) --data "$(abspath $(DATA))"

# Dossier autonome pour un autre PC. Les données sont copiées sans les voix d'essai (voice, voices, voice_chars) :
# la partie lit les voix .ogg du dépôt (../voix), placées dans voix/ à côté de l'exe. Les fichiers sont recopiés
# par-dessus un dossier existant (rien n'est supprimé). Contient les données du jeu original : à garder pour soi.
DIST      ?= ../dist/Maupiti
VOIX      ?= ../voix
DIST_SKIP := voice voices voice_chars

dist: $(BIN)
	$(BIN) --extract --data "$(DATA)" --originals ../originals
	mkdir -p "$(DIST)/data" "$(DIST)/voix"
	cp $(BIN) build/SDL2.dll build/libwinpthread-1.dll "$(DIST)/"
	@for f in "$(DATA)"/* ; do \
	  n=$$(basename "$$f"); \
	  case " $(DIST_SKIP) " in *" $$n "*) continue;; esac; \
	  cp -r "$$f" "$(DIST)/data/"; done
	cp -r "$(VOIX)/personnages" "$(VOIX)/speakers.txt" "$(VOIX)/voix manquante.ogg" "$(DIST)/voix/"
	cp LISEZMOI-dist.txt "$(DIST)/LISEZMOI.txt"
	@du -sh "$(DIST)"

dist-zip: dist
	powershell.exe -NoProfile -Command "Compress-Archive -Force -Path '$(shell cygpath -w "$(abspath $(DIST))")' -DestinationPath '$(shell cygpath -w "$(abspath $(DIST)).zip")'"
	@du -sh "$(DIST).zip"

clean:
	rm -rf build

.PHONY: all run clean dist dist-zip
