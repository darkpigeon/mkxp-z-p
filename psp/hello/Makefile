TARGET = mkxpz_hello
OBJS = main.o

CFLAGS = -O2 -G0 -Wall -std=gnu99
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBS = -lpspgu -lpspge -lpspdisplay -lpspctrl -lpsppower

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = mkxp-z PSP hello
PSP_LARGE_MEMORY = 1
PSP_FW_VERSION = 500

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
