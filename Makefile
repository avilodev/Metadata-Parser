CC       := gcc
CSTD     := -std=c11
WARN     := -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes
OPT      := -O2
DBG      := -g
DEFS     := -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE
INCLUDES := -Isrc/include

CFLAGS   := $(CSTD) $(WARN) $(OPT) $(DBG) $(DEFS) $(INCLUDES)
LDFLAGS  := -pthread
LDLIBS   :=

SANITIZE := -fsanitize=address,undefined -fno-omit-frame-pointer

SRC_DIR   := src
OBJ_DIR   := obj
BIN_DIR   := bin
TEST_DIR  := tests
TARGET    := $(BIN_DIR)/metadata_parser
FIXTURES  := $(TEST_DIR)/make_fixtures.py
FIXTURES2 := $(TEST_DIR)/make_fixtures_ext.py

SRCS := $(shell find $(SRC_DIR) -name '*.c')
OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)

ARGS ?=

.PHONY: all clean run rebuild fixtures test asan help

all: $(TARGET)

$(TARGET): $(OBJS) | $(BIN_DIR)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BIN_DIR):
	@mkdir -p $@

clean:
	rm -rf $(OBJ_DIR)/* $(BIN_DIR)/*

rebuild: clean all

run: $(TARGET)
	@$(TARGET) $(ARGS)

fixtures: $(FIXTURES) $(FIXTURES2)
	@python3 $(FIXTURES)
	@python3 $(FIXTURES2)

test: $(TARGET) fixtures
	@$(TARGET) $(TEST_DIR)/full.jpg $(TEST_DIR)/artwork.eps \
	           $(TEST_DIR)/tagged.mp3 $(TEST_DIR)/plain.png \
	           $(TEST_DIR)/notes.txt $(TEST_DIR)/empty.bin \
	           $(TEST_DIR)/ext/*.* 

asan:
	@$(MAKE) --no-print-directory rebuild \
		OPT="-O1 $(SANITIZE)" LDFLAGS="-pthread $(SANITIZE)"

help:
	@echo "make            build $(TARGET)"
	@echo "make rebuild    clean build"
	@echo "make run ARGS=  run against files, e.g. make run ARGS='a.jpg b.png'"
	@echo "make fixtures   generate test files into $(TEST_DIR)/"
	@echo "make test       build, generate fixtures, parse them"
	@echo "make asan       rebuild with AddressSanitizer + UBSan"
	@echo "make clean      remove build output"

-include $(DEPS)
