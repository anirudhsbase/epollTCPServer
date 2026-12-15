/* init() loop() server_write() server_close()
 * Callbacks: processdata() newconn() removeconn()
 * Converted "[Server]...\n[idxname] " to "[]...\n" (When multiple msgs it was looking wierd like [root] [aaaa] Hello 
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <ctype.h>
#include "server.h"

typedef enum authSt{
  AUTH_NOTDONE,
  AUTH_DOING,
  AUTH_DONE,
  AUTH_NOAUTH
} authSt;

typedef enum svSt{
  SV_WRITE,
  SV_CLOSE,
  SV_NO
} svSt;

typedef enum connSt{
  C_DISCONN,
  C_CLOSE,
  C_NO
} connSt;

typedef struct Node {
  char *name;
  char *passwd;
  int idx;
  authSt auth;
  int curridx;
} Node;

char **validnames;
char **validpwds;
sconn **connections;
int num_names;
int bufferlen;

char *trimString(char *str){
  char *start = str;
  while(isspace(*start)) start++;
  str = start;

  char *end = str + strlen(str) - 1;
  while(isspace(*end)) end--;
  end++;
  *end = '\0';

  return str;
}

int isValidName(char *name){
  int flag = -1;
  for(int i=0; i<num_names; i++){
    if(!strcmp(name, validnames[i])){
      flag = i;
      break;
    }
  }
  return flag;
}

int isConnected(int idx){
  if(connections[idx] == NULL) return 0;
  if(connections[idx]->fd == -1) return 0;
  return 1;
}

connSt toserver(Node *node, char *line, char *out){
  if(!strcmp(line, "HELP")){
    sprintf(out, "[Server] Help menu\nHELP\nCLOSE\nCONNECT\nDISCONNECT\n\n");
    return C_NO;
  }
  else if(!strcmp(line, "CLOSE")){
    sprintf(out, "");
    return C_CLOSE;
  }
  else if(!strncmp(line, "CONNECT", strlen("CONNECT"))){
    char *name = (char *)malloc(50*sizeof(char));
    sscanf(line, "CONNECT %s", name);
    int idx = -1;
    if((idx = isValidName(name)) == -1){
      sprintf(out, "[Server] Invalid connection request\n");
      return C_NO;
    }
    if(!isConnected(idx)){
      sprintf(out, "[Server] Requested connection is not online\n");
      return C_NO;
    }
    node->curridx = idx;
    sprintf(out, "[Server] Connection from %s\n", node->name);
    free(name);
  }
  else sprintf(out, "[Server] %s\n", line);

  return C_NO;
}

connSt toconn(Node *node, char *line, char *out){
  if(connections[node->curridx] == NULL || connections[node->curridx]->fd == -1){
    node->curridx = -1;
    sprintf(out, "[Server] Chat disconnected\n");
    return C_DISCONN;
  }
  Node *to = (Node *)connections[node->curridx]->sconn_data;
  if(!strncmp(line, "DISCONNECT", strlen("DISCONNECT"))){
    node->curridx = -1;
    sprintf(out, "[Server] Disconnecting from %s\n", to->name);
    return C_DISCONN;
  }
  else sprintf(out, "[%s] %s\n", node->name, line);

  return C_NO;
}

svSt authdone(Node *node, char *line, char *out){
  if(node->curridx == -1){
    connSt rv = toserver(node, line, out);
    if(rv == C_NO) return SV_WRITE;
    if(rv == C_CLOSE) return SV_CLOSE;
    return SV_NO;
  }
  if(node->curridx != -1){
    connSt rv = toconn(node, line, out);
    if(rv == C_DISCONN || rv == C_NO) return SV_WRITE;
    else return SV_NO;
  }
  return SV_NO;
}

svSt authnotdone(Node *node, char *line, char *out){
  strcpy(node->name, line);
  node->idx = isValidName(node->name);
  if(node->idx == -1){
    sprintf(out, "[Server] Invalid login name\n");
    node->auth = AUTH_NOAUTH;
    return SV_CLOSE;
  }
  else{
    if(isConnected(node->idx)){
      sprintf(out, "[Server] Account already connected\n");
      node->auth = AUTH_NOAUTH;
      return SV_CLOSE;
    }
    sprintf(out, "[Server] Input password > ");
    node->auth = AUTH_DOING;
    return SV_WRITE;
  }
  return SV_NO;
}

svSt authdoing(Node *node, char *line, char *out){
  if(!strcmp(line, validpwds[node->idx])){
    fprintf(stdout, "Login by %s\n", validnames[node->idx]);
    sprintf(out, "[Server] Authentication complete\n");
    node->auth = AUTH_DONE;
    return SV_WRITE;
  }
  else{
    fprintf(stdout, "Invalid login attempt by %s\n", validnames[node->idx]);
    sprintf(out, "[Server] Wrong password\n");
    node->auth = AUTH_NOAUTH;
    node->idx = -1;
    return SV_CLOSE;
  }
  return SV_NO;
}

void copier(sconn *sc, char *out, svSt status){
  Node *node = (Node *)sc->sconn_data;
  if(node->curridx == -1){
    memcpy(sc->outbuf, out, strlen(out));
    if(status == SV_WRITE) server_write(sc);
    if(status == SV_CLOSE) server_close(sc);
  }
  else{
    memcpy(connections[node->curridx]->outbuf, out, strlen(out));
    if(status == SV_WRITE) server_write(connections[node->curridx]);
    if(status == SV_CLOSE){
      server_write(connections[node->idx]);
      server_close(sc); //Close sc only not node->idx
    }
  }
  return;
}

void processdata(sconn *sc){
  Node *node = (Node *)sc->sconn_data;
  char *rawline = strdup(sc->inbuf);
  char *line = trimString(rawline);
  char *out = (char *)malloc(bufferlen*sizeof(char));
  if(node->auth == AUTH_DONE){
//    char *out2 = (char *)malloc(bufferlen*sizeof(char));
    svSt rv = authdone(node, line, out);
    if(rv != SV_NO){
      copier(sc, out, rv);
    }
  }
  else if(node->auth == AUTH_NOTDONE){
    svSt rv = authnotdone(node, line, out);
    if(rv != SV_NO){
      copier(sc, out, rv);
    }
  }
  else if(node->auth == AUTH_DOING){
    svSt rv = authdoing(node, line, out);
    if(rv != SV_NO){
      connections[node->idx] = sc;
      copier(sc, out, rv);
    }
  }
  free(rawline);
  free(out);
  return;
}

void newconn(sconn *sc){
  Node *new = (Node *)malloc(sizeof(Node));
  new->name = (char *)malloc(50*sizeof(char));
  new->passwd = (char *)malloc(50*sizeof(char));
  new->idx = -1;
  new->curridx = -1;
  new->auth = AUTH_NOTDONE;
  sc->sconn_data = (void *)new;
  sprintf(sc->outbuf, "[Server] Input name > ");
  return;
}

void removeconn(sconn *sc){
  Node *old = (Node *)sc->sconn_data;
  if(old->idx != -1) fprintf(stdout, "Logout by %s\n", validnames[old->idx]);
  sprintf(sc->outbuf, "[Server] Closing the connection\n");
  connections[old->idx] = NULL;
  free(old->name);
  free(old->passwd);
  free(old);
  old->name = NULL;
  old->passwd = NULL;
  return;
}

int main(int argc, char *argv[]){
  signal(SIGPIPE, SIG_IGN);
  signal(SIGINT, signalHandler);
  signal(SIGTERM, signalHandler);

  if(argc != 2){
    fprintf(stdout, "Usage ./a.out <namePwdFile>\n");
    return 1;
  }
  
  char *filename = trimString(argv[1]);
  FILE *fp = fopen(filename, "r");
  int n = 0;
  fscanf(fp, "%d\n", &n);
  validnames = (char **)malloc(n*sizeof(char *));
  validpwds = (char **)malloc(n*sizeof(char *));
  connections = (sconn **)malloc(n*sizeof(sconn *));

  char *name = (char *)malloc(50*sizeof(char));
  char *pwd = (char *)malloc(50*sizeof(char));

        return 1;
    }
  int i = 0;
  while(fscanf(fp, "%s %s\n", name, pwd) != 0 && i < n){
    validnames[i] = strdup(trimString(name));
    validpwds[i] = strdup(trimString(pwd));
    connections[i] = NULL;
    i++;
  }
  num_names = n;
  bufferlen = 512;
  fprintf(stdout, "All names stored ...\n");

  init(NULL, "7777", 20, &processdata, &newconn, &removeconn);
  int rv = loop();

  return rv;
}
