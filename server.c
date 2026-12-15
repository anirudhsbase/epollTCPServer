
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include "server.h"

#define max_events 1000
#define max_conn 7500

static int lfd;
static int epfd;
static int backlog;
static int timeout = 2000;
static int shutdownflag = 0;
static int outbufferlen = 512;
static int inbufferlen = 256;

pdFunc callback_processdata;
ncFunc callback_newconn;
rcFunc callback_removeconn;

static EE eventlst[max_events];
static sconn *sclst[max_conn];
static int currconn = 0;

int init(char *address, char *port, int bl, pdFunc pd, ncFunc nc, rcFunc rc){
  int rv;
  rv = setupListener(address, port);
  if(rv == -1){
    fprintf(stderr, "> Listener setup failed\n");
    return -1;
  }
  rv = setupEpoll();
  if(rv == -1){
    fprintf(stderr, "> Epoll setup failed\n");
    return -1;
  }

  backlog = bl;

  callback_processdata = pd;
  callback_newconn = nc;
  callback_removeconn = rc;

  fprintf(stderr, "> Init complete\n");
//fprintf(stderr, "> lfd on socket %d and epfd on socket %d\n", lfd, epfd);

  return 0;
}

int loop(void){
  int rv;
  rv = listen(lfd, backlog);
  if(rv == -1){
    fprintf(stderr, "> Listen call failed for lfd\n");
    return -1;
  }

  int nfds;
  while(!shutdownflag){
    nfds = epoll_wait(epfd, eventlst, max_events, timeout);
    if(nfds == -1){
      perror("epoll_wait");
      shutdownflag = 1;
      continue;
    }

    for(int i=0; i<nfds; i++){
      sconn *sc = (sconn *)(eventlst[i].data.ptr);

      if(sc->fd == lfd){
        processAccept(sc);
        continue;
      }

      if(eventlst[i].events & (EPOLLHUP | EPOLLERR)){
        closeConn(sc);
        continue;
      }

      if(eventlst[i].events & EPOLLOUT){
        rv = senddata(sc);
        if(rv == 0){
          EE ev;
          ev.events = EPOLLIN;
          ev.data.ptr = (void *)sc;
          rv = epoll_ctl(epfd, EPOLL_CTL_MOD, sc->fd, &ev);
        }
        if(rv == -1){
          closeConn(sc);
          continue;
        }
      }

      if(eventlst[i].events & EPOLLIN){
        rv = readdata(sc);
        if(rv == -1){
          closeConn(sc);
          continue;
        }
        callback_processdata(sc);
      }

    }
  }

  shutdownServer();
  return 0;
}

void server_write(sconn *sc){
  int rv;
  EE ev;
  ev.events = EPOLLIN | EPOLLOUT;
  ev.data.ptr = (void *)sc;
  rv = epoll_ctl(epfd, EPOLL_CTL_MOD, sc->fd, &ev);
  if(rv == -1){
    perror("epoll_ctl");
    return;
  }
  return;
}

void server_close(sconn *sc){
  int rv;
  rv = senddata(sc);
  closeConn(sc);
  return;
}

void closeConn(sconn *sc){
  fprintf(stderr, "> Connection on fd %d closing\n", sc->fd);
  int rv;
  callback_removeconn(sc);
  rv = epoll_ctl(epfd, EPOLL_CTL_DEL, sc->fd, NULL);
  if(rv == -1){
    fprintf(stderr, "> Epoll delete failed\n");
    return;
  }
  rv = senddata(sc);
  shutdown(sc->fd, SHUT_RDWR);
  close(sc->fd);
  sc->fd = -1;
  free(sc->inbuf);
  free(sc->outbuf);
  free(sc);
  return;
}

