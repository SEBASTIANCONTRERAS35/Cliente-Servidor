/*
 * servidor.c  --  Servidor estilo "SSH" (ejecucion remota de comandos)
 * --------------------------------------------------------------------
 * Uso:   ./servidor <puerto>
 *
 * Flujo:
 *   1) Crea un socket TCP, hace bind al <puerto> y escucha (listen).
 *   2) Acepta un cliente (accept) y abre una "sesion".
 *   3) En la sesion: recibe un comando, lo EJECUTA en este host (popen),
 *      captura su salida (stdout + stderr) y se la devuelve al cliente.
 *   4) Si el comando es "salir"/"exit" o el cliente se desconecta, cierra la
 *      sesion y vuelve a aceptar al siguiente cliente.
 *
 * Decisiones de diseno:
 *   - Ejecucion con popen("<cmd> </dev/null 2>&1", "r"):
 *       * pasa por el shell => soporta opciones, comodines y pipes "gratis".
 *       * 2>&1   => captura tambien stderr (errores) ademas de stdout.
 *       * </dev/null => evita que un comando que lee de la entrada (p.ej. "cat"
 *                       sin argumentos) deje el servidor colgado para siempre.
 *   - Framing con prefijo de longitud (ver protocolo.h) => robusto host-a-host.
 */
#if defined(__linux__)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "protocolo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <netdb.h>        /* getaddrinfo, gai_strerror      */
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>    /* inet_ntop                      */

/*
 * ejecutar_comando: corre 'cmd' en el shell, captura toda su salida y la
 * devuelve en un buffer reservado con malloc (el llamador hace free()).
 *   - *out_len recibe la longitud de la salida.
 *   - Retorna NULL solo ante error de memoria.
 */
static char *ejecutar_comando(const char *cmd, uint32_t *out_len)
{
    /* Construir la cadena "(<cmd>) </dev/null 2>&1".
     * Envolvemos el comando del usuario en un subshell con parentesis para que
     * las redirecciones afecten a TODO el pipeline, no solo a su ultimo eslabon.
     * Sin los parentesis, en "echo hola | cat" el </dev/null se asociaria solo
     * a "cat", que entonces leeria de /dev/null (vacio) y romperia la tuberia.
     *   </dev/null  -> el comando no se cuelga esperando entrada (p.ej. "cat"
     *                  sin argumentos termina de inmediato).
     *   2>&1        -> capturamos tambien stderr (errores) ademas de stdout. */
    const char *envoltura = "() </dev/null 2>&1"; /* = "(" + ") </dev/null 2>&1" */
    size_t total = strlen(cmd) + strlen(envoltura) + 1;
    char *full = (char *)malloc(total);
    if (!full)
        return NULL;
    snprintf(full, total, "(%s) </dev/null 2>&1", cmd);

    FILE *fp = popen(full, "r");
    free(full);

    if (!fp) {
        /* popen fallo: devolvemos un mensaje de error como "salida". */
        const char *msg = "Error: el servidor no pudo ejecutar el comando.\n";
        size_t m = strlen(msg);
        char *b = (char *)malloc(m);
        if (!b)
            return NULL;
        memcpy(b, msg, m);
        *out_len = (uint32_t)m;
        return b;
    }

    /* Leer toda la salida en un buffer que crece con realloc (tamano
     * desconocido a priori). Limitamos la acumulacion a MAX_MENSAJE para:
     *   1) no agotar la RAM con comandos de salida (casi) infinita como "yes",
     *      "cat /dev/zero" o "find /", que dejarian al servidor inservible;
     *   2) garantizar que el mensaje nunca supere el tope que el cliente acepta
     *      (evita un cierre espurio de la sesion).
     * Reservamos un margen (256 B) para poder anexar el aviso de truncado sin
     * rebasar MAX_MENSAJE. Al truncar dejamos de leer y cerramos el pipe: el
     * proceso hijo recibe EPIPE en su siguiente write y termina (no hay cuelgue
     * para comandos normales). */
    const char *AVISO = "\n[salida truncada: supera el limite del servidor]\n";
    const size_t TOPE = MAX_MENSAJE - 256;

    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        pclose(fp);
        return NULL;
    }

    char tmp[4096];
    size_t r;
    int truncado = 0;
    while ((r = fread(tmp, 1, sizeof tmp, fp)) > 0) {
        size_t cabe = r;
        if (len + r > TOPE) {                 /* rebasariamos el tope: truncar */
            cabe = (len < TOPE) ? (TOPE - len) : 0;
            truncado = 1;
        }
        if (cabe > 0) {
            if (len + cabe > cap) {
                while (len + cabe > cap)
                    cap *= 2;
                char *nuevo = (char *)realloc(buf, cap);
                if (!nuevo) {
                    free(buf);
                    pclose(fp);
                    return NULL;
                }
                buf = nuevo;
            }
            memcpy(buf + len, tmp, cabe);
            len += cabe;
        }
        if (truncado)
            break;                            /* dejamos de leer: sin mas RAM */
    }

    pclose(fp);            /* cierra el pipe y "cosecha" al hijo (sin zombies) */

    if (truncado) {        /* anexar el aviso (cabe por el margen reservado) */
        size_t a = strlen(AVISO);
        if (len + a > cap) {
            char *nuevo = (char *)realloc(buf, len + a);
            if (nuevo) {
                buf = nuevo;
                cap = len + a;
            }
        }
        if (len + a <= cap) {
            memcpy(buf + len, AVISO, a);
            len += a;
        }
    }

    *out_len = (uint32_t)len;
    return buf;
}

