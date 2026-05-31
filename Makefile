# Makefile -- Proyecto Cliente-Servidor SSH
#
#   make            compila 'servidor' y 'cliente'
#   make clean      borra binarios y objetos
#
# Se usa 'cc' (clang en macOS, gcc en Linux) para portabilidad.

CC      = cc
CFLAGS  = -Wall -Wextra -g -O2

all: servidor cliente

servidor: servidor.o protocolo.o
	$(CC) $(CFLAGS) -o $@ servidor.o protocolo.o

cliente: cliente.o protocolo.o
	$(CC) $(CFLAGS) -o $@ cliente.o protocolo.o

# Cada .o depende de protocolo.h (recompila si cambia la API del protocolo).
%.o: %.c protocolo.h
	$(CC) $(CFLAGS) -c $<

clean:
	rm -f servidor cliente *.o

.PHONY: all clean
