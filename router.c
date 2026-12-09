#include "httpd.h"
#include <crypt.h>
#include <ctype.h>
#include <fcntl.h>
#include <stdlib.h>
#include <strings.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>

#define DATA_DIR       "data"
#define USERS_FILE     DATA_DIR "/users.txt"      // username:password-hash
#define SESSIONS_FILE  DATA_DIR "/sessions.txt"   // token:username
#define NAME_MAX_LEN   32
#define PASS_MIN_LEN   6
#define PASS_MAX_LEN   64
#define BIO_MAX_LEN    500
#define TOKEN_LEN      32                         // hex characters

/* ------------------------------------------------------------------ */
/* Responses                                                           */
/* ------------------------------------------------------------------ */

static void send_text(const char *status, const char *text)
{
    printf("HTTP/1.1 %s\r\nContent-Type: text/plain; charset=utf-8\r\n"
           "Connection: close\r\n\r\n%s", status, text);
}

// extra_headers: "" or complete header lines ending in \r\n
static void redirect(const char *location, const char *extra_headers)
{
    printf("HTTP/1.1 303 See Other\r\nLocation: %s\r\n%sContent-Length: 0\r\n"
           "Connection: close\r\n\r\n", location, extra_headers);
}

// Show a message in the browser, then go to location. message is always a fixed string.
static void alert_and_go(const char *status, const char *message, const char *location)
{
    printf("HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n",
           status);
    printf("<script>alert('%s'); window.location.href = '%s';</script>", message, location);
}

static const char *content_type(const char *path)
{
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (!strcasecmp(ext, ".html")) return "text/html; charset=utf-8";
    if (!strcasecmp(ext, ".css"))  return "text/css";
    if (!strcasecmp(ext, ".js"))   return "text/javascript";
    if (!strcasecmp(ext, ".png"))  return "image/png";
    if (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")) return "image/jpeg";
    if (!strcasecmp(ext, ".ico"))  return "image/x-icon";
    return "application/octet-stream";
}

static void send_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        send_text("404 Not Found", "Not found.\r\n");
        return;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);

    printf("HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\n"
           "Connection: close\r\n\r\n", content_type(path), size);

    char buffer[4096];
    size_t n;
    while ((n = fread(buffer, 1, sizeof(buffer), file)) > 0)
        fwrite(buffer, 1, n, stdout);
    fclose(file);
}

// Print text inside HTML so that user input cannot inject markup or scripts
static void print_escaped(const char *s)
{
    for (; *s; s++) {
        switch (*s) {
        case '&':  fputs("&amp;", stdout);  break;
        case '<':  fputs("&lt;", stdout);   break;
        case '>':  fputs("&gt;", stdout);   break;
        case '"':  fputs("&quot;", stdout); break;
        case '\'': fputs("&#39;", stdout);  break;
        default:   putchar(*s);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Input                                                               */
/* ------------------------------------------------------------------ */

// Decode application/x-www-form-urlencoded text in place ('+' is a space, %XX a byte)
static void url_decode(char *s)
{
    char *out = s;
    for (; *s; s++, out++) {
        if (*s == '+') {
            *out = ' ';
        } else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char hex[3] = { s[1], s[2], '\0' };
            *out = (char)strtol(hex, NULL, 16);
            s += 2;
        } else {
            *out = *s;
        }
    }
    *out = '\0';
}

// Copy the decoded value of field `name` from a form body ("a=1&b=2").
// Returns 1 if found, 0 if missing, -1 if longer than the buffer.
static int form_field(const char *body, const char *name, char *out, size_t size)
{
    if (!body) return 0;
    size_t name_len = strlen(name);
    for (const char *p = body; *p; ) {
        const char *end = strchr(p, '&');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > name_len && strncmp(p, name, name_len) == 0 && p[name_len] == '=') {
            size_t value_len = len - name_len - 1;
            if (value_len >= size) return -1;
            memcpy(out, p + name_len + 1, value_len);
            out[value_len] = '\0';
            url_decode(out);
            return 1;
        }
        if (!end) break;
        p = end + 1;
    }
    return 0;
}

// 1-32 letters, digits, '_' or '-': safe to use in file names
static int valid_username(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n > NAME_MAX_LEN) return 0;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-') return 0;
    return 1;
}

// A file name inside static/: no path separators, no "..", no hidden files
static int valid_static_name(const char *s)
{
    if (!*s || *s == '.' || strlen(s) > 64 || strstr(s, "..")) return 0;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-' && *s != '.') return 0;
    return 1;
}

static int valid_token(const char *s)
{
    if (strlen(s) != TOKEN_LEN) return 0;
    for (; *s; s++)
        if (!isxdigit((unsigned char)*s)) return 0;
    return 1;
}

