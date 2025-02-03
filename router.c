#include "httpd.h"
#include <unistd.h>
#include <stdio.h>
#include<stdio.h> 
#include<unistd.h> 
#include<fcntl.h> 
#include<stdlib.h> 
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#define BUF_SIZE 1024

void send_html_response(const char *filename) {
    FILE *file = fopen(filename, "r");
    if (!file) {
        printf("HTTP/1.1 500 Internal Server Error\r\n\r\nFailed to load page.");
        return;
    }

    printf("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n");

    char buffer[1024];
    while (fgets(buffer, sizeof(buffer), file)) {
        printf("%s", buffer);
    }

    fclose(file);
}

void route() {
    ROUTE_START()
    
    ROUTE_GET("/") {
        send_html_response("index.html");
    }

    ROUTE_POST("/register") {
        char username[50], password[50], line[100], existing_user[50], existing_pass[50];

        if (sscanf(payload, "username=%49[^&]&password=%49s", username, password) != 2) {
            printf("HTTP/1.1 400 Bad Request\r\n\r\nInvalid input format.");
            return;
        }

        FILE *file = fopen("password.txt", "r");
        if (file) {
            while (fgets(line, sizeof(line), file)) {
                sscanf(line, "%49[^:]:%49s", existing_user, existing_pass);
                if (strcmp(existing_user, username) == 0) {
                    fclose(file);
                    printf("HTTP/1.1 409 Conflict\r\nContent-Type: text/html\r\n\r\n");
                    printf("<script>alert('Username already exists! Please choose another.'); window.location.href = '/';</script>");
                    return;
                }
            }
            fclose(file);
        }

        file = fopen("password.txt", "a");
        if (!file) {
            printf("HTTP/1.1 500 Internal Server Error\r\n\r\nFailed to open password file.");
            return;
        }

        fprintf(file, "%s:%s\n", username, password);
        fclose(file);

        printf("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n");
        printf("<script>alert('Registration successful!'); window.location.href = '/';</script>");
    }
    
    ROUTE_POST("/login") {
        char username[50], password[50], line[100], user[50], pass[50];
        sscanf(payload, "username=%49[^&]&password=%49s", username, password);
        FILE *file = fopen("password.txt", "r");
        int found = 0;
        while (fgets(line, sizeof(line), file)) {
            sscanf(line, "%49[^:]:%49s", user, pass);
            if (strcmp(user, username) == 0 && strcmp(pass, password) == 0) {
                found = 1;
                break;
            }
        }
        fclose(file);
        if (found) {
                    printf("HTTP/1.1 302 Found\r\n");
                    printf("Location: /profile?username=%s\r\n\r\n", username);
        } else {
            printf("HTTP/1.1 403 Forbidden\r\n\r\nInvalid Credentials!");
        }
    }

ROUTE_GET("/profile") {
    char username[50] = "", filename[60], bio[500] = "";

    sscanf(qs, "username=%49s", username);
    snprintf(filename, sizeof(filename), "%s.data", username);

    FILE *file = fopen(filename, "r");
    if (file) {
        fgets(bio, sizeof(bio), file);
        fclose(file);
    }

    file = fopen("profile.html", "r");
    if (!file) {
        printf("HTTP/1.1 500 Internal Server Error\r\n\r\nFailed to load profile page.");
        return;
    }

    printf("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n");

    char buffer[1024];
    while (fgets(buffer, sizeof(buffer), file)) {
        if (strstr(buffer, "{username}")) {
            printf("<input type='text' name='username' readonly value='%s'><br>", username);
        } else if (strstr(buffer, "{bio}")) {
            printf("<textarea name='bio'>%s</textarea><br>", bio);
        } else {
            printf("%s", buffer);
        }
    }
    fclose(file);
}

ROUTE_POST("/update_profile") {
    char *username = NULL, *bio = NULL;
    char payload_copy[BUF_SIZE];

    strncpy(payload_copy, payload, BUF_SIZE - 1);
    payload_copy[BUF_SIZE - 1] = '\0';  

    char *token = strtok(payload_copy, "&");
    while (token) {
        if (strncmp(token, "username=", 9) == 0) {
            username = token + 9;
        } else if (strncmp(token, "bio=", 4) == 0) {
            bio = token + 4;
        }
        token = strtok(NULL, "&");
    }

    if (!username || !bio) {
        printf("HTTP/1.1 400 Bad Request\r\nContent-Type: text/plain\r\n\r\nInvalid input format.");
        return;
    }

    char filename[60];
    snprintf(filename, sizeof(filename), "%s.data", username);

    FILE *file = fopen(filename, "w");
    if (!file) {
        printf("HTTP/1.1 500 Internal Server Error\r\nContent-Type: text/plain\r\n\r\nFailed to open profile file.");
        return;
    }

    fprintf(file, "%s", bio);
    fclose(file);

    printf("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\nProfile updated successfully!");
}


    ROUTE_GET("/logout") {
        printf("HTTP/1.1 302 Found\r\nLocation: /\r\n\r\n");
    }

    ROUTE_END()
}
