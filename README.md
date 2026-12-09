# Multi-Connection HTTP Server in C

A small web server written in C on top of POSIX sockets. It serves a login and profile web app: users register, log in, and edit a short bio. Every connection is handled by its own process created with `fork()`, so many clients are served at the same time.

## Features

- **Concurrent connections.** The parent process accepts connections and forks a child for each one. Finished children are reaped automatically (`SIGCHLD` ignored), and the parent closes its copy of every client socket.
- **HTTP/1.1 parsing.** Request line, headers (case-insensitive lookup), query string and body. The server keeps reading until the full body given by `Content-Length` has arrived, up to 64 KB, with a 10-second receive timeout.
- **Routing.** Small macros (`ROUTE_GET`, `ROUTE_POST`, `ROUTE_PREFIX_GET`) turn `route()` into a readable list of handlers. Unknown routes return `404`.
- **Static files** from `static/` with the right `Content-Type` and `Content-Length`.
- **Accounts and sessions.** Passwords are stored as salted SHA-512 hashes (`crypt`, `$6$`) and compared in constant time. Logging in creates a random 128-bit session token, sent as an `HttpOnly`, `SameSite=Lax` cookie.
- **Input safety.** Form fields are URL-decoded and length-checked, usernames are limited to letters, digits, `_` and `-` (so they are safe in file names), static file names cannot contain `..` or `/`, and user text is HTML-escaped before it is shown.
- **File-based storage** in `data/`, with `flock()` so parallel processes do not corrupt the users and sessions files.

## Routes

| Method | Path | What it does |
| --- | --- | --- |
| GET | `/` | Login and register page (or the profile if a session exists) |
| GET | `/static/<file>` | Images and other static files |
| POST | `/register` | Create an account |
| POST | `/login` | Check the password, start a session, redirect to `/profile` |
| GET | `/profile` | Show the logged-in user's profile |
| POST | `/update_profile` | Save the bio of the logged-in user |
| GET | `/logout` | End the session |

## Build and run

Linux, with `gcc`, `make` and `libcrypt` (installed by default on Ubuntu and Debian; the header is in `libcrypt-dev`).

```bash
make
./server 8005      # or: PORT=8005 ./server
```

Open http://127.0.0.1:8005.

## Tests

```bash
make test
```

`test.sh` starts the server and checks every route with `curl`: registration rules, hashed storage, wrong passwords, sessions and logout, HTML escaping, a path traversal attempt, 404s, and 50 parallel requests.

## How a request is handled

1. `serve_forever()` (httpd.c) accepts a connection and calls `fork()`.
2. The child's `respond()` reads the request, and `analyze_http()` (http_protocol.c) splits it into method, URI, query string, headers and body.
3. The child points `stdout` at the socket with `dup2()`, so `route()` (router.c) writes the response with `printf()`.
4. The child flushes, shuts the socket down and exits.

## Files

| File | Content |
| --- | --- |
| `main.c` | Reads the port and starts the server |
| `httpd.c`, `httpd.h` | Sockets, `fork()` per connection, reading requests, routing macros |
| `http_protocol.c` | HTTP request parser |
| `router.c` | The web app: pages, accounts, sessions, profiles |
| `index.html`, `profile.html` | Pages (`{username}` and `{bio}` are filled in by the server) |
| `test.sh` | Smoke test with `curl` |

## Credits

The server core (`httpd.c`, `httpd.h` and the routing macros) started from laobubu's [Pico HTTP Server in C](https://gist.github.com/laobubu/d6d0e9beb934b60b2e552c2d03e1409e), also maintained as [foxweb/pico](https://github.com/foxweb/pico). The request reading, connection handling, web app and tests are this project's own.