// Value of a cookie from the Cookie header
static int cookie_value(const char *name, char *out, size_t size)
{
    const char *p = request_header("Cookie");
    size_t n = strlen(name);
    while (p && *p) {
        while (*p == ' ' || *p == ';') p++;
        if (strncmp(p, name, n) == 0 && p[n] == '=') {
            p += n + 1;
            size_t len = strcspn(p, ";");
            if (len >= size) return 0;
            memcpy(out, p, len);
            out[len] = '\0';
            return 1;
        }
        p = strchr(p, ';');
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Passwords and sessions                                              */
/* ------------------------------------------------------------------ */

static int random_bytes(unsigned char *out, size_t n)
{
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return 0;
    size_t got = fread(out, 1, n, f);
    fclose(f);
    return got == n;
}

// SHA-512 crypt ("$6$salt$hash") with a random 16-character salt
static int hash_password(const char *password, char *out, size_t size)
{
    static const char alphabet[] =
        "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    unsigned char raw[16];
    char salt[3 + 16 + 2] = "$6$";
    if (!random_bytes(raw, sizeof(raw))) return 0;
    for (size_t i = 0; i < sizeof(raw); i++) salt[3 + i] = alphabet[raw[i] % 64];
    salt[19] = '$';
    salt[20] = '\0';

    const char *hash = crypt(password, salt);
    if (!hash || hash[0] == '*' || strlen(hash) >= size) return 0;
    strcpy(out, hash);
    return 1;
}

// Compare without stopping at the first difference
static int equal_constant_time(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    unsigned char diff = (unsigned char)(la != lb);
    for (size_t i = 0; i < la && i < lb; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

static int check_password(const char *password, const char *stored_hash)
{
    const char *hash = crypt(password, stored_hash);
    return hash && equal_constant_time(hash, stored_hash);
}

// Find "key:value" in a line-based file. Returns 1 and copies value if found.
static int lookup(const char *path, const char *key, char *value, size_t size)
{
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    char line[256];
    size_t key_len = strlen(key);
    int found = 0;
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\n")] = '\0';
        if (strncmp(line, key, key_len) == 0 && line[key_len] == ':') {
            if (strlen(line + key_len + 1) < size) {
                strcpy(value, line + key_len + 1);
                found = 1;
            }
            break;
        }
    }
    fclose(file);
    return found;
}

// Add a user under an exclusive lock. 1 = added, 0 = name taken, -1 = error.
static int add_user(const char *username, const char *hash)
{
    int fd = open(USERS_FILE, O_RDWR | O_CREAT, 0600);
    if (fd < 0) return -1;
    flock(fd, LOCK_EX);
    FILE *file = fdopen(fd, "r+");
    if (!file) { close(fd); return -1; }

    char line[256];
    size_t name_len = strlen(username);
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, username, name_len) == 0 && line[name_len] == ':') {
            fclose(file);   // also releases the lock
            return 0;
        }
    }
    fseek(file, 0, SEEK_END);
    fprintf(file, "%s:%s\n", username, hash);
    fclose(file);
    return 1;
}

static int create_session(const char *username, char *token)
{
    unsigned char raw[TOKEN_LEN / 2];
    if (!random_bytes(raw, sizeof(raw))) return 0;
    for (size_t i = 0; i < sizeof(raw); i++) sprintf(token + 2 * i, "%02x", raw[i]);

    int fd = open(SESSIONS_FILE, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0) return 0;
    flock(fd, LOCK_EX);
    dprintf(fd, "%s:%s\n", token, username);
    close(fd);
    return 1;
}

// The logged-in user, taken from the session cookie
static int session_user(char *username, size_t size, char *token_out)
{
    char token[TOKEN_LEN + 1];
    if (!cookie_value("session", token, sizeof(token)) || !valid_token(token)) return 0;
    if (!lookup(SESSIONS_FILE, token, username, size)) return 0;
    if (token_out) strcpy(token_out, token);
    return 1;
}

static void delete_session(const char *token)
{
    int fd = open(SESSIONS_FILE, O_RDWR);
    if (fd < 0) return;
    flock(fd, LOCK_EX);
    FILE *file = fdopen(fd, "r+");
    if (!file) { close(fd); return; }

    // Keep every line except the one for this token
    char kept[64 * 1024] = "";
    size_t used = 0;
    char line[256];
    size_t token_len = strlen(token);
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, token, token_len) == 0 && line[token_len] == ':') continue;
        size_t len = strlen(line);
        if (used + len < sizeof(kept)) {
            memcpy(kept + used, line, len);
            used += len;
        }
    }
    rewind(file);
    fwrite(kept, 1, used, file);
    fflush(file);
    if (ftruncate(fd, (off_t)used) != 0) perror("ftruncate");
    fclose(file);
}

/* ------------------------------------------------------------------ */
/* Profile data                                                        */
/* ------------------------------------------------------------------ */

static void read_bio(const char *username, char *bio, size_t size)
{
    char path[64];
    snprintf(path, sizeof(path), DATA_DIR "/%s.bio", username);
    bio[0] = '\0';
    FILE *file = fopen(path, "r");
    if (!file) return;
    size_t n = fread(bio, 1, size - 1, file);
    bio[n] = '\0';
    fclose(file);
}

static int write_bio(const char *username, const char *bio)
{
    char path[64];
    snprintf(path, sizeof(path), DATA_DIR "/%s.bio", username);
    FILE *file = fopen(path, "w");
    if (!file) return 0;
    fputs(bio, file);
    fclose(file);
    return 1;
}

