CC ?= cc
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Iinclude
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
OBJ = src/main.o src/signal_manager.o src/process_manager.o src/logger.o

.PHONY: all clean test
all: watchdog worker
watchdog: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)
worker: workers/worker.o
	$(CC) $(LDFLAGS) -o $@ $< $(LDLIBS)
src/main.o: include/signal_manager.h include/process_manager.h include/logger.h
src/signal_manager.o: include/signal_manager.h
src/process_manager.o: include/process_manager.h include/signal_manager.h include/logger.h
src/logger.o: include/logger.h
test: all
	./tests/test_scenarios.sh
clean:
	rm -f $(OBJ) workers/worker.o watchdog worker watchdog.log
