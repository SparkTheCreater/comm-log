# 默认用本机编译器。交叉编译示例：
# make CXX=aarch64-linux-gnu-g++ AR=aarch64-linux-gnu-ar

CXX ?= g++
AR ?= ar

CXXFLAGS ?= -std=c++11 -Wall -Wextra -fPIC -g -pthread -funwind-tables -fasynchronous-unwind-tables
INCLUDES = -I./include

UNAME_S := $(shell uname -s 2>/dev/null || echo Unknown)
TEST_LDFLAGS ?= -pthread
ifeq ($(UNAME_S),Linux)
TEST_LDFLAGS += -rdynamic -ldl
endif

LIB_NAME = libcomm_log.a
SRC_DIR = src
OBJ_DIR = obj
TEST_DIR = tests

SRCS_CPP = $(wildcard $(SRC_DIR)/*.cpp)
OBJS = $(patsubst $(SRC_DIR)/%.cpp,$(OBJ_DIR)/%.o,$(SRCS_CPP))

FIX_TEST_BIN = $(OBJ_DIR)/comm_log_fix_test
CRASH_TEST_BIN = $(OBJ_DIR)/comm_log_crash_test

.PHONY: all test clean create_dirs

all: create_dirs $(LIB_NAME)

create_dirs:
	@mkdir -p $(OBJ_DIR)

$(LIB_NAME): $(OBJS)
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(FIX_TEST_BIN): $(TEST_DIR)/comm_log_fix_test.cpp $(LIB_NAME) | create_dirs
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(LIB_NAME) $(TEST_LDFLAGS) -o $@

$(CRASH_TEST_BIN): $(TEST_DIR)/comm_log_crash_test.cpp $(LIB_NAME) | create_dirs
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(LIB_NAME) $(TEST_LDFLAGS) -o $@

test: all $(FIX_TEST_BIN) $(CRASH_TEST_BIN)
	./$(FIX_TEST_BIN)
	./$(CRASH_TEST_BIN)

clean:
	rm -rf $(OBJ_DIR) $(LIB_NAME)
