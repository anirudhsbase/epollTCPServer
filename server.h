
#include <netinet/in.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/epoll.h>

typedef struct addrinfo Addrinfo;
typedef struct sockaddr Sockaddr;
typedef struct sockaddr_in inSockaddr;
typedef struct sockaddr_storage storageSockaddr;
typedef struct in_addr inAddr;
typedef struct epoll_event EE;

typedef struct sconn {
  int fd; 
  int inbuflen;
  int outbuflen;
  char *inbuf;
  int instart;
  int inend;
  char *outbuf;
  int outstart;
  int outend;
  void *sconn_data;
} sconn;

typedef void (*pdFunc)(sconn *);
typedef void (*ncFunc)(sconn *);
typedef void (*rcFunc)(sconn *);

int init(char *, char *, int, void (*)(sconn *), void (*)(sconn *), void (*)(sconn *));
int loop(void);
void server_write(sconn *);
void server_close(sconn *);
void closeConn(sconn *);
void processAccept(sconn *);
int setupListener(char *, char *);
int setupEpoll(void);
void signalHandler(int);
void shutdownServer(void);
int senddata(sconn *);
int readdata(sconn *);
