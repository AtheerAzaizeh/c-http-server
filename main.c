#include <stdlib.h>
#include "httpd.h"

// Usage: ./server [port]   (default: $PORT, then 8005)
int main(int argc, char **argv)
{
    const char *port = argc > 1 ? argv[1] : getenv("PORT");
    serve_forever(port && *port ? port : "8005");
    return 0;
}
