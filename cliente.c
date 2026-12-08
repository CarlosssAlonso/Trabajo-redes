/*

** Fichero: cliente.c
** Autores:
** Carlos Alonso Topciov Puerto DNI 70831882R
** Ignacio Blanco Díaz DNI 49838274B
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

#define PUERTO      17278   
#define TAM_BUFFER 65507
#define TIMEOUT     5       
#define REINTENTOS  3       


int  resolver_servidor(char *nombre, struct sockaddr_in *servaddr);
void clienteTCP(char *servidor, struct sockaddr_in servaddr, char *fich_ordenes);
int  conectar_tcp(struct sockaddr_in servaddr);
void clienteUDP(char *servidor, struct sockaddr_in servaddr, char *fich_ordenes);
int  construir_peticion(char *linea, char *servidor, char *peticion, int *cerrar);
int  leer_linea(int s, char *linea, int max);
void manejador_alarma(int sig);


int main(int argc, char *argv[])
{
    struct sockaddr_in servaddr;

    
    if (argc != 4) {
        fprintf(stderr, "Uso: %s <servidor> <TCP|UDP> <fichero_ordenes>\n", argv[0]);
        exit(1);
    }

  
    if (resolver_servidor(argv[1], &servaddr) == -1) {
        fprintf(stderr, "%s: no se pudo resolver %s\n", argv[0], argv[1]);
        exit(1);
    }

   
    if (strcmp(argv[2], "TCP") == 0)
        clienteTCP(argv[1], servaddr, argv[3]);
    else if (strcmp(argv[2], "UDP") == 0)
        clienteUDP(argv[1], servaddr, argv[3]);
    else {
        fprintf(stderr, "%s: el protocolo debe ser TCP o UDP\n", argv[0]);
        exit(1);
    }

    return 0;
}


int resolver_servidor(char *nombre, struct sockaddr_in *servaddr)
{
    struct addrinfo hints, *res;

   
    memset(servaddr, 0, sizeof(*servaddr));
    servaddr->sin_family = AF_INET;

  
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;


    if (getaddrinfo(nombre, NULL, &hints, &res) != 0)
        return -1;

    
    servaddr->sin_addr = ((struct sockaddr_in *) res->ai_addr)->sin_addr;

    
    freeaddrinfo(res);

    
    servaddr->sin_port = htons(PUERTO);

    return 0;
}


int conectar_tcp(struct sockaddr_in servaddr)
{
    int s;

    if ((s = socket(AF_INET, SOCK_STREAM, 0)) == -1)
        return -1;
    if (connect(s, (struct sockaddr *)&servaddr, sizeof(servaddr)) == -1) {
        close(s);
        return -1;
    }
    return s;
}


void clienteTCP(char *servidor, struct sockaddr_in servaddr, char *fich_ordenes)
{
    int s;
    struct sockaddr_in myaddr;
    socklen_t addrlen = sizeof(myaddr);
    char nombre_salida[32];
    FILE *fsal, *ford;
    char linea[TAM_BUFFER + 3];
    char peticion[TAM_BUFFER + 1];
    char cabecera[TAM_BUFFER + 1];
    char cuerpo[TAM_BUFFER + 1];
    int cerrar, conexion_rota;
    int longitud, leidos, n, r;

    if ((s = conectar_tcp(servaddr)) == -1) {
        perror("connect");
        exit(1);
    }

    if (getsockname(s, (struct sockaddr *)&myaddr, &addrlen) == -1) {
        perror("getsockname");
        exit(1);
    }


    sprintf(nombre_salida, "%u.txt", ntohs(myaddr.sin_port));
    if ((fsal = fopen(nombre_salida, "w")) == NULL) {
        perror("fopen");
        exit(1);
    }
    if ((ford = fopen(fich_ordenes, "r")) == NULL) {
        fprintf(fsal, "Error: no se puede abrir el fichero de ordenes %s\n", fich_ordenes);
        fclose(fsal);
        close(s);
        exit(1);
    }
    fprintf(fsal, "Conectado a %s (%s:%d) por TCP desde el puerto %u\n\n",
            servidor, inet_ntoa(servaddr.sin_addr), ntohs(servaddr.sin_port),
            ntohs(myaddr.sin_port));

 
    while (fgets(linea, sizeof(linea), ford) != NULL) {

      
        if (construir_peticion(linea, servidor, peticion, &cerrar) == -1)
            continue;                               
        
        if (s == -1) {
            if ((s = conectar_tcp(servaddr)) == -1) {
                fprintf(fsal, "Error: no se puede volver a conectar con el servidor\n");
                break;
            }
            addrlen = sizeof(myaddr);
            getsockname(s, (struct sockaddr *)&myaddr, &addrlen);
            fprintf(fsal, "--- Nueva conexion TCP desde el puerto %u ---\n\n",
                    ntohs(myaddr.sin_port));
        }

        fprintf(fsal, "Cliente> %s\n", linea);

        conexion_rota = 0;
        if (send(s, peticion, strlen(peticion), 0) == -1) {
            fprintf(fsal, "Error al enviar la peticion\n");
            conexion_rota = 1;
        }

        longitud = 0;
        while (!conexion_rota && (r = leer_linea(s, cabecera, sizeof(cabecera))) > 0) {
            fprintf(fsal, "%s\n", cabecera);
            if (strncmp(cabecera, "Content-Length:", 15) == 0)
                longitud = atoi(cabecera + 15);
            if (strcmp(cabecera, "Connection: close") == 0)
                cerrar = 1;
        }
        if (!conexion_rota && r == -1) {
            fprintf(fsal, "El servidor ha cerrado la conexion\n");
            conexion_rota = 1;
        }

        if (!conexion_rota) {
            fprintf(fsal, "\n");
            if (longitud < 0 || longitud > TAM_BUFFER)
            {
                fprintf(fsal, "Longitud de respuesta invalida\n");
                close(s);
                s = -1;
                continue;
            }
            leidos = 0;
            while (leidos < longitud) {
                n = recv(s, cuerpo + leidos, longitud - leidos, 0);
                if (n <= 0) {
                    fprintf(fsal, "El servidor ha cerrado antes de enviar todo el cuerpo\n");
                    conexion_rota = 1;
                    break;
                }
                leidos += n;
            }
            cuerpo[leidos] = '\0';
            fprintf(fsal, "%s\n\n", cuerpo);
        }
        fflush(fsal);

        if (cerrar || conexion_rota) {
            shutdown(s, SHUT_WR);
            close(s);
            s = -1;
            fprintf(fsal, "--- Conexion cerrada ---\n\n");
        }
    }


    if (s != -1) {
        shutdown(s, SHUT_WR);       
        close(s);
    }
    fprintf(fsal, "Fin de la comunicacion\n");
    fclose(ford);
    fclose(fsal);
}

void clienteUDP(char *servidor, struct sockaddr_in servaddr, char *fich_ordenes)
{
    int s;
    struct sockaddr_in myaddr, from;
    socklen_t addrlen = sizeof(myaddr);
    socklen_t fromlen;
    struct sigaction vec;
    char nombre_salida[32];
    FILE *fsal, *ford;
    char linea[TAM_BUFFER + 3];
    char peticion[TAM_BUFFER + 1];
    char buffer[TAM_BUFFER + 1];
    int cerrar, intento, recibido, cc;

  
    if ((s = socket(AF_INET, SOCK_DGRAM, 0)) == -1) {
        perror("socket");
        exit(1);
    }


    memset(&myaddr, 0, sizeof(myaddr));
    myaddr.sin_family = AF_INET;
    myaddr.sin_addr.s_addr = INADDR_ANY;
    myaddr.sin_port = 0;
    if (bind(s, (struct sockaddr *)&myaddr, sizeof(myaddr)) == -1) {
        perror("bind");
        exit(1);
    }


    if (getsockname(s, (struct sockaddr *)&myaddr, &addrlen) == -1) {
        perror("getsockname");
        exit(1);
    }


    memset(&vec, 0, sizeof(vec));
    vec.sa_handler = manejador_alarma;
    vec.sa_flags = 0;
    if (sigaction(SIGALRM, &vec, NULL) == -1) {
        perror("sigaction");
        exit(1);
    }

  
    sprintf(nombre_salida, "%u.txt", ntohs(myaddr.sin_port));
    if ((fsal = fopen(nombre_salida, "w")) == NULL) {
        perror("fopen");
        exit(1);
    }
    if ((ford = fopen(fich_ordenes, "r")) == NULL) {
        fprintf(fsal, "Error: no se puede abrir el fichero de ordenes %s\n", fich_ordenes);
        fclose(fsal);
        close(s);
        exit(1);
    }
    fprintf(fsal, "Cliente UDP hacia %s (%s:%d) desde el puerto %u\n\n",
            servidor, inet_ntoa(servaddr.sin_addr), ntohs(servaddr.sin_port),
            ntohs(myaddr.sin_port));

  
    while (fgets(linea, sizeof(linea), ford) != NULL) {

      
        if (construir_peticion(linea, servidor, peticion, &cerrar) == -1)
            continue;
        fprintf(fsal, "Cliente> %s\n", linea);

  
        recibido = 0;
        for (intento = 1; intento <= REINTENTOS && !recibido; intento++) {

            if (sendto(s, peticion, strlen(peticion), 0,
                       (struct sockaddr *)&servaddr, sizeof(servaddr)) == -1) {
                fprintf(fsal, "Error al enviar la peticion\n");
                break;
            }

            alarm(TIMEOUT);
            fromlen = sizeof(from);
            cc = recvfrom(s, buffer, TAM_BUFFER, 0,(struct sockaddr *)&from, &fromlen);

            if (cc == -1) {
                if (errno == EINTR) {          
                    fprintf(fsal, "Timeout: sin respuesta (intento %d de %d)\n",
                            intento, REINTENTOS);
                    continue;                  
                }
                alarm(0);
                fprintf(fsal, "Error en recvfrom\n");
                break;
            }

            alarm(0);                          
            recibido = 1;
        }

        if (!recibido) {
            fprintf(fsal, "Sin respuesta del servidor\n\n");
            fflush(fsal);
            continue;                          
        }

       
        buffer[cc] = '\0';
        fprintf(fsal, "%s\n\n", buffer);
        fflush(fsal);

   
    }

 
    fprintf(fsal, "Fin de la comunicacion\n");
    close(s);
    fclose(ford);
    fclose(fsal);
}


int construir_peticion(char *linea, char *servidor, char *peticion, int *cerrar)
{
    char metodo[TAM_BUFFER + 1];
    char ruta[TAM_BUFFER + 1];
    char flag[8];
    int n;
    int longitud;

    *cerrar = 0;


    linea[strcspn(linea, "\r\n")] = '\0';

 
    n = sscanf(linea, "%65507s %65507s %7s",metodo, ruta, flag);

    if (n < 2)
        return -1;

 
    char *connection = "";

    if (n == 3 && strcmp(flag, "k") == 0) {
        connection = "Connection: keep-alive\r\n";
    }
    else if (n == 3 && strcmp(flag, "c") == 0) {
        connection = "Connection: close\r\n";
        *cerrar = 1;
    }

   
    longitud = snprintf(peticion, TAM_BUFFER + 1,"%s %s HTTP/1.1\r\n"
                        "Host: %s\r\n"
                        "%s"
                        "\r\n",
                        metodo, ruta, servidor, connection);


    if (longitud < 0 || longitud > TAM_BUFFER)
        return -1;

    return 0;
}


int leer_linea(int s, char *linea, int max)
{
    char c;
    int i = 0;
    int n;

    while (1) {
        n = recv(s, &c, 1, 0);      
        if (n <= 0)
            return -1;             
        if (c == '\n')
            break;                 
        if (i < max - 1)
            linea[i++] = c;       
    }

    if (i > 0 && linea[i - 1] == '\r')
        i--;                        

    linea[i] = '\0';               
    return i;                       
}


void manejador_alarma(int sig)
{
    (void)sig;  
}
