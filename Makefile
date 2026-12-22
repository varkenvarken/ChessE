CC ?= cc
CFLAGS ?= -O2 -g -march=native
WARNINGS = -std=c23 -Wall -Wextra -Wpedantic
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Iinclude -Isrc/uci -MMD -MP
LDLIBS = -pthread
READLINE_LIBS = -lreadline
ENGINE = src/engine/bitmap.c src/engine/chess.c src/engine/eval.c src/engine/search.c
UCI = src/uci/fen.c src/uci/display.c src/uci/command.c src/uci/opening_book.c src/uci/main.c
OPTIONS = src/uci/options.c
BOOK_DATA = include/opening_book.h src/uci/polyglot_random.inc
GCOVR = gcovr
PERF ?= perf
PERF_DATA ?= build/perf.data
PROFILE_DEPTH ?= 7
PROFILE_CFLAGS ?= $(CFLAGS) -fno-omit-frame-pointer
BENCHMARK_DEPTH ?= 8
BENCHMARK_POSITIONS ?= scripts/benchmark_positions.fen
BENCHMARK_CSV ?= benchmarks/benchmarks-cpu.csv

.PHONY: all clean realclean test coverage profile benchmark docs

all: build/chessd

docs:
	doxygen Doxyfile

SRCS = $(ENGINE) $(UCI) $(OPTIONS)
OBJS = $(patsubst %.c,build/%.o,$(SRCS))
DEPS = $(OBJS:.o=.d)

build/chessd: $(OBJS)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARNINGS) $^ -o $@ $(LDLIBS) $(READLINE_LIBS)

build/%.o: %.c
	mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -c $< -o $@

build/test_fen: $(ENGINE) src/uci/fen.c $(OPTIONS) tests/test_fen.c include/options.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(filter %.c,$^) -o $@ $(LDLIBS)

build/test_engine: $(ENGINE) src/uci/fen.c $(OPTIONS) tests/test_engine.c include/options.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(ENGINE) src/uci/fen.c $(OPTIONS) tests/test_engine.c -o $@ $(LDLIBS)

build/test_uci_protocol: $(ENGINE) src/uci/fen.c src/uci/display.c src/uci/command.c src/uci/opening_book.c $(OPTIONS) $(BOOK_DATA) tests/test_uci_protocol.c include/options.h build/chessd
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(ENGINE) src/uci/fen.c src/uci/display.c src/uci/command.c src/uci/opening_book.c $(OPTIONS) tests/test_uci_protocol.c -o $@ $(LDLIBS)

build/test_perft_command: $(ENGINE) src/uci/fen.c src/uci/display.c src/uci/command.c src/uci/opening_book.c $(OPTIONS) $(BOOK_DATA) tests/test_perft_command.c include/options.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(ENGINE) src/uci/fen.c src/uci/display.c src/uci/command.c src/uci/opening_book.c $(OPTIONS) tests/test_perft_command.c -o $@ $(LDLIBS) \
		-Wl,--wrap=chess_perft -Wl,--wrap=clock_gettime

