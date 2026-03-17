#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include <signal.h>
#include "./simpleSocketAPI.h"

#define SERVADDR "127.0.0.1"        // Adresse d'écoute
#define SERVPORT "0"                // Port d'écoute, 0 pour dynamique
#define LISTENLEN 1                 // Taille de la file d'attente
#define MAXBUFFERLEN 1024           // Taille tampon
#define MAXHOSTLEN 64
#define MAXPORTLEN 64
#define MODEDATACLIENT "PORT %d,%d,%d,%d,%d,%d"
#define MODEPASV "%*[^(](%d,%d,%d,%d,%d,%d)"

void extraitAdressePort(char * mode, char * buffer, char *adresseIP, char * portData);
void calculationPort(int port1, int port2, char * portData);

int main() {
    int ecode;                       // Code retour des fonctions
    char serverAddr[MAXHOSTLEN];     // Adresse du serveur
    char serverPort[MAXPORTLEN];     // Port du server
    int descSockRDV;                 // Descripteur de socket de rendez-vous
    int descSockCOM;                 // Descripteur de socket de communication
    struct addrinfo hints;           // Contrôle la fonction getaddrinfo
    struct addrinfo *res;            // Contient le résultat de la fonction getaddrinfo
    struct sockaddr_storage myinfo;  // Informations sur la connexion de RDV
    struct sockaddr_storage from;    // Informations sur le client connecté
    socklen_t len;                   // Variable utilisée pour stocker les 
				                     // longueurs des structures de socket
    char buffer[MAXBUFFERLEN];       // Tampon de communication entre le client et le serveur
    
    // Initialisation de la socket de RDV IPv4/TCP
    // Attend les connections
    descSockRDV = socket(AF_INET, SOCK_STREAM, 0);
    if (descSockRDV == -1) {
         perror("Erreur création socket RDV\n");
         exit(2);
    }
    // Publication de la socket au niveau du système
    // Assignation d'une adresse IP et un numéro de port
    // Mise à zéro de hints
    memset(&hints, 0, sizeof(hints));
    // Initialisation de hints
    hints.ai_flags = AI_PASSIVE;      // mode serveur, nous allons utiliser la fonction bind
    hints.ai_socktype = SOCK_STREAM;  // TCP
    hints.ai_family = AF_INET;        // seules les adresses IPv4 seront présentées par 
				                      // la fonction getaddrinfo

     // Récupération des informations du serveur
     ecode = getaddrinfo(SERVADDR, SERVPORT, &hints, &res);
     if (ecode) {
         fprintf(stderr,"getaddrinfo: %s\n", gai_strerror(ecode));
         exit(1);
     }
     // Publication de la socket
     // bind() attaches a socket to a local ip address n port number
     ecode = bind(descSockRDV, res->ai_addr, res->ai_addrlen);
     if (ecode == -1) {
         perror("Erreur liaison de la socket de RDV");
         exit(3);
     }
     // Nous n'avons plus besoin de cette liste chainée addrinfo
     freeaddrinfo(res);

     // Récuppération du nom de la machine et du numéro de port pour affichage à l'écran
     len=sizeof(struct sockaddr_storage);
     ecode=getsockname(descSockRDV, (struct sockaddr *) &myinfo, &len);
     if (ecode == -1)
     {
         perror("SERVEUR: getsockname");
         exit(4);
     }
     ecode = getnameinfo((struct sockaddr*)&myinfo, sizeof(myinfo), serverAddr,MAXHOSTLEN, 
                         serverPort, MAXPORTLEN, NI_NUMERICHOST | NI_NUMERICSERV);
     if (ecode != 0) {
             fprintf(stderr, "error in getnameinfo: %s\n", gai_strerror(ecode));
             exit(4);
     }
     printf("L'adresse d'ecoute est: %s\n", serverAddr);
     printf("Le port d'ecoute est: %s\n", serverPort);

     // Definition de la taille du tampon contenant les demandes de connexion
     // Mise en place d'une salle d'attente
     ecode = listen(descSockRDV, LISTENLEN);
     if (ecode == -1) {
         perror("Erreur initialisation buffer d'écoute");
         exit(5);
     }

    // --- BOUCLE PRINCIPALE ---
    while (true) {
        len = sizeof(struct sockaddr_storage);
     // Attente connexion du client
     // Lorsque demande de connexion, creation d'une socket de communication avec le client
     // Control connection (client to/from proxy) --> ftp commands and replies
     descSockCOM = accept(descSockRDV, (struct sockaddr *) &from, &len);
     if (descSockCOM == -1){
         perror("Erreur accept\n");
         exit(6);
     }

        pid_t pid = fork();
        if (pid < 0) { perror("Erreur fork"); close(descSockCOM); continue; }

        if (pid == 0) { 
            // --- Processus enfant ---
            close(descSockRDV);

            char username[128], servername[128];
            int descSockServeur;

            // 1. Welcome client
            sprintf(buffer, "220 Welcome to Proxy FTP\r\n");
            write(descSockCOM, buffer, strlen(buffer));

            // 2. USER command
            ecode = read(descSockCOM, buffer, MAXBUFFERLEN - 1);
            if (ecode <= 0) exit(0);
            buffer[ecode] = '\0';
            if (sscanf(buffer, "USER %[^@]@%s", username, servername) != 2) exit(0);
            servername[strcspn(servername, "\r\n")] = 0;

            // 3. Connect to real server
            if (connect2Server(servername, "21", &descSockServeur) == -1) exit(3);
            read(descSockServeur, buffer, MAXBUFFERLEN - 1);

            // 4. Forward USER (login only)
            sprintf(buffer, "USER %s\r\n", username);
            write(descSockServeur, buffer, strlen(buffer));
            ecode = read(descSockServeur, buffer, MAXBUFFERLEN - 1);
            write(descSockCOM, buffer, ecode);

            // 5. PASS command
            ecode = read(descSockCOM, buffer, MAXBUFFERLEN - 1);
            if (ecode <= 0) exit(0);
            buffer[ecode] = '\0';
            if (strstr(buffer, "\r\n") == NULL) strcat(buffer, "\r\n");
            write(descSockServeur, buffer, strlen(buffer));
            ecode = read(descSockServeur, buffer, MAXBUFFERLEN - 1);
            write(descSockCOM, buffer, ecode);

            // --- VARIABLES ÉTAT FTP ---
            bool dataReady = false;
            char clientDataIP[16] = {0}, clientDataPort[8] = {0};
            char serverDataIP[16] = {0}, serverDataPort[8] = {0};

            // --- BOUCLE RELAIS COMMANDE ---
            while (true) {
                ecode = read(descSockCOM, buffer, MAXBUFFERLEN - 1);
                if (ecode <= 0) break;
                buffer[ecode] = '\0';

                if (strncmp(buffer, "QUIT", 4) == 0) {
                    write(descSockServeur, buffer, strlen(buffer));
                    break;
                }
                else if (strncmp(buffer, "PORT", 4) == 0) {
                    // --- ACTIVE → PASV BRIDGE ---
                    extraitAdressePort(MODEDATACLIENT, buffer, clientDataIP, clientDataPort);

                    // Demande PASV au serveur
                    write(descSockServeur, "PASV\r\n", 6);
                    ecode = read(descSockServeur, buffer, MAXBUFFERLEN - 1);
                    buffer[ecode] = '\0';

                    // Extraire IP & PORT serveur
                    extraitAdressePort(MODEPASV, buffer, serverDataIP, serverDataPort);

                    // Réponse au client
                    write(descSockCOM, "200 PORT command successful\r\n", 30);

                    dataReady = true;
                    continue;
                }
                else if (strncmp(buffer, "LIST", 4) == 0 ||
                         strncmp(buffer, "NLST", 4) == 0 ||
                         strncmp(buffer, "RETR", 4) == 0) {
                    if (!dataReady) {
                        write(descSockCOM, "425 Use PORT first.\r\n", 22);
                        continue;
                    }

                    int sockDataCli, sockDataServ;

                    if (connect2Server(serverDataIP, serverDataPort, &sockDataServ) != 0 ||
                        connect2Server(clientDataIP, clientDataPort, &sockDataCli) != 0) {
                        write(descSockCOM, "425 Can't open data connection\r\n", 33);
                        dataReady = false;
                        continue;
                    }

                    // Envoi commande au serveur
                    write(descSockServeur, buffer, strlen(buffer));

                    // Relayer 150
                    ecode = read(descSockServeur, buffer, MAXBUFFERLEN - 1);
                    write(descSockCOM, buffer, ecode);

                    // Transfert DATA
                    int nbRead;
                    while ((nbRead = read(sockDataServ, buffer, MAXBUFFERLEN)) > 0) {
                        write(sockDataCli, buffer, nbRead);
                    }

                    close(sockDataServ);
                    close(sockDataCli);

                    // Relayer 226
                    ecode = read(descSockServeur, buffer, MAXBUFFERLEN - 1);
                    write(descSockCOM, buffer, ecode);

                    dataReady = false;
                }
                else {
                    // Commandes standard : juste relayer
                    write(descSockServeur, buffer, strlen(buffer));
                    ecode = read(descSockServeur, buffer, MAXBUFFERLEN - 1);
                    write(descSockCOM, buffer, ecode);
                }
            }

            close(descSockServeur);
            close(descSockCOM);
            exit(0);
        } else {
            // --- Processus parent ---
            close(descSockCOM);
        }
    }

    close(descSockRDV);
    return 0;
}

void extraitAdressePort(char * mode, char * buffer, char *adresseIP, char * portData) {
    int ipPort[6];
    sscanf(buffer, mode, &ipPort[0], &ipPort[1], &ipPort[2],
                        &ipPort[3], &ipPort[4], &ipPort[5]);
    sprintf(adresseIP, "%d.%d.%d.%d", ipPort[0], ipPort[1], ipPort[2], ipPort[3]);
    calculationPort(ipPort[4], ipPort[5], portData);
}

void calculationPort(int port1, int port2, char * portData) {
    int numPort = port1 * 256 + port2;
    sprintf(portData, "%d", numPort);
}
