#include "httpd.h"
#include <stdlib.h>
#include <strings.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <signal.h>

#define REQUEST_MAX 65536   // largest request accepted (headers + body)
#define RECV_TIMEOUT 10     // seconds a client may take to send its request

static int listenfd;
static void start_server(const char *port);
static void respond(int clientfd);

void serve_forever(const char *port)
{
    struct sockaddr_in clientaddr;
    socklen_t addrlen;

    printf(
            "Server started %shttp://127.0.0.1:%s%s\n",
            "\033[92m", port, "\033[0m"
            );
    // Flush now: a forked child inherits unflushed output and would send it to its client
    fflush(stdout);

    start_server(port);

    // Ignore SIGCHLD to avoid zombie processes
    signal(SIGCHLD, SIG_IGN);

    // ACCEPT connections: one child process per connection
    while (1)
    {
        addrlen = sizeof(clientaddr);
        int clientfd = accept(listenfd, (struct sockaddr *) &clientaddr, &addrlen);
        if (clientfd < 0)
        {
            perror("accept() error");
            continue;
        }

        pid_t pid = fork();
        if (pid == 0)
        {
            close(listenfd);
            respond(clientfd);
            exit(0);
        }
        if (pid < 0)
            perror("fork() error");

        // The child owns the connection; the parent closes its copy so it does not leak
        close(clientfd);
    }
}

//start server
static void start_server(const char *port)
{
    struct addrinfo hints, *res, *p;

    // getaddrinfo for host
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(NULL, port, &hints, &res) != 0)
    {
        perror("getaddrinfo() error");
        exit(1);
    }
    // socket and bind
    for (p = res; p != NULL; p = p->ai_next)
    {
        int option = 1;
        listenfd = socket(p->ai_family, p->ai_socktype, 0);
        if (listenfd == -1) continue;
        setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &option, sizeof(option));
        if (bind(listenfd, p->ai_addr, p->ai_addrlen) == 0) break;
        close(listenfd);
    }
    if (p == NULL)
    {
        perror("socket() or bind()");
        exit(1);
    }

    freeaddrinfo(res);

    // listen for incoming connections
    if (listen(listenfd, SOMAXCONN) != 0)
    {
        perror("listen() error");
        exit(1);
    }
}

// Value of the Content-Length header between start and end (0 if absent)
static long header_content_length(const char *start, const char *end)
{
    for (const char *p = start; p && p < end; )
    {
        if (strncasecmp(p, "Content-Length:", 15) == 0)
        {
            long v = strtol(p + 15, NULL, 10);
            return v > 0 ? v : 0;
        }
        p = strstr(p, "\r\n");
        if (p) p += 2;
    }
    return 0;
}

//client connection
static void respond(int clientfd)
{
    char *buf = malloc(REQUEST_MAX + 1);
    if (!buf)
    {
        close(clientfd);
        return;
    }

    struct timeval tv = { RECV_TIMEOUT, 0 };
    setsockopt(clientfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    // Read until the headers and the whole body (Content-Length) have arrived
    int total = 0;
    long expected = -1;
    while (total < REQUEST_MAX)
    {
        int n = recv(clientfd, buf + total, REQUEST_MAX - total, 0);
        if (n <= 0) break;
        total += n;
        buf[total] = '\0';

        if (expected < 0)
        {
            char *end = strstr(buf, "\r\n\r\n");
            if (end) expected = (end - buf) + 4 + header_content_length(buf, end);
        }
        if (expected >= 0 && total >= expected) break;
    }
    buf[total] = '\0';

    if (total == 0)
    {
        fprintf(stderr, "Client disconnected without sending a request.\n");
    }
    else if (analyze_http(buf, total) != 0)
    {
        const char *bad = "HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\nBad request.\r\n";
        send(clientfd, bad, strlen(bad), 0);
    }
    else
    {
        // bind clientfd to stdout, making it easier to write
        dup2(clientfd, STDOUT_FILENO);
        close(clientfd);

        // call router
        route();

        // tidy up
        fflush(stdout);
        shutdown(STDOUT_FILENO, SHUT_WR);
        close(STDOUT_FILENO);
        free(buf);
        return;
    }

    shutdown(clientfd, SHUT_RDWR);
    close(clientfd);
    free(buf);
}