/* Imprime en consola la IP del cliente conectado (solo informativo). */
static void log_cliente(const struct sockaddr *sa)
{
    char ip[INET6_ADDRSTRLEN] = "?";
    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in *s = (const struct sockaddr_in *)sa;
        inet_ntop(AF_INET, &s->sin_addr, ip, sizeof ip);
    }
    printf("[+] Cliente conectado: %s\n", ip);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <puerto>\n", argv[0]);
        return 1;
    }
    const char *puerto = argv[1];

    /* Ignorar SIGPIPE: si el cliente cierra de golpe y nosotros hacemos send(),
     * el SO enviaria SIGPIPE y mataria al servidor. Lo ignoramos y manejamos
     * el error por el valor de retorno de send(). */
    signal(SIGPIPE, SIG_IGN);

    /* Resolver la direccion local con getaddrinfo (AF_INET = sockets Internet). */
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_INET;       /* IPv4 */
    hints.ai_socktype = SOCK_STREAM;   /* TCP  */
    hints.ai_flags    = AI_PASSIVE;    /* bind a todas las interfaces (0.0.0.0) */

    int err = getaddrinfo(NULL, puerto, &hints, &res);
    if (err) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(err));
        return 1;
    }

    int sfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sfd < 0) {
        perror("socket");
        freeaddrinfo(res);
        return 1;
    }

    /* SO_REUSEADDR: permite reusar el puerto inmediatamente tras reiniciar el
     * servidor (evita "Address already in use" por el estado TIME_WAIT). */
    int yes = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);

    if (bind(sfd, res->ai_addr, res->ai_addrlen) < 0) {
        perror("bind");
        freeaddrinfo(res);
        close(sfd);
        return 1;
    }
    freeaddrinfo(res);

    if (listen(sfd, 5) < 0) {
        perror("listen");
        close(sfd);
        return 1;
    }

    printf("Servidor escuchando en el puerto %s ...\n", puerto);
    fflush(stdout);

    /* Bucle principal: atender un cliente tras otro. */
    for (;;) {
        struct sockaddr_storage cli;
        socklen_t clilen = sizeof cli;

        int cfd = accept(sfd, (struct sockaddr *)&cli, &clilen);
        if (cfd < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            continue;
        }
        log_cliente((struct sockaddr *)&cli);

        /* Sesion con este cliente: recibir comandos hasta salir/desconexion. */
        for (;;) {
            char *cmd = NULL;
            uint32_t clen = 0;

            int r = recibir_mensaje(cfd, &cmd, &clen);
            if (r <= 0) {                  /* 0 = cliente cerro, -1 = error */
                printf("[-] Cliente desconectado.\n");
                fflush(stdout);
                break;
            }

            /* Comando de salida: terminar la sesion sin responder. */
            if (strcmp(cmd, "salir") == 0 || strcmp(cmd, "exit") == 0) {
                printf("[-] Cliente solicito salir.\n");
                fflush(stdout);
                free(cmd);
                break;
            }

            printf("    Ejecutando: %s\n", cmd);
            fflush(stdout);

            uint32_t olen = 0;
            char *salida = ejecutar_comando(cmd, &olen);
            free(cmd);

            if (!salida) {                 /* error de memoria: cerrar sesion */
                break;
            }
            if (enviar_mensaje(cfd, salida, olen) < 0) {
                free(salida);
                break;                     /* fallo al enviar: cerrar sesion */
            }
            free(salida);
        }

        close(cfd);
    }

    close(sfd);
    return 0;
}
