#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct { char *name, *value; } header_t;
static header_t reqhdr[17] = { {"\0", "\0"} };

char    *method,    // "GET" or "POST"
        *uri,       // "/index.html" things before '?'
        *qs,        // "a=1&b=2"     things after  '?'
        *prot;      // "HTTP/1.1"

char    *payload;     // for POST
int      payload_size;



// get request header
char *request_header(const char* name)
{
    header_t *h = reqhdr;
    while(h->name) {
        if (strcmp(h->name, name) == 0) return h->value;
        h++;
    }
    return NULL;
}
void analyze_http(char *buf, int rcvd) {
    buf[rcvd] = '\0';
    method = strtok(buf, " \t\r\n");
    uri = strtok(NULL, " \t");
    prot = strtok(NULL, " \t\r\n");

    fprintf(stderr, "[Request] %s %s\n", method, uri);
    
    if ((qs = strchr(uri, '?')))
        *qs++ = '\0';
    else
        qs = uri - 1;

    header_t *h = reqhdr;
    char *k, *v;
    while (h < reqhdr + 16) {
        k = strtok(NULL, "\r\n: \t");
        if (!k) break;
        v = strtok(NULL, "\r\n");
        while (*v == ' ') v++;
        h->name = k;
        h->value = v;
        h++;
    }
    
    char *t2 = request_header("Content-Length");
    payload_size = t2 ? atoi(t2) : 0;
    payload = payload_size > 0 ? buf + (rcvd - payload_size) : NULL;
}