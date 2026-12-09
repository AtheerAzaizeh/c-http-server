#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include "httpd.h"

#define MAX_HEADERS 32

typedef struct { char *name, *value; } header_t;
static header_t reqhdr[MAX_HEADERS + 1];   // the last entry stays {NULL, NULL}

char    *method,    // "GET" or "POST"
        *uri,       // "/index.html" things before '?'
        *qs,        // "a=1&b=2"     things after  '?'
        *prot;      // "HTTP/1.1"

char    *payload;     // for POST
int      payload_size;

// get request header (header names are case-insensitive)
char *request_header(const char *name)
{
    for (header_t *h = reqhdr; h->name; h++)
        if (strcasecmp(h->name, name) == 0) return h->value;
    return NULL;
}

// Parse the request in buf. buf holds rcvd bytes and is NUL-terminated.
int analyze_http(char *buf, int rcvd)
{
    memset(reqhdr, 0, sizeof(reqhdr));
    method = uri = qs = prot = NULL;
    payload = NULL;
    payload_size = 0;

    // Headers end at the first blank line; the body follows it
    char *body = strstr(buf, "\r\n\r\n");
    if (!body) return -1;
    *body = '\0';
    body += 4;

    // Request line: METHOD URI PROTOCOL
    char *line = buf;
    char *next = strstr(line, "\r\n");
    if (next) { *next = '\0'; next += 2; }

    char *save = NULL;
    method = strtok_r(line, " ", &save);
    uri    = strtok_r(NULL, " ", &save);
    prot   = strtok_r(NULL, " ", &save);
    if (!method || !uri || !prot) return -1;

    fprintf(stderr, "[Request] %s %s\n", method, uri);

    if ((qs = strchr(uri, '?')))
        *qs++ = '\0';
    else
        qs = uri + strlen(uri);   // empty query string

    // Header lines: "Name: value"
    int n = 0;
    for (line = next; line && *line && n < MAX_HEADERS; line = next) {
        next = strstr(line, "\r\n");
        if (next) { *next = '\0'; next += 2; }

        char *colon = strchr(line, ':');
        if (!colon) continue;
        *colon = '\0';
        char *value = colon + 1;
        while (*value == ' ' || *value == '\t') value++;
        reqhdr[n].name = line;
        reqhdr[n].value = value;
        n++;
    }

    // Body: trust Content-Length only as far as the bytes actually received
    char *cl = request_header("Content-Length");
    long len = cl ? strtol(cl, NULL, 10) : 0;
    long received = (buf + rcvd) - body;
    if (len < 0) len = 0;
    if (len > received) len = received;

    payload = body;
    payload_size = (int)len;
    payload[payload_size] = '\0';
    return 0;
}
