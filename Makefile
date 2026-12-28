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
FORMAT_SRC := $(LINT_SRC) $(wildcard tests/arm/*.cpp) $(filter-out %/drive_fir.hpp,$(HEADERS))

.PHONY: all test arm e2e check check-symbols sanitize tsan fuzz lint lint-tools format hooks size clean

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
BANNED := std::__throw|\b(malloc|calloc|realloc|free|aligned_alloc)\b|operator (new|delete)|\bstrto(d|f|ld)\b|\batof\b|printf|scanf|ios_base|basic_(i|o|io)stream|std::(cin|cout|cerr|clog)

check-symbols: $(LIB)
	@nm -C -u $(LIB) > $(BUILD)/undefined-symbols.txt
	@if grep -E '$(BANNED)' $(BUILD)/undefined-symbols.txt; then \
	  echo "core references a banned symbol"; exit 1; fi
	@echo "core symbols: no allocation, exceptions, strtod, printf or iostream"

test: $(BUILD)/tests check-symbols
	$(BUILD)/tests

# The same tests on an emulated Cortex-M7, the Seed3's kind of processor. This
# catches differences between processors, but says nothing about speed.
ARM := arm-none-eabi-
ARM_CPU := -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
ARM_CORE_OBJ := $(CORE_SRC:core/src/%.cpp=$(BUILD)/arm/core/%.o)
ARM_FLAGS := -std=c++17 $(ARM_CPU) -O2 -ffunction-sections -fdata-sections -Wall -Wextra \
	-Icore/include -I. -DOMNI_NO_THREADS
ARM_LINK := $(ARM_CPU) -nostartfiles --specs=rdimon.specs -T tests/arm/mps2_an500.ld \
	-Wl,--gc-sections
ARM_RUN := qemu-system-arm -M mps2-an500 -nographic -semihosting-config enable=on,target=native \
	-kernel
ARM_TEST_SRC := $(filter-out tests/test_wav.cpp,$(TEST_SRC))

$(BUILD)/arm/core/%.o: core/src/%.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(ARM)g++ $(CORE_FLAGS) $(ARM_CPU) -O2 -ffunction-sections -fdata-sections -c $< -o $@

$(BUILD)/arm/libomni.a: $(ARM_CORE_OBJ)
	rm -f $@
	$(ARM)ar rcs $@ $^

ARM_PARTS := tests/arm/startup.cpp tests/arm/mps2_an500.ld $(BUILD)/arm/libomni.a $(HEADERS)

$(BUILD)/arm/tests.elf: $(ARM_TEST_SRC) $(ARM_PARTS)
	$(ARM)g++ $(ARM_FLAGS) $(ARM_TEST_SRC) tests/arm/startup.cpp $(BUILD)/arm/libomni.a $(ARM_LINK) -o $@

ARM_SOUND_SRC := tests/arm/sound.cpp pc/wav.cpp tests/arm/startup.cpp

$(BUILD)/arm/sound.elf: $(ARM_SOUND_SRC) $(ARM_PARTS)
	$(ARM)g++ $(ARM_FLAGS) -DOMNI_SOUND_FILE='"$(BUILD)/arm/sound-arm.f32"' $(ARM_SOUND_SRC) \
	  $(BUILD)/arm/libomni.a $(ARM_LINK) -o $@

# Without fused multiply-add, Arm must match the PC exactly.
$(BUILD)/arm/sound-exact.elf: $(ARM_SOUND_SRC) $(CORE_SRC) $(ARM_PARTS)
	$(ARM)g++ $(ARM_FLAGS) -ffp-contract=off -DOMNI_SOUND_FILE='"$(BUILD)/arm/sound-exact.f32"' \
	  $(ARM_SOUND_SRC) $(CORE_SRC) $(ARM_LINK) -o $@

$(BUILD)/arm/sound-pc: tests/arm/sound.cpp pc/wav.cpp $(LIB) $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(HOST_FLAGS) -O2 -DOMNI_SOUND_FILE='"$(BUILD)/arm/sound-pc.f32"' tests/arm/sound.cpp \
	  pc/wav.cpp $(LIB) -o $@

$(BUILD)/arm/measure.elf: tests/arm/measure.cpp $(ARM_PARTS)
	$(ARM)g++ $(ARM_FLAGS) tests/arm/measure.cpp tests/arm/startup.cpp $(BUILD)/arm/libomni.a \
	  $(ARM_LINK) -o $@

# Linked as firmware would be, so that whatever the core needs from the C and C++
# libraries is included.
$(BUILD)/arm/firmware.elf: tests/arm/firmware.cpp $(BUILD)/arm/libomni.a $(HEADERS)
	$(ARM)g++ $(ARM_FLAGS) -fno-exceptions -fno-rtti -fno-threadsafe-statics tests/arm/firmware.cpp \
	  $(BUILD)/arm/libomni.a $(ARM_CPU) -nostartfiles -Wl,-e,main -Wl,--gc-sections \
	  --specs=nano.specs --specs=nosys.specs -Wl,--defsym=__dso_handle=0 -o $@

$(BUILD)/riff.wav: tools/make_riff.py
	$(PYTHON) tools/make_riff.py $@

arm: $(BUILD)/arm/tests.elf $(BUILD)/arm/sound.elf $(BUILD)/arm/sound-exact.elf $(BUILD)/arm/sound-pc $(BUILD)/arm/measure.elf \
		$(BUILD)/arm/firmware.elf $(BUILD)/riff.wav
	$(ARM_RUN) $(BUILD)/arm/tests.elf
	$(BUILD)/arm/sound-pc
	$(ARM_RUN) $(BUILD)/arm/sound-exact.elf
	$(ARM_RUN) $(BUILD)/arm/sound.elf
	$(PYTHON) tests/arm/compare.py $(BUILD)/arm/sound-pc.f32 $(BUILD)/arm/sound-exact.f32 \
	  $(BUILD)/arm/sound-arm.f32
	$(ARM_RUN) $(BUILD)/arm/measure.elf
	@$(ARM)size $(BUILD)/arm/firmware.elf | awk 'END { print "firmware: " $$1 + $$2 " bytes of flash, with library code" }'
	@if $(ARM)nm -C $(BUILD)/arm/firmware.elf | grep -E 'malloc|_sbrk|operator (new|delete)'; then \
	  echo "firmware: the heap was linked in"; exit 1; fi
	@echo "firmware: no heap"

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
check: lint test sanitize e2e arm

size: $(LIB)
	size -t $(LIB)

clean:
	rm -rf $(BUILD)
