/*
 * protocolo.h
 * -----------
 * API de "framing" (delimitacion de mensajes) sobre un socket TCP.
 *
 * Problema que resuelve:
 *   TCP es un FLUJO de bytes, no de mensajes. Un solo send() puede llegar
 *   partido en varios recv(), o varios send() pueden llegar juntos en un solo
 *   recv(). Como nuestra sesion permanece abierta (hasta "salir"), el receptor
 *   NO puede usar "leer hasta que se cierre la conexion" para saber donde
 *   termina la salida de un comando.
 *
 * Solucion (prefijo de longitud):
 *   Cada mensaje se envia como:  [ uint32 longitud en orden de red ][ datos ]
 *   El receptor lee primero 4 bytes (la longitud), y luego exactamente esa
 *   cantidad de bytes. Asi reconstruye el mensaje completo sin importar como
 *   TCP haya fragmentado el flujo.
 */
#ifndef PROTOCOLO_H
#define PROTOCOLO_H

#include <stddef.h>
#include <stdint.h>

/* Tope de sanidad: rechazamos longitudes absurdas para no reservar memoria
 * gigante si el otro extremo envia basura o bytes corruptos. El servidor
 * tambien limita a este valor la salida que acumula de un comando, para que
 * ambos extremos compartan el mismo contrato (limite simetrico).
 * Se puede sobreescribir en compilacion con -DMAX_MENSAJE=<bytes> (util para
 * probar el truncado con un limite pequeno). */
#ifndef MAX_MENSAJE
#define MAX_MENSAJE (64u * 1024u * 1024u)   /* 64 MB */
#endif

/*
 * send_all: envia EXACTAMENTE n bytes, reintentando ante envios parciales.
 *   Retorna  0 si envio todo,  -1 ante error.
 */
int send_all(int fd, const void *buf, size_t n);

/*
 * recv_all: recibe EXACTAMENTE n bytes, reintentando ante lecturas parciales.
 *   Retorna  1 si recibio todo,  0 si el otro extremo cerro la conexion,
 *           -1 ante error.
 */
int recv_all(int fd, void *buf, size_t n);

/*
 * enviar_mensaje: envia [longitud][datos] con framing de prefijo de longitud.
 *   Retorna 0 si ok, -1 ante error.
 */
int enviar_mensaje(int fd, const void *datos, uint32_t len);

/*
 * recibir_mensaje: recibe un mensaje con framing.
 *   Reserva *datos con malloc() (el llamador debe hacer free()). El buffer se
 *   termina en '\0' por conveniencia (para usarlo como cadena si aplica), pero
 *   *len indica la longitud real de los datos (que pueden contener bytes nulos).
 *   Retorna  1 si ok,  0 si la conexion se cerro,  -1 ante error.
 */
int recibir_mensaje(int fd, char **datos, uint32_t *len);

#endif /* PROTOCOLO_H */
