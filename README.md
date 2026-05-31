# Proyecto Final — Cliente-Servidor "SSH" (Arquitectura Cliente-Servidor)

Cliente y servidor en **C** que ejecutan comandos de shell **remotamente** sobre
**sockets TCP/IP**, al estilo de un SSH simplificado. El cliente envía un comando,
el servidor lo ejecuta en *su* máquina y devuelve la salida.

## Archivos

| Archivo | Rol |
|---|---|
| `protocolo.h` / `protocolo.c` | Framing de mensajes (prefijo de longitud) sobre TCP |
| `servidor.c` | Acepta conexiones, ejecuta comandos (`popen`) y devuelve su salida |
| `cliente.c` | Se conecta, lee comandos del teclado y muestra la salida |
| `Makefile` | Compilación (`cc` = clang en macOS, gcc en Linux) |

## Compilación

```sh
make            # genera ./servidor y ./cliente
make clean      # borra binarios y objetos
```
Compila sin warnings con `-Wall -Wextra` en Linux y macOS.

## Uso

**En el host servidor:**
```sh
./servidor <puerto>
# ejemplo:
./servidor 5050
```

**En el host cliente:**
```sh
./cliente <dominio_o_IP> <puerto>
# ejemplos:
./cliente 127.0.0.1 5050        # prueba local
./cliente 192.168.1.20 5050     # por IP en la LAN
./cliente servidor.ejemplo.com 5050   # por nombre de dominio
```

Una vez conectado, escribe comandos como en una terminal:
```
ssh> ls -l
ssh> ps -e -o pid,comm
ssh> whoami
ssh> date
ssh> cat archivo.txt
ssh> salir          # (o exit) cierra la sesión
```

## Prueba local (un solo equipo)

Terminal 1:
```sh
./servidor 5050
```
Terminal 2:
```sh
./cliente 127.0.0.1 5050
```

## Prueba remota (dos equipos / host-a-host)

1. **Averigua la IP del host servidor:**
   - Linux:  `hostname -I`  o  `ip addr`
   - macOS:  `ipconfig getifaddr en0`  (o `ifconfig`)
2. **Abre el puerto en el firewall del host servidor:**
   - Linux (ufw):   `sudo ufw allow 5050/tcp`
   - Linux (firewalld): `sudo firewall-cmd --add-port=5050/tcp`
   - macOS: System Settings → Network → Firewall (permitir conexiones entrantes
     para el binario `servidor`), o desactivarlo temporalmente para la prueba.
3. **Arranca el servidor** en el host A:  `./servidor 5050`
4. **Conecta desde el host B:**  `./cliente <IP_de_A> 5050`

> El servidor hace `bind` a `0.0.0.0` (todas las interfaces), así que acepta
> conexiones tanto locales como remotas. Para una prueba entre redes distintas
> (a través de Internet) se necesitaría además *port forwarding* en el router/NAT;
> en la misma LAN funciona directo.

## Arquitectura y protocolo

```
  CLIENTE                                     SERVIDOR
  getaddrinfo + connect  ──── comando ───▶    accept
                                              popen("<cmd> </dev/null 2>&1")
  imprime salida         ◀─── salida ─────    captura stdout+stderr
```

**Framing (prefijo de longitud).** TCP es un flujo de bytes, no de mensajes. Para
delimitar cada mensaje se envía primero su longitud (4 bytes, `htonl`) y luego los
datos. El receptor lee 4 bytes, luego exactamente esa cantidad. Esto evita que las
respuestas se mezclen o lleguen truncadas, especialmente en la prueba remota donde
TCP fragmenta los datos.

## Decisiones de diseño

- **`popen("<cmd> </dev/null 2>&1", "r")`**:
  - pasa por el shell ⇒ soporta opciones, comodines y pipes;
  - `2>&1` captura también los errores (stderr);
  - `</dev/null` evita que un comando que lee de la entrada (p.ej. `cat` sin
    argumentos) deje el servidor colgado.
- **`SO_REUSEADDR`**: permite reiniciar el servidor sin esperar el `TIME_WAIT`.
- **`SIGPIPE` ignorada**: si el cliente cierra de golpe, el servidor no muere.
- **`getaddrinfo`** en el cliente: acepta dominio o IP indistintamente.

## Alcance (limitaciones, según el enunciado)

- No soporta comandos de **salida dinámica** (p.ej. `top`).
- No persiste cambios de **directorio** (cada comando corre en un proceso nuevo).

## Guion para la demo en Zoom

1. Mostrar `make` compilando limpio.
2. **Prueba local:** servidor en una terminal, cliente en otra; ejecutar
   `whoami`, `pwd`, `date`, `ls -l`, `ps -e -o pid,comm`, un comando inválido
   (para mostrar la captura de stderr) y `salir`.
3. **Prueba remota:** explicar el `bind` a `0.0.0.0` y conectar desde otro host
   por IP.
4. Explicar el **framing** (por qué el prefijo de longitud) y la **ejecución**
   (`popen` + `2>&1`).
```
