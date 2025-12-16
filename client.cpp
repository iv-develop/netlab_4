#include <winsock2.h>
#include <stdio.h>
#include <stdlib.h>
#pragma comment(lib, "ws2_32.lib")

const char* _HELP_HELP   = "  ?                - show this help\n";
const char* _HELP_CONN   = "  conn <ip> <port> - connect to server\n";
const char* _HELP_EXIT   = "  exit             - quit client\n";

char HELP_MSG[512];

const char* _HELP_LS     = "  ls               - list files on server\n";
const char* _HELP_CAT    = "  cat <file>       - show file\n";
const char* _HELP_UPLOAD = "  put <src>        - upload file\n";
const char* _HELP_STOP   = "  stop             - stop server\n";

char HELP_CONN_MSG[512];

const char* _UNK = "Unknown command, type ? for help\n";

WSADATA ws;
SOCKET s = INVALID_SOCKET;

void init()
{
    strcpy(HELP_MSG, "Commands:\n");
    strcat(HELP_MSG, _HELP_HELP);
    strcat(HELP_MSG, _HELP_CONN);
    strcat(HELP_MSG, _HELP_EXIT);

    strcpy(HELP_CONN_MSG, "Commands:\n");
    strcat(HELP_CONN_MSG, _HELP_HELP);
    strcat(HELP_CONN_MSG, _HELP_LS);
    strcat(HELP_CONN_MSG, _HELP_CAT);
    strcat(HELP_CONN_MSG, _HELP_UPLOAD);
    strcat(HELP_CONN_MSG, _HELP_STOP);
    strcat(HELP_CONN_MSG, _HELP_EXIT);

    if (WSAStartup(MAKEWORD(2,2), &ws) != 0)
    {
        printf("WSAStartup failed\n");
        exit(1);
    }
}


int recv_line(char* buf, int max)
{
    int pos = 0;

    while (pos < max - 1) {
        char c;
        int n = recv(s, &c, 1, 0);
        if (n <= 0) return -1;
        buf[pos++] = c;
        if (c == '\n') break;
    }
    buf[pos] = 0;
    return pos;
}

void trim_newline(char* s)
{
    int n = strlen(s);
    while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r')) {
        s[n-1] = 0;
        n--;
    }
}


void cleanup()
{
    if (s != INVALID_SOCKET) closesocket(s);
    WSACleanup();
}

int parse_port(const char* str)
{
    int p = atoi(str);
    if (p < 1 || p > 65535)
    {
        printf("Invalid port number\n");
        return -1;
    }
    return p;
}

void read_line(char* buf, int size)
{
    fgets(buf, size, stdin);
    buf[strcspn(buf, "\r\n")] = 0;
}


int conn(int port, char* addr)
{
    struct sockaddr_in saddr;
    saddr.sin_family = AF_INET;
    saddr.sin_addr.s_addr = inet_addr(addr);
    saddr.sin_port = htons(port);
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET)
    {
        printf("socket failed\n");
        return -1;
    }
    if (connect(s, (struct sockaddr*)&saddr, sizeof(saddr)) != 0)
    {
        printf("connect failed\n");
        return -1;
    }
    return 0;
}


void disconnected_loop() {
    printf("Simple File Client\n");
    printf("Type ? for help\n");
    char line[1024];
    while (1)
    {
        printf("> ");
        read_line(line, sizeof(line));
        char* cmd = strtok(line, " ");
        if (!cmd) continue;
        if (strcmp(line, "exit") == 0) {cleanup();exit(0);}
        else if (strcmp(cmd, "?") == 0) printf("%s", HELP_MSG);
        else if (strcmp(cmd, "conn") == 0) {
            char* ip = strtok(NULL, " ");
            char* port_str = strtok(NULL, " ");
            if (!ip || !port_str) {
                printf("%s", _HELP_CONN);
                continue;
            }
            int port = parse_port(port_str);
            if (port < 0) continue;
            if (conn(port, ip) < 0) continue;
            printf("Connected to %s:%d\n", ip, port);
            break;
        }
        else if (strcmp(cmd, "cd") == 0) {
            printf("Trying default connection!\n");
            char* ip = "127.0.0.1";
            int port = 2000;
            if (conn(port, ip) < 0) continue;
            printf("Connected to %s:%d\n", ip, port);
            break;
        }
        else printf("%s", _UNK);
    }
}


void send_line(const char* fmt, ...) {
    char buf[1024];

    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    send(s, buf, strlen(buf), 0);
}

void send_file(char* filename)
{
    // .. protection
    if (strstr(filename, "..")) {
        printf("ERR invalid filename\n");
        return;
    }

    char pathbuf[1024];
    snprintf(pathbuf, sizeof(pathbuf), ".\\%s", filename);

    FILE* f = fopen(pathbuf, "rb");
    if (!f) {
        printf("ERR cant open file\n");
        return;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    send_line("PUT %s\n", pathbuf);
    send_line("FILE %ld\n", size);

    char buf[1024];
    long sent = 0;
    while (sent < size) {
        size_t n = fread(buf, 1, sizeof(buf), f);
        send(s, buf, n, 0);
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
        printf("%s %s\n", line, strtok(NULL, ""));
        return -1;
    }

    char* num = strtok(NULL, " ");
    if (!num) return 0;
    return atoi(num);
}


void cat(char* fname)
{
    send_line("CAT %s\n", fname);
    int size = recv_header();
    if (size < 0) return;
    int received = 0;
    while (received < size) {
        char buf[1024];
        int n = recv(s, buf, sizeof(buf), 0);
        if (n <= 0) { printf("Connection lost\n"); break; }
        fwrite(buf, 1, n, stdout);
        received += n;
    }
    printf("\n");
}

void ls()
{
    send_line("LS\n");

    int n = recv_header();
    if (n < 0) return;

    for (int i = 0; i < n; i++) {
        char line[1024];
        recv_line(line, sizeof(line));
        trim_newline(line);
        printf("%s\n", line);
    }
}


void stop()
{
    send_line("STOP\n");
    char line[1024];
    recv_line(line, sizeof(line));
    if (strcmp(line, "OK\n") != 0) {
        printf("%s", line);
        return;
    }
    printf("Server stopped\n");
    cleanup();
    exit(0);
}


void connected_loop() {
    printf("Welcome to server!\n");
    printf("Type ? for help\n");
    char line[1024];
    while (1)
    {
        printf("> ");
        read_line(line, sizeof(line));
        char* cmd = strtok(line, " ");
        if (!cmd) continue;
        if (strcmp(line, "exit") == 0) {cleanup();exit(0);}
        else if (strcmp(cmd, "?") == 0) printf("%s", HELP_CONN_MSG);
        else if (strcmp(cmd, "ls") == 0) ls();
        else if (strcmp(cmd, "cat") == 0)
        {
            char* fname = strtok(NULL, " ");
            if (!fname) { printf("%s", _HELP_CAT); continue; }
            trim_newline(fname);
            cat(fname);
        }
        else if (strcmp(cmd, "put") == 0)
        {
            char* fname = strtok(NULL, " ");
            if (!fname) { printf("%s", _HELP_UPLOAD); continue; }
            send_file(fname);
        }
        else if (strcmp(cmd, "stop") == 0) stop();
        else printf("%s", _UNK);
    }
}



int main(int argc, char* argv[])
{
    init();

    int connected = 0;

    disconnected_loop();
    connected_loop();

    cleanup();
    return 0;
}
