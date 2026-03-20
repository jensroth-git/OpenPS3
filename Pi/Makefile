CC = gcc
CFLAGS = -Wall -Wextra -Iinclude
LDFLAGS = -lbluetooth -lpthread

SRCS = src/ps3.c src/ps3_parser.c src/ps3_l2cap.c src/ps3_spp.c
OBJS = $(SRCS:.c=.o)

all: libps3.a example

libps3.a: $(OBJS)
	ar rcs $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

example: examples/main.c libps3.a
	$(CC) $(CFLAGS) -o $@ $< -L. -lps3 $(LDFLAGS)

clean:
	rm -f $(OBJS) libps3.a example

.PHONY: all clean