// Send profile.html with {username} and {bio} replaced by escaped values
static void send_profile(const char *username, const char *bio)
{
    FILE *file = fopen("profile.html", "r");
    if (!file) {
        send_text("500 Internal Server Error", "Failed to load profile page.\r\n");
        return;
    }
    printf("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
           "Cache-Control: no-store\r\nConnection: close\r\n\r\n");

    char line[1024];
    while (fgets(line, sizeof(line), file)) {
        for (const char *p = line; *p; ) {
            if (strncmp(p, "{username}", 10) == 0)  { print_escaped(username); p += 10; }
            else if (strncmp(p, "{bio}", 5) == 0)   { print_escaped(bio);      p += 5;  }
            else putchar(*p++);
        }
    }
    fclose(file);
}

/* ------------------------------------------------------------------ */
/* Routes                                                              */
/* ------------------------------------------------------------------ */

void route(void)
{
    mkdir(DATA_DIR, 0700);   // no effect if it already exists

    ROUTE_START()

    ROUTE_GET("/") {
        char username[NAME_MAX_LEN + 1];
        if (session_user(username, sizeof(username), NULL))
            redirect("/profile", "");
        else
            send_file("index.html");
    }

    ROUTE_PREFIX_GET("/static/") {
        const char *name = uri + strlen("/static/");
        char path[96];
        if (!valid_static_name(name)) {
            send_text("404 Not Found", "Not found.\r\n");
        } else {
            snprintf(path, sizeof(path), "static/%s", name);
            send_file(path);
        }
    }

    ROUTE_POST("/register") {
        char username[NAME_MAX_LEN * 3 + 1], password[PASS_MAX_LEN * 3 + 1], hash[128];

        if (form_field(payload, "username", username, sizeof(username)) != 1 ||
            form_field(payload, "password", password, sizeof(password)) != 1 ||
            !valid_username(username)) {
            alert_and_go("400 Bad Request",
                         "Usernames are 1-32 letters, digits, _ or -.", "/");
            return;
        }
        size_t pass_len = strlen(password);
        if (pass_len < PASS_MIN_LEN || pass_len > PASS_MAX_LEN) {
            alert_and_go("400 Bad Request", "Passwords are 6-64 characters.", "/");
            return;
        }
        if (!hash_password(password, hash, sizeof(hash))) {
            send_text("500 Internal Server Error", "Could not hash the password.\r\n");
            return;
        }

        int added = add_user(username, hash);
        if (added == 0)
            alert_and_go("409 Conflict", "Username already exists! Please choose another.", "/");
        else if (added < 0)
            send_text("500 Internal Server Error", "Failed to open the users file.\r\n");
        else
            alert_and_go("200 OK", "Registration successful!", "/");
    }

    ROUTE_POST("/login") {
        char username[NAME_MAX_LEN * 3 + 1], password[PASS_MAX_LEN * 3 + 1];
        char stored[128], token[TOKEN_LEN + 1], cookie[128];

        if (form_field(payload, "username", username, sizeof(username)) != 1 ||
            form_field(payload, "password", password, sizeof(password)) != 1 ||
            !valid_username(username) ||
            !lookup(USERS_FILE, username, stored, sizeof(stored)) ||
            !check_password(password, stored)) {
            alert_and_go("403 Forbidden", "Invalid credentials!", "/");
            return;
        }
        if (!create_session(username, token)) {
            send_text("500 Internal Server Error", "Could not create a session.\r\n");
            return;
        }
        snprintf(cookie, sizeof(cookie),
                 "Set-Cookie: session=%s; HttpOnly; SameSite=Lax; Path=/\r\n", token);
        redirect("/profile", cookie);
    }

    ROUTE_GET("/profile") {
        char username[NAME_MAX_LEN + 1], bio[BIO_MAX_LEN + 1];
        if (!session_user(username, sizeof(username), NULL)) {
            redirect("/", "");
            return;
        }
        read_bio(username, bio, sizeof(bio));
        send_profile(username, bio);
    }

    ROUTE_POST("/update_profile") {
        char username[NAME_MAX_LEN + 1], bio[BIO_MAX_LEN * 3 + 1];
        if (!session_user(username, sizeof(username), NULL)) {
            redirect("/", "");
            return;
        }
        // The username always comes from the session, never from the form
        if (form_field(payload, "bio", bio, sizeof(bio)) != 1 || strlen(bio) > BIO_MAX_LEN) {
            alert_and_go("400 Bad Request", "The bio is limited to 500 characters.", "/profile");
            return;
        }
        if (!write_bio(username, bio)) {
            send_text("500 Internal Server Error", "Failed to save the profile.\r\n");
            return;
        }
        alert_and_go("200 OK", "Profile updated successfully!", "/profile");
    }

    ROUTE_GET("/logout") {
        char username[NAME_MAX_LEN + 1], token[TOKEN_LEN + 1];
        if (session_user(username, sizeof(username), token))
            delete_session(token);
        redirect("/", "Set-Cookie: session=; Max-Age=0; HttpOnly; SameSite=Lax; Path=/\r\n");
    }

    ROUTE_END()
}