void processAccept(sconn *sc){
  int rv;
  storageSockaddr remoteaddr;
  EE ev;

  while(true){
    socklen_t addrlen = sizeof(remoteaddr);
    int newfd = accept(lfd, (Sockaddr *)&remoteaddr, &addrlen);
    if(newfd == -1){
      if(errno == EAGAIN || errno == EWOULDBLOCK){
        return;
      }
      else if(errno == EBADF || errno == EINTR || errno == EINVAL || errno == ECONNABORTED){
        continue;
      }
      else{
        perror("accept");
        return;
      }
    }
    rv = fcntl(newfd, F_SETFL, O_NONBLOCK);
    if(rv == -1){
      perror("fcntl");
      continue;
    }
    void *mainip;
    if(remoteaddr.ss_family == AF_INET){
      char ip[INET_ADDRSTRLEN];
      mainip = &((inSockaddr *)&remoteaddr)->sin_addr;
      fprintf(stderr, "> Connection from %s on socket %d\n", inet_ntop(remoteaddr.ss_family, mainip, ip, INET_ADDRSTRLEN), lfd);
    }
    else{
      char ip[INET6_ADDRSTRLEN];
      mainip = &((struct sockaddr_in6 *)&remoteaddr)->sin6_addr;
      fprintf(stderr, "> Connection from %s on socket %d\n", inet_ntop(remoteaddr.ss_family, mainip, ip, INET6_ADDRSTRLEN), lfd);
    }

    sconn *sc = (sconn *)malloc(sizeof(sconn));
    memset(sc, 0, sizeof(sconn));
    sc->fd = newfd;
    sc->inbuflen = inbufferlen;
    sc->outbuflen = outbufferlen;
    sc->instart = 0;
    sc->inend = 0;
    sc->outstart = 0;
    sc->outend= 0;
    sc->inbuf = (char *)malloc(sizeof(char)*(inbufferlen+1));
    sc->outbuf = (char *)malloc(sizeof(char)*(outbufferlen+1));
    memset(sc->inbuf, 0, sc->inbuflen+1);
    memset(sc->outbuf, 0, sc->outbuflen+1);
    sclst[currconn] = sc;
    currconn++;

    callback_newconn(sc);

    ev.events = EPOLLIN | EPOLLOUT;
    ev.data.ptr = (void *)sc;
    rv = epoll_ctl(epfd, EPOLL_CTL_ADD, sc->fd, &ev);
    if(rv == -1){
      if(errno == EINVAL || errno == EEXIST || errno == EBADF) continue;
      else perror("epoll_ctl");
    }
  }

  return;
}

int setupListener(char *address, char *port){
  Addrinfo hints, *res;
  memset(&hints, 0, sizeof(Addrinfo));
  hints.ai_flags = AI_PASSIVE;
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  getaddrinfo(address, port, &hints, &res);
  int rv, flag = 0, yes = 1;
  for(Addrinfo *node = res; node != NULL; node = node->ai_next){
    lfd = socket(node->ai_family, node->ai_socktype, node->ai_protocol);
    if(lfd == -1){
      perror("socket");
      continue;
    }
    rv = fcntl(lfd, F_SETFL, O_NONBLOCK);
    if(rv == -1){
      perror("fcntl");
      continue;
    }
    rv = setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if(rv == -1){
      perror("setsockopt");
      continue;
    }
    rv = bind(lfd, node->ai_addr, node->ai_addrlen);
    if(rv == -1){
      perror("bind");
      continue;
    }
    flag = 1;
    break;
  }
  if(flag == 0){
    fprintf(stderr, "> No valid listener addresses\n");
    return -1;
  }
  freeaddrinfo(res);
  return 0;
}

int setupEpoll(void){
  int rv;
  epfd = epoll_create1(0);
  if(epfd == -1){
    perror("epoll_create1");
    return -1;
  }
  sconn *sc = (sconn *)malloc(sizeof(sconn));
  memset(sc, 0, sizeof(sconn));
  sc->fd = lfd;
  sclst[currconn] = sc;
  currconn++;
  EE lisev;
  lisev.events = EPOLLIN;
  lisev.data.ptr = sc;
  rv = epoll_ctl(epfd, EPOLL_CTL_ADD, lfd, &lisev);
  if(rv == -1){
    perror("epoll_ctl");
    if(errno == EEXIST) fprintf(stderr, "> %d already exists\n", lfd);
    if(errno == EBADF) fprintf(stderr, "> %d is a bad fd\n", lfd);
    if(errno == EINVAL) fprintf(stderr, "> %d is invalid for epoll\n", lfd);
    return -1;
  }
  return 0;
}

void signalHandler(int sig){
  if(sig == SIGINT || sig == SIGTERM){
    fprintf(stderr, "\n> Signal interrupt received\n");
    shutdownflag = 1;
  }
  return;
}

void shutdownServer(void){
  fprintf(stderr, "> Shutting down server...\n");
  for(int i=0; i<currconn; i++){
  }
  return;
}

int senddata(sconn *sc){
  int rv = send(sc->fd, sc->outbuf, sc->outbuflen, MSG_NOSIGNAL);
  if(rv == -1){
    if(errno == EAGAIN || errno == EWOULDBLOCK){
      return 1;
    }
    else return -1;
  }
  memset(sc->outbuf, 0, sc->outbuflen+1);

  return 0;
}

int readdata(sconn *sc){
  memset(sc->inbuf, 0, sc->inbuflen+1);
  int rv = recv(sc->fd, sc->inbuf, sc->inbuflen, 0);
  if(rv == -1){
    if(errno == EWOULDBLOCK || errno == EAGAIN) return 0;
    else return -1;
  }
  else if(rv == 0) return -1;
  
  sc->inbuf[rv] = '\0';
  return 0;
}
