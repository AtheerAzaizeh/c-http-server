#ifndef _HTTPD_H___
#define _HTTPD_H___

#include <string.h>
#include <stdio.h>

// Server control
void serve_forever(const char *port);

// Client request, filled in by analyze_http()
extern char    *method,    // "GET" or "POST"
               *uri,       // "/index.html", the part before '?'
               *qs,        // "a=1&b=2", the part after '?'
               *prot;      // "HTTP/1.1"

extern char    *payload;      // request body (POST), NUL-terminated
extern int      payload_size;

char *request_header(const char *name);   // case-insensitive lookup
int   analyze_http(char *buf, int rcvd);  // 0 on success, -1 for a malformed request

// Implemented by the application (router.c)
void route(void);

// Routing macros used inside route()
#define ROUTE_START()        if (0) {
#define ROUTE(METHOD,URI)    } else if (strcmp(URI,uri)==0&&strcmp(METHOD,method)==0) {
#define ROUTE_GET(URI)       ROUTE("GET", URI)
#define ROUTE_POST(URI)      ROUTE("POST", URI)
#define ROUTE_PREFIX_GET(P)  } else if (strncmp(P,uri,strlen(P))==0&&strcmp("GET",method)==0) {
#define ROUTE_END()          } else printf( \
                                 "HTTP/1.1 404 Not Found\r\n" \
                                 "Content-Type: text/plain\r\n" \
                                 "Connection: close\r\n\r\n" \
                                 "Not found.\r\n" \
                             );

#endif
