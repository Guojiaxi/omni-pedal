CXX ?= g++
PYTHON ?= python3
BUILD := build

WARN := -Wall -Wextra -Wconversion -Wdouble-promotion -Wshadow -Werror
CORE_FLAGS := -std=c++17 -fno-exceptions -fno-rtti $(WARN) -Icore/include
HOST_FLAGS := -std=c++17 -Wall -Wextra -Wshadow -Werror -Icore/include -I. -pthread
SAN := -fsanitize=address,undefined -fsanitize=float-cast-overflow -fno-sanitize-recover=all -g -O1
TSAN := -fsanitize=thread -g -O1

CORE_SRC := $(wildcard core/src/*.cpp)
# Each of these has a main(). The rest of pc/ is shared with the tests.
PC_MAIN := pc/render.cpp pc/omni.cpp pc/omni_sim.cpp
PC_LIB_SRC := $(filter-out $(PC_MAIN),$(wildcard pc/*.cpp))
FUZZ_SRC := $(wildcard tests/fuzz_*.cpp)
TEST_SRC := $(filter-out $(FUZZ_SRC),$(wildcard tests/*.cpp))
HEADERS := $(wildcard core/include/omni/*.hpp core/include/omni/*.h core/src/*.hpp pc/*.hpp \
	tests/*.hpp)

FUZZ_ITERS ?= 5000000
# Message inputs in the short run: each is a whole stream of messages.
SHORT_MESSAGE_ITERS := 50000
FUZZ_SEED ?= 1

LIB := $(BUILD)/libomni.a
CORE_OBJ := $(CORE_SRC:core/src/%.cpp=$(BUILD)/core/%.o)

TIDY := .tools/clang_tidy/data/bin/clang-tidy
FORMAT := .tools/clang_format/data/bin/clang-format
LINT_SRC := $(CORE_SRC) $(wildcard pc/*.cpp tests/*.cpp)
# drive_fir.hpp is generated.
FORMAT_SRC := $(LINT_SRC) $(filter-out %/drive_fir.hpp,$(HEADERS))

.PHONY: all test e2e check check-symbols sanitize tsan fuzz lint lint-tools format hooks size clean

PROGRAMS := $(BUILD)/omni-render $(BUILD)/omni $(BUILD)/omni-sim

all: $(LIB) $(BUILD)/tests $(PROGRAMS)

$(BUILD)/core/%.o: core/src/%.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(CORE_FLAGS) -O2 -c $< -o $@

$(LIB): $(CORE_OBJ)
	rm -f $@
	ar rcs $@ $^

$(BUILD)/tests: $(TEST_SRC) $(PC_LIB_SRC) $(LIB) $(HEADERS)
	$(CXX) $(HOST_FLAGS) -O2 $(TEST_SRC) $(PC_LIB_SRC) $(LIB) -o $@

$(BUILD)/omni-render: pc/render.cpp $(PC_LIB_SRC) $(LIB) $(HEADERS)
	$(CXX) $(HOST_FLAGS) -O2 pc/render.cpp $(PC_LIB_SRC) $(LIB) -o $@

$(BUILD)/omni: pc/omni.cpp $(PC_LIB_SRC) $(LIB) $(HEADERS)
	$(CXX) $(HOST_FLAGS) -O2 pc/omni.cpp $(PC_LIB_SRC) $(LIB) -o $@

$(BUILD)/omni-sim: pc/omni_sim.cpp $(PC_LIB_SRC) $(LIB) $(HEADERS)
	$(CXX) $(HOST_FLAGS) -O2 pc/omni_sim.cpp $(PC_LIB_SRC) $(LIB) -o $@

# The pedal's core may not allocate, parse numbers through libc or use stdio.
BANNED := \b(malloc|calloc|realloc|free|aligned_alloc)\b|operator (new|delete)|\bstrto(d|f|ld)\b|\batof\b|printf|scanf|ios_base|basic_(i|o|io)stream|std::(cin|cout|cerr|clog)

check-symbols: $(LIB)
	@nm -C -u $(LIB) > $(BUILD)/undefined-symbols.txt
	@if grep -E '$(BANNED)' $(BUILD)/undefined-symbols.txt; then \
	  echo "core references a banned symbol"; exit 1; fi
	@echo "core symbols: no allocation, strtod, printf or iostream"

test: $(BUILD)/tests check-symbols
	$(BUILD)/tests

# omni against omni-sim, as a user would run them.
e2e: $(PROGRAMS)
	$(PYTHON) tests/upload_e2e.py $(BUILD)

$(BUILD)/san/tests: $(TEST_SRC) $(PC_LIB_SRC) $(CORE_SRC) $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(HOST_FLAGS) $(SAN) $(TEST_SRC) $(PC_LIB_SRC) $(CORE_SRC) -o $@

$(BUILD)/san/fuzz_%: tests/fuzz_%.cpp $(CORE_SRC) $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(HOST_FLAGS) $(SAN) $< $(CORE_SRC) -o $@

FUZZERS := $(FUZZ_SRC:tests/%.cpp=$(BUILD)/san/%)

sanitize: $(BUILD)/san/tests $(FUZZERS)
	$(BUILD)/san/tests
	$(BUILD)/san/fuzz_config 200000 $(FUZZ_SEED)
	$(BUILD)/san/fuzz_message $(SHORT_MESSAGE_ITERS) $(FUZZ_SEED)

# Both fuzzers at once, each to its own log.
fuzz: $(FUZZERS)
	@$(BUILD)/san/fuzz_config $(FUZZ_ITERS) $(FUZZ_SEED) > $(BUILD)/fuzz_config.log 2>&1 & \
	  config=$$!; \
	  $(BUILD)/san/fuzz_message $(FUZZ_ITERS) $(FUZZ_SEED) > $(BUILD)/fuzz_message.log 2>&1; \
	  message=$$?; wait $$config; config=$$?; \
	  cat $(BUILD)/fuzz_config.log $(BUILD)/fuzz_message.log; \
	  test $$config = 0 && test $$message = 0

# setarch -R: ThreadSanitizer cannot map its shadow memory under WSL's address randomisation.
tsan: $(TEST_SRC) $(PC_LIB_SRC) $(CORE_SRC) $(HEADERS)
	@mkdir -p $(BUILD)/tsan
	$(CXX) $(HOST_FLAGS) $(TSAN) $(TEST_SRC) $(PC_LIB_SRC) $(CORE_SRC) -o $(BUILD)/tsan/tests
	setarch -R $(BUILD)/tsan/tests

# The coding standard: rules in .clang-tidy, layout in .clang-format.
lint: lint-tools
	$(FORMAT) --dry-run --Werror $(FORMAT_SRC)
	@printf '%s\n' $(LINT_SRC) | xargs -P $$(nproc) -I{} \
	  $(TIDY) --quiet {} -- -std=c++17 -Icore/include -I.
	@echo "lint: the code follows the coding standard"

lint-tools:
	@$(PYTHON) tools/get_lint_tools.py

# Rewrites the layout to match .clang-format.
format: lint-tools
	$(FORMAT) -i $(FORMAT_SRC)

# Runs lint before every commit in this clone.
hooks:
	git config core.hooksPath .githooks

# Everything to pass before a commit.
check: lint test sanitize e2e

size: $(LIB)
	size -t $(LIB)

clean:
	rm -rf $(BUILD)
