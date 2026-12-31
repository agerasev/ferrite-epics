# Linux host tests, independent of the enclosing IOC and the Rust backend.
ifndef EPICS_BASE
$(error Set EPICS_BASE to the EPICS Base installation)
endif

ifndef EPICS_HOST_ARCH
EPICS_HOST_ARCH := $(shell perl $(EPICS_BASE)/lib/perl/EpicsHostArch.pl)
endif
BUILD_DIR ?= O.$(EPICS_HOST_ARCH)
LIB := $(EPICS_BASE)/lib/$(EPICS_HOST_ARCH)
INC := $(EPICS_BASE)/include
CPPFLAGS += -I../src -I$(INC) -I$(INC)/os/Linux -I$(INC)/compiler/gcc -DUSE_TYPED_RSET

# Ferrite.c registers the IOC startup hook. Only device support is under test.
SOURCES := $(filter-out ../src/Ferrite.c,$(wildcard ../src/*.c))
OBJS := $(patsubst ../src/%.c,$(BUILD_DIR)/%.o,$(SOURCES)) $(BUILD_DIR)/frontend.o

.PHONY: test
test: $(BUILD_DIR)/frontend
	$<

$(BUILD_DIR)/frontend: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -L$(LIB) -Wl,-rpath,$(LIB) -ldbCore -lCom

vpath %.c ../src
$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=gnu11 -Wall -MMD -MP -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $@

-include $(OBJS:.o=.d)
