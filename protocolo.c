/*
 * protocolo.c
 * -----------
 * Implementacion del framing de mensajes sobre TCP (ver protocolo.h).
 */
#if defined(__linux__)
#  define _POSIX_C_SOURCE 200809L   /* expone funciones POSIX en glibc */
#endif

#include "protocolo.h"

#include <stdlib.h>      /* malloc, free            */
#include <unistd.h>      /* (descriptores)          */
#include <errno.h>       /* errno, EINTR            */
#include <sys/socket.h>  /* send, recv              */
#include <arpa/inet.h>   /* htonl, ntohl            */

int send_all(int fd, const void *buf, size_t n)
{
    const char *p = (const char *)buf;
    size_t enviados = 0;

    while (enviados < n) {
        ssize_t r = send(fd, p + enviados, n - enviados, 0);
        if (r < 0) {
            if (errno == EINTR)   /* interrumpido por una senal: reintentar */
                continue;
            return -1;            /* error real */
        }
        enviados += (size_t)r;    /* send() pudo enviar MENOS de lo pedido */
    }
    return 0;
}

int recv_all(int fd, void *buf, size_t n)
{
    char *p = (char *)buf;
    size_t recibidos = 0;

    while (recibidos < n) {
        ssize_t r = recv(fd, p + recibidos, n - recibidos, 0);
        if (r < 0) {
            if (errno == EINTR)   /* interrumpido por una senal: reintentar */
                continue;
            return -1;            /* error real */
        }
        if (r == 0)               /* recv()==0 => el otro extremo cerro */
            return 0;
        recibidos += (size_t)r;   /* recv() pudo entregar MENOS de lo pedido */
    }
    return 1;
}

int enviar_mensaje(int fd, const void *datos, uint32_t len)
{
    /* La longitud viaja en "orden de red" (big-endian) para que cliente y
     * servidor se entiendan aunque tengan arquitecturas (endianness) distintas. */
    uint32_t len_red = htonl(len);

    if (send_all(fd, &len_red, sizeof len_red) < 0)
        return -1;
    if (len > 0 && send_all(fd, datos, len) < 0)
        return -1;
    return 0;
}

int recibir_mensaje(int fd, char **datos, uint32_t *len)
{
    uint32_t len_red;

    /* 1) Leer la cabecera de 4 bytes con la longitud. */
    int r = recv_all(fd, &len_red, sizeof len_red);
    if (r <= 0)
        return r;                     /* 0 = cerrada, -1 = error */

    uint32_t n = ntohl(len_red);
    if (n > MAX_MENSAJE)              /* proteccion contra longitudes absurdas */
        return -1;

    /* 2) Reservar n+1 (el +1 es para el terminador '\0' de conveniencia). */
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf)
        return -1;

    /* 3) Leer exactamente n bytes de datos. */
    if (n > 0) {
        r = recv_all(fd, buf, n);
        if (r <= 0) {
            free(buf);
            return r;                 /* propaga 0 (cerrada) o -1 (error) */
        }
    }

    buf[n] = '\0';
    *datos = buf;
    *len   = n;
    return 1;
}
