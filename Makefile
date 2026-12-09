CC     ?= gcc
CFLAGS ?= -Wall -Wextra -O2
LDLIBS  = -lcrypt
OBJS    = main.o httpd.o router.o http_protocol.o

all: server

server: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

%.o: %.c httpd.h
	$(CC) $(CFLAGS) -c -o $@ $<

run: server
	./server 8005

test: server
	./test.sh

clean:
	rm -f *.o server

.PHONY: all run test clean
