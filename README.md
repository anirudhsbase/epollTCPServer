# TCP Server in C using Edge-Triggered Epoll

A simple event-driven TCP server using the linux `epoll` API.
> **Work in progress** - This project is incomplete and contains known bugs.

## Overview of the architecture

- **Server and Epoll Core (`server.c`, `server.h`):**
    - Owns and manages all server and `epoll` states, including `epoll` structs, the main event loop, connection accepting, graceful connection closing, and buffered socket reads and writes.
- **Application Layer (`main.c`):**
    - Implements application-specific behavior and interacts with the server through a defined API and function callbacks.
