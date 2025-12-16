#include "winsock2.h"
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <string.h>
#pragma comment(lib, "ws2_32.lib")




void trim_newline(char* s)
{
    int n = strlen(s);
    while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r')) {
        s[n-1] = 0;
        n--;
    }
}


const char* sanitize_filename(const char* path) {
    const char* filename = path;

    const char* p1 = strrchr(path, '/');
    const char* p2 = strrchr(path, '\\');

    if (p1 && (!p2 || p1 > p2))
        filename = p1 + 1;
    else if (p2)
        filename = p2 + 1;

    return filename;
}



int s;
int s1;

int recv_line(char* buf, int max)
{
    int pos = 0;

    while (pos < max - 1) {
        char c;
        int n = recv(s1, &c, 1, 0);
        if (n <= 0) return -1;
        buf[pos++] = c;
        if (c == '\n') break;
    }
    buf[pos] = 0;
    return pos;
}

void send_line(const char* fmt, ...) {
    char buf[1024];

    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    send(s1, buf, strlen(buf), 0);
}

void cleanup()
{
    if (s != INVALID_SOCKET) closesocket(s);
    if (s1 != INVALID_SOCKET) closesocket(s1);
    WSACleanup();
}

void stop()
{
    send_line("OK\n");
    cleanup();
    exit(0);
}

void ls(char* buf, const char* dir)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s\\*.*", dir);

    WIN32_FIND_DATAA data;
    HANDLE h = FindFirstFileA(path, &data);

    if (h == INVALID_HANDLE_VALUE) {
        send_line("ERR cannot open directory\n");
        return;
    }

    // check number of files
    int count = 0;
    do {
        if (strcmp(data.cFileName, ".") == 0) continue;
        if (strcmp(data.cFileName, "..") == 0) continue;
        count++;
    } while (FindNextFileA(h, &data));

    FindClose(h);

    // send header
    send_line("FILE %d\n", count);

    // send file names
    h = FindFirstFileA(path, &data);
    do {
        if (strcmp(data.cFileName, ".") == 0) continue;
        if (strcmp(data.cFileName, "..") == 0) continue;

        send_line("%s\n", data.cFileName);
    }
    while (FindNextFileA(h, &data));

    FindClose(h);
}

void cat(char* buf, const char* dir)
{
    char* filename = strtok(NULL, " ");
    if (!filename) {
        send_line("ERR missing filename\n");
        return;
    }

    // .. protection
    if (strstr(filename, "..")) {
        send_line("ERR invalid filename\n");
        return;
    }

    char path[1024];
    snprintf(path, sizeof(path), "%s\\%s", dir, filename);

    FILE* f = fopen(path, "rb");
    if (!f) {
        send_line("ERR file not found\n");
        return;
    }

    // get file size
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    send_line("FILE %ld\n", size);

    // send by buffers
    char buf2[1024];
    long sent = 0;
    while (sent < size) {
        size_t n = fread(buf2, 1, sizeof(buf2), f);
        send(s1, buf2, n, 0);
        sent += n;
    }
    fclose(f);
}

int recv_header()
{
    char line[1024];
    if (recv_line(line, sizeof(line)) <= 0) {
        printf("Connection lost\n");
        return -1;
    }

    trim_newline(line);

    char* token = strtok(line, " ");
    if (!token) return -1;

    if (strcmp(token, "FILE") != 0) {
        printf("%s\n", line);
        return -1;
    }

    char* num = strtok(NULL, " ");
    if (!num) return 0;

    return atoi(num);
}


void put(const char* dir)
{
    char* fname = strtok(NULL, " ");
    const char* filename = sanitize_filename(fname);
    if (!filename) {
        send_line("ERR missing filename\n");
        return;
    }
    int size = recv_header();
    if (size < 0) return;

    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, filename);

    FILE* f = fopen(path, "wb");
    if (!f) {
        perror("fopen");
        send_line("ERR cannot open file\n");
        return;
    }


    printf("Receiving %ld bytes of %s...\n", size, filename);
    int received = 0;
    while (received < size) {
        char buf[1024];
        int n = recv(s1, buf, sizeof(buf), 0);
        if (n <= 0) { printf("Connection lost\n"); break; }
        fwrite(buf, 1, n, f);
        received += n;
    }
    fclose(f);
    printf("Done!\n");
}

void process_cmd(char* buf, const char* dir)
{
    trim_newline(buf);
    char* cmd = strtok(buf, " ");
    if (strcmp(cmd, "CAT") == 0) cat(buf, dir);
    else if (strcmp(cmd, "LS") == 0) ls(buf, dir);
    else if (strcmp(cmd, "PUT") == 0) put(dir);
    else if (strcmp(cmd, "STOP") == 0) stop();
    else printf("Unknown command: %s\n", cmd);
}



int main(int argc, char* argv[])
{
    if (argc < 3)
    {
        printf("Usage: %s <port> <directory>\n", argv[0]);
        return 0;
    }

    int port = atoi(argv[1]);
    if (port < 1 || port > 65535)
    {
        printf("Invalid port number\n");
        return 0;
    }

    const char* dir = argv[2];
    DWORD attr = GetFileAttributesA(dir);
    if (attr == INVALID_FILE_ATTRIBUTES)
    {
        if (!CreateDirectoryA(dir, NULL))
        {
            printf("Failed to create directory %s\n", dir);
            return 1;
        }
        printf("Directory %s created\n", dir);
    }
    else
    {
        if (!(attr & FILE_ATTRIBUTE_DIRECTORY))
        {
            printf("Error: %s exists and is not a directory!\n", dir);
            return 1;
        }
        printf("Directory %s exists\n", dir);
    }

    WSADATA ws;
    struct sockaddr_in local;
    int rc;

    local.sin_family = AF_INET;
    local.sin_port = htons( port );
    local.sin_addr.s_addr = htonl( INADDR_ANY );

    if (WSAStartup(MAKEWORD(2, 2), &ws) != 0)
    {
        printf("WSAStartup failed\n");
        return 1;
    }

    s = socket( AF_INET, SOCK_STREAM, 0 );
    if ( s < 0 )
    {
        perror( "socket call failed" );
        exit( 1 );
    }
    printf("Starting server on port %d, storage: %s\n", port, dir);
    rc = bind( s, ( struct sockaddr * )&local,
    sizeof( local ) );
    if ( rc < 0 )
    {
        perror( "bind call failure" );
        exit( 1 );
    }

    rc = listen( s, 5 );
    if ( rc )
    {
        perror( "listen call failed" );
        exit( 1 );
    }
    printf("Listening for clients...\n");
    s1 = accept( s, NULL, NULL );
    if ( s1 < 0 )
    {
        perror( "accept call failed" );
        exit( 1 );
    }

    printf("Client connected\n");
    bool shutdown = false;
    char buf[ 1024 ];
    while (!shutdown)
    {
        rc = recv_line(buf, 1024 );
        if (rc == 0)
        {
            printf("Client disconnected\n");
            closesocket(s1);
            s1 = accept(s, NULL, NULL);
            if (s1 < 0)
            {
                perror("accept call failed");
                break;
            }
            printf("Client connected\n");
            continue;
        }

        if (rc < 0)
        {
            printf("recv failed: %d\nDisconnecting client\n", WSAGetLastError());
            closesocket(s1);
            s1 = accept(s, NULL, NULL);
            if (s1 < 0)
            {
                perror("accept call failed");
                break;
            }
            printf("Client connected\n");
            continue;
        }

        printf("Client cmd: %s", buf);
        process_cmd(buf, dir);
    }

    cleanup();
    return 0;
}