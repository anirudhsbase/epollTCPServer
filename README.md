TCP Server in C using Edege-Triggered Epoll

A simple TCP server written in C using the event driven architecture of the linux epoll library
Contains server.c and server.h that controls and owns all server and epoll related data
This includes managing epoll structs, the main epoll event loop, accepting incoming connections, closing existing connections gracefully and reading and writing to the sockets using intrnal buffers
It interacts with main.c using function callbacks and its API
main.c is responsible for the application related parts
