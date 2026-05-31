/*
 * cliente.c  --  Cliente estilo "SSH" (terminal remota)
 * -----------------------------------------------------
 * Uso:   ./cliente <host_o_ip> <puerto>
 *
 * Flujo:
 *   1) Resuelve <host_o_ip> (dominio o IP) y se conecta por TCP al servidor.
 *   2) Bucle (REPL): lee una linea del teclado, la envia como comando al
 *      servidor, recibe la salida y la imprime.
 *   3) Con "salir" o "exit" (o Ctrl-D / EOF) se desconecta.
 *
 * El cliente NO ejecuta nada localmente: solo envia texto y muestra resultados.
 */
#if defined(__linux__)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "protocolo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netdb.h>        /* getaddrinfo, gai_strerror */
#include <sys/types.h>
#include <sys/socket.h>

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Uso: %s <host_o_ip> <puerto>\n", argv[0]);
        return 1;
    }
    const char *host   = argv[1];
    const char *puerto = argv[2];

    /* Resolver el destino. getaddrinfo acepta tanto un dominio (p.ej.
     * "ejemplo.com") como una IP literal (p.ej. "192.168.1.20"). */
    struct addrinfo hints, *res, *rp;
    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_INET;       /* IPv4 */
    hints.ai_socktype = SOCK_STREAM;   /* TCP  */

    int err = getaddrinfo(host, puerto, &hints, &res);
    if (err) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(err));
        return 1;
    }

    /* Intentar conectar con cada direccion devuelta hasta que una funcione. */
    int sfd = -1;
    for (rp = res; rp != NULL; rp = rp->ai_next) {
        sfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sfd < 0)
            continue;
        if (connect(sfd, rp->ai_addr, rp->ai_addrlen) == 0)
            break;             /* conexion exitosa */
        close(sfd);
        sfd = -1;
    }
    freeaddrinfo(res);

    if (sfd < 0) {
        fprintf(stderr, "No se pudo conectar a %s:%s\n", host, puerto);
        return 1;
    }

    printf("Conectado a %s:%s. Escribe comandos ('salir' o 'exit' para terminar).\n",
           host, puerto);

    char linea[4096];
    for (;;) {
        printf("ssh> ");
        fflush(stdout);

        if (!fgets(linea, sizeof linea, stdin)) {
            /* EOF (Ctrl-D): avisar al servidor y salir. */
            enviar_mensaje(sfd, "salir", 5);
            break;
        }

        /* Quitar el salto de linea final que deja fgets. */
        size_t n = strlen(linea);
        if (n > 0 && linea[n - 1] == '\n')
            linea[--n] = '\0';

        if (n == 0)               /* linea vacia: no enviar nada */
            continue;

        /* Enviar el comando al servidor. */
        if (enviar_mensaje(sfd, linea, (uint32_t)n) < 0) {
            perror("enviar");
            break;
        }

        /* Si es comando de salida, no esperamos respuesta. */
        if (strcmp(linea, "salir") == 0 || strcmp(linea, "exit") == 0)
            break;

        /* Recibir e imprimir la salida del comando. */
        char *salida = NULL;
        uint32_t olen = 0;
        int r = recibir_mensaje(sfd, &salida, &olen);
        if (r == 0) {                 /* el servidor cerro la conexion */
            fprintf(stderr, "\nEl servidor cerro la conexion.\n");
            break;
        }
        if (r < 0) {                  /* error de E/S o de protocolo */
            fprintf(stderr, "\nError de comunicacion con el servidor.\n");
            break;
        }
        fwrite(salida, 1, olen, stdout);
        free(salida);
    }

    close(sfd);
    printf("Desconectado.\n");
    return 0;
}
