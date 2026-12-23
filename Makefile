# posture_terminal Makefile
#
#   make                交叉编译 (arm-linux-gnueabihf-gcc) -> ./posture_terminal
#   make host           本机编译 (gcc) -> ./posture_terminal_host（无开发板时自测/仿真）
#   sudo make install   安装到 NFS rootfs 的 /opt/terminal/
#   make clean

CROSS_COMPILE ?= arm-linux-gnueabihf-
CC_ARM        := $(CROSS_COMPILE)gcc
CC_HOST       := gcc

WARN_FLAGS    := -Wall -Wextra -Wshadow -Wno-unused-parameter
CFLAGS_COMMON := -std=gnu99 -D_GNU_SOURCE -Isrc -pthread -g $(WARN_FLAGS)
CFLAGS_ARM    := -O2 $(CFLAGS_COMMON)
CFLAGS_HOST   := -O2 $(CFLAGS_COMMON)
LDFLAGS       := -pthread -lm

OBJ_DIR_ARM   := build/arm
OBJ_DIR_HOST  := build/host

# src 下全部 .c；真实 HAL 只编进 ARM 版，PC 仿真后端只编进 host 版
SRCS_ALL      := $(wildcard src/*.c src/*/*.c)
SRCS_EXCLUDE  := $(wildcard src/hal/*.c src/sim/*.c)
SRCS_COMMON   := $(filter-out $(SRCS_EXCLUDE),$(SRCS_ALL))
SRCS_ARM      := $(SRCS_COMMON) $(wildcard src/hal/*.c)
SRCS_HOST     := $(SRCS_COMMON) $(wildcard src/sim/*.c)

OBJS_ARM      := $(patsubst %.c,$(OBJ_DIR_ARM)/%.o,$(SRCS_ARM))
OBJS_HOST     := $(patsubst %.c,$(OBJ_DIR_HOST)/%.o,$(SRCS_HOST))

TARGET_ARM    := posture_terminal
TARGET_HOST   := posture_terminal_host

# NFS rootfs 路径（写绝对路径，避免 sudo make install 时 HOME 变成 /root）
NFS_ROOT      ?= $(HOME)/linux/nfs/rootfs

.PHONY: all host install clean

all: $(TARGET_ARM)
host: $(TARGET_HOST)

$(TARGET_ARM): $(OBJS_ARM)
	@mkdir -p $(dir $@)
	$(CC_ARM) $(OBJS_ARM) -o $@ $(LDFLAGS)
	@echo "  LD(arm)  $@"

$(TARGET_HOST): $(OBJS_HOST)
	@mkdir -p $(dir $@)
	$(CC_HOST) $(OBJS_HOST) -o $@ $(LDFLAGS)
	@echo "  LD(host) $@"

$(OBJ_DIR_ARM)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC_ARM) $(CFLAGS_ARM) -MMD -MP -c $< -o $@

$(OBJ_DIR_HOST)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC_HOST) $(CFLAGS_HOST) -MMD -MP -c $< -o $@

install: $(TARGET_ARM)
	install -d $(NFS_ROOT)/opt/terminal/ko
	install -m 755 $(TARGET_ARM) $(NFS_ROOT)/opt/terminal/$(TARGET_ARM)
	install -m 755 scripts/run.sh $(NFS_ROOT)/opt/terminal/run.sh
	@echo "  INSTALL  $(NFS_ROOT)/opt/terminal/ ($(TARGET_ARM) + run.sh)"

clean:
	rm -rf build $(TARGET_ARM) $(TARGET_HOST)

-include $(shell find build -name '*.d' 2>/dev/null)