build/chessd_profile: $(ENGINE) $(UCI) $(OPTIONS) $(BOOK_DATA) $(wildcard include/*.h)
	mkdir -p build
	$(CC) $(CPPFLAGS) $(PROFILE_CFLAGS) $(WARNINGS) $(filter %.c,$^) -o $@ $(LDLIBS) $(READLINE_LIBS)

profile: build/chessd_profile
	./scripts/record_profile.sh "$(PERF)" "$<" "$(PERF_DATA)" "$(PROFILE_DEPTH)" "$(BENCHMARK_POSITIONS)"
	python3 scripts/profile_summary.py "$(PERF)" "$(PERF_DATA)" "$<" "$(PROFILE_DEPTH)" "$(BENCHMARK_POSITIONS)"

benchmark: build/chessd
	python3 scripts/run_benchmark.py --engine "$<" \
		--positions "$(BENCHMARK_POSITIONS)" --csv "$(BENCHMARK_CSV)" \
		--depth "$(BENCHMARK_DEPTH)"

coverage:
	rm -f $(coverage_data)
	$(MAKE) build/chessd_coverage build/test_engine_coverage build/test_uci_protocol_coverage build/test_perft_command_coverage
	./build/test_engine_coverage
	./build/test_uci_protocol_coverage
	./build/test_perft_command_coverage
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./build/chessd_coverage | grep -q 'bestmove '
	mkdir -p gcovr
	$(GCOVR) --html-details gcovr/index.html

coverage_sources = $(ENGINE) $(OPTIONS)
coverage_engine_objects = $(patsubst %.c,build/coverage/%.o,$(coverage_sources))
coverage_uci_objects = $(patsubst %.c,build/coverage/%.o,$(UCI))
coverage_test_objects = build/coverage/tests/test_engine.o build/coverage/tests/test_uci_protocol.o build/coverage/tests/test_perft_command.o
coverage_data = $(coverage_engine_objects:.o=.gcda) $(coverage_uci_objects:.o=.gcda) $(coverage_test_objects:.o=.gcda)
coverage_deps = $(coverage_engine_objects:.o=.d) $(coverage_uci_objects:.o=.d) build/coverage/tests/test_engine.d build/coverage/tests/test_uci_protocol.d build/coverage/tests/test_perft_command.d

build/coverage/tests/test_uci_protocol.o: CPPFLAGS += -DTEST_ENGINE_BINARY=\"chessd_coverage\" -DTEST_TIMEOUT_MS=120000

build/coverage/%.o: %.c
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) -O0 -g $(WARNINGS) --coverage -c $< -o $@

-include $(DEPS) build/test_engine.d build/test_uci_protocol.d build/test_perft_command.d $(coverage_deps)

build/test_engine_coverage: $(coverage_engine_objects) build/coverage/src/uci/fen.o build/coverage/tests/test_engine.o
	mkdir -p build
	$(CC) --coverage $^ -o $@ $(LDLIBS)

build/test_uci_protocol_coverage: $(coverage_engine_objects) $(filter-out build/coverage/src/uci/main.o,$(coverage_uci_objects)) build/coverage/tests/test_uci_protocol.o build/chessd_coverage
	$(CC) --coverage $(filter %.o,$^) -o $@ $(LDLIBS)

build/test_perft_command_coverage: $(coverage_engine_objects) $(filter-out build/coverage/src/uci/main.o,$(coverage_uci_objects)) build/coverage/tests/test_perft_command.o
	$(CC) --coverage $^ -o $@ $(LDLIBS) -Wl,--wrap=chess_perft -Wl,--wrap=clock_gettime

build/chessd_coverage: $(coverage_engine_objects) $(coverage_uci_objects)
	mkdir -p build
	$(CC) --coverage $^ -o $@ $(LDLIBS) $(READLINE_LIBS)

test: build/chessd build/test_engine build/test_uci_protocol build/test_perft_command
	./build/test_engine
	./build/test_uci_protocol
	./build/test_perft_command
	bash ./tests/test_post_commit_hook.sh
	bash ./tests/test_coverage_reset.sh
	python3 -m unittest discover -s tests -p test_profile.py
	python3 -m unittest discover -s tests -p test_benchmark.py
	python3 -m unittest discover -s tests -p test_tournament.py
	python3 -m unittest discover -s tests -p test_tune.py
	python3 -m unittest discover -s tests -p test_engine_arguments.py
	python3 -m unittest discover -s tests -p test_analyze.py
	python3 -m unittest discover -s tests -p test_piece_square_values.py
	@rebuild="$$( $(MAKE) --no-print-directory -n -W include/chess.h build/chessd )"; \
	for source in $(filter-out src/engine/bitmap.c,$(ENGINE)) $(UCI); do \
		printf '%s\n' "$$rebuild" | grep -Fq -- "-c $$source " || \
		{ echo "Header change did not rebuild $$source" >&2; exit 1; }; \
	done; \
	$(MAKE) --no-print-directory -n -W include/chess.h build/test_engine | \
		grep -Fq -- "tests/test_engine.c -o build/test_engine" || \
		{ echo "Header change did not rebuild engine tests" >&2; exit 1; }; \
	$(MAKE) --no-print-directory -n -W include/bitmap.h build/chessd | \
		grep -Fq -- "-c src/engine/bitmap.c " || \
		{ echo "Bitmap header change did not rebuild bitmap source" >&2; exit 1; }; \
	for target in build/test_engine build/test_perft_command; do \
		for dependency in $(OPTIONS) include/options.h; do \
			$(MAKE) --no-print-directory -n -W "$$dependency" "$$target" | \
				grep -Fq -- " -o $$target " || \
				{ echo "$$dependency change did not rebuild $$target" >&2; exit 1; }; \
		done; \
	done; \
	for target in build/test_uci_protocol build/test_perft_command build/chessd_profile; do \
		$(MAKE) --no-print-directory -n -W src/uci/polyglot_random.inc "$$target" | \
			grep -Fq -- " -o $$target " || \
			{ echo "Polyglot table change did not rebuild $$target" >&2; exit 1; }; \
	done
	printf 'uci\nisready\nposition startpos\ngo depth 1\nquit\n' | ./build/chessd | grep -q 'bestmove '

ROUNDS ?= 500
TIMECONTROL ?= 40/10
REFERENCE_ELO ?= 1550
STOCKFISH ?= /usr/games/stockfish
CUTECHESS_CLI ?= /cutechess/build/cutechess-cli
SECONDS_PER_MOVE ?=
TUNING_PARAMETER_0 ?= $(if $(TUNING_PARAMETER),$(TUNING_PARAMETER),10)

reference:
	ROUNDS=$(ROUNDS) TIMECONTROL="$(TIMECONTROL)" SECONDS_PER_MOVE="$(SECONDS_PER_MOVE)" \
		REFERENCE_ELO=$(REFERENCE_ELO) STOCKFISH="$(STOCKFISH)" \
		CUTECHESS_CLI="$(CUTECHESS_CLI)" TUNING_PARAMETER_0="$(TUNING_PARAMETER_0)" \
		./scripts/run_tournament.sh reference

clean:
	rm -f build/chessd_coverage build/test_engine build/test_engine_coverage build/test_uci_protocol build/test_uci_protocol_coverage build/test_perft_command build/test_perft_command_coverage
	rm -rf build/src build/coverage gcovr/*

realclean: clean
	rm -rf build
