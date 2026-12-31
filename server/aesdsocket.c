#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <syslog.h>
#include <unistd.h>

#define PORT      "9000"
#define DATA_FILE "/var/tmp/aesdsocketdata"
#define BUF_SIZE  500

/* Shared with the signal handler */
static volatile sig_atomic_t stop = 0;
static volatile sig_atomic_t listen_fd = -1;
static volatile sig_atomic_t client_fd = -1;

/* shutdown() wakes up accept() and recv(), so the program can exit cleanly */
static void handle_signal(int sig)
{
    (void)sig;
    int saved_errno = errno;

    stop = 1;
    if (listen_fd != -1)
        shutdown(listen_fd, SHUT_RDWR);
    if (client_fd != -1)
        shutdown(client_fd, SHUT_RD);
    errno = saved_errno;
}

/* Create the socket and bind it to PORT. Returns the socket, or -1. */
static int open_server_socket(void)
{
    struct addrinfo hints, *result, *rp;
    int sfd = -1;
    int opt = 1;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;          /* IPv4 */
    hints.ai_socktype = SOCK_STREAM;    /* TCP */
    hints.ai_flags = AI_PASSIVE;        /* any local address */

    int s = getaddrinfo(NULL, PORT, &hints, &result);
    if (s != 0) {
        syslog(LOG_ERR, "getaddrinfo: %s", gai_strerror(s));
        return -1;
    }

    for (rp = result; rp != NULL; rp = rp->ai_next) {
        sfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sfd == -1) {
            syslog(LOG_ERR, "socket: %s", strerror(errno));
            continue;
        }
        if (setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1)
            syslog(LOG_ERR, "setsockopt: %s", strerror(errno));

        if (bind(sfd, rp->ai_addr, rp->ai_addrlen) == 0)
            break;                      /* success */

        syslog(LOG_ERR, "bind: %s", strerror(errno));
        close(sfd);
    }
    freeaddrinfo(result);

    return rp == NULL ? -1 : sfd;
}

/* Continue in the background. The parent process exits here. */
static int become_daemon(void)
{
    pid_t pid = fork();
    if (pid == -1) {
        syslog(LOG_ERR, "fork: %s", strerror(errno));
        return -1;
    }
    if (pid > 0)
        _exit(EXIT_SUCCESS);

    if (setsid() == -1 || chdir("/") == -1) {
        syslog(LOG_ERR, "daemon setup: %s", strerror(errno));
        return -1;
    }

    int null_fd = open("/dev/null", O_RDWR);
    if (null_fd == -1) {
        syslog(LOG_ERR, "open /dev/null: %s", strerror(errno));
        return -1;
    }
    dup2(null_fd, STDIN_FILENO);
    dup2(null_fd, STDOUT_FILENO);
    dup2(null_fd, STDERR_FILENO);
    if (null_fd > STDERR_FILENO)
        close(null_fd);
    return 0;
}

static int write_all(int fd, const char *p, size_t len)
{
    while (len > 0) {
        ssize_t w = write(fd, p, len);
        if (w == -1) {
            if (errno == EINTR)
                continue;
            syslog(LOG_ERR, "write: %s", strerror(errno));
            return -1;
        }
        p += w;
        len -= w;
    }
    return 0;
}

/* Send the whole data file to the client */
static int send_file(int cfd, int file_fd)
{
    char out[BUF_SIZE];
    ssize_t r;

    if (lseek(file_fd, 0, SEEK_SET) == -1) {
        syslog(LOG_ERR, "lseek: %s", strerror(errno));
        return -1;
    }
    while ((r = read(file_fd, out, sizeof(out))) > 0) {
        ssize_t sent = 0;
        while (sent < r) {
            ssize_t w = send(cfd, out + sent, r - sent, MSG_NOSIGNAL);
            if (w == -1) {
                if (errno == EINTR)
                    continue;
                syslog(LOG_ERR, "send: %s", strerror(errno));
                return -1;
            }
            sent += w;
        }
    }
    if (r == -1) {
        syslog(LOG_ERR, "read: %s", strerror(errno));
        return -1;
    }
    return 0;
}

/* Receive until the client disconnects */
static void handle_client(int cfd, int file_fd)
{
    char buf[BUF_SIZE];

    while (true) {
        ssize_t nread = recv(cfd, buf, sizeof(buf), 0);
        if (nread == 0)
            return;                     /* client disconnected */
        if (nread == -1) {
            if (errno == EINTR)
                continue;
            syslog(LOG_ERR, "recv: %s", strerror(errno));
            return;
        }

        char *p = buf;
        size_t left = nread;
        while (left > 0) {
            char *nl = memchr(p, '\n', left);
            size_t len = nl ? (size_t)(nl - p) + 1 : left;

            if (write_all(file_fd, p, len) == -1)
                return;
            if (nl && send_file(cfd, file_fd) == -1)
                return;

            p += len;
            left -= len;
        }
    }
}

int main(int argc, char *argv[])
{
    bool daemon_mode = false;
    int ret = 0;
    int opt;

    while ((opt = getopt(argc, argv, "d")) != -1) {
        if (opt != 'd') {
            fprintf(stderr, "Usage: %s [-d]\n", argv[0]);
            return -1;
        }
        daemon_mode = true;
    }

    openlog("aesdsocket", LOG_PID | LOG_PERROR, LOG_USER);

    int sfd = open_server_socket();
    if (sfd == -1) {
        closelog();
        return -1;
    }

    /* Fork only after bind worked, so a failure is still reported */
    if (daemon_mode && become_daemon() == -1) {
        close(sfd);
        closelog();
        return -1;
    }

    listen_fd = sfd;
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) == -1 ||
        sigaction(SIGTERM, &sa, NULL) == -1) {
        syslog(LOG_ERR, "sigaction: %s", strerror(errno));
        close(sfd);
        closelog();
        return -1;
    }

    int file_fd = open(DATA_FILE, O_RDWR | O_CREAT | O_APPEND, 0644);
    if (file_fd == -1) {
        syslog(LOG_ERR, "open: %s", strerror(errno));
        close(sfd);
        closelog();
        return -1;
    }

    if (listen(sfd, 10) == -1) {
        syslog(LOG_ERR, "listen: %s", strerror(errno));
        ret = -1;
    }

    while (ret == 0 && !stop) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        char ip[INET_ADDRSTRLEN];

        int cfd = accept(sfd, (struct sockaddr *)&client_addr, &client_len);
        if (cfd == -1) {
            if (stop)
                break;                  /* SIGINT or SIGTERM */
            if (errno == EINTR || errno == ECONNABORTED)
                continue;
            syslog(LOG_ERR, "accept: %s", strerror(errno));
            ret = -1;
            break;
        }

        client_fd = cfd;
        if (stop)                       /* signal came just before this */
            shutdown(cfd, SHUT_RD);

        inet_ntop(AF_INET, &client_addr.sin_addr, ip, sizeof(ip));
        syslog(LOG_INFO, "Accepted connection from %s", ip);

        handle_client(cfd, file_fd);

        client_fd = -1;
        close(cfd);
        syslog(LOG_INFO, "Closed connection from %s", ip);
    }

    if (stop)
        syslog(LOG_INFO, "Caught signal, exiting");

    listen_fd = -1;
    close(sfd);
    close(file_fd);
    unlink(DATA_FILE);
    closelog();
    return ret;
}

