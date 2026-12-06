# MinGW-w64 / llvm-mingw build:  make            (or: make CC=x86_64-w64-mingw32-gcc WINDRES=x86_64-w64-mingw32-windres)
CC      = gcc
WINDRES = windres
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter -municode -DUNICODE -D_UNICODE
LDFLAGS = -mwindows -municode -s
LIBS    = -lwinhttp -lwininet -lshell32 -luser32 -lgdi32 -ladvapi32 -lws2_32 -lbcrypt

SRC = src/main.c src/core.c src/net.c src/sysproxy.c src/util.c
OBJ = $(SRC:src/%.c=build/%.o) build/app.res.o

build/ClashMini.exe: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LIBS)

build/%.o: src/%.c src/common.h src/resource.h src/version.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/app.res.o: src/app.rc src/app.manifest src/app.ico src/resource.h src/version.h | build
	$(WINDRES) -I src -O coff -o $@ src/app.rc

build:
	mkdir -p build

clean:
	rm -rf build

.PHONY: clean
