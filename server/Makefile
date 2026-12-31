#CC ?= $(CROSS_COMPILE)gcc
CFLAGS ?= -Wall  -g

#ifneq ($(CROSS_COMPILE),)
#CC = $(CROSS_COMPILE)gcc
#endif

all: aesdsocket
default: all

aesdsocket: aesdsocket.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f aesdserver *.o

.PHONY: all default clean
