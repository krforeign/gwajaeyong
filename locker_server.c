/* locker_server.c : 사물함 관리 서버 (부모 프로세스)
 * 사용법: ./locker_server <port> <사물함 수> <비밀번호 자릿수> [init]
 *
 * 부모: 접속 수락(fork), 자식들끼리 알림 전달(pipe), 예약 처리, 관리자 공지
 * 자식: 클라이언트 하나의 요청 처리 (client_handler.c)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "locker_common.h"

#define DEFAULT_PROTOCOL 0

/* 접속 중인 클라이언트(자식 프로세스) 목록 - 연결 리스트 */
struct client {
    int pid;
    int fd;                    /* 이 자식에게 알림을 보내는 파이프 */
    char name[NAMELEN];
    struct client *next;
};

int nlockers;                  /* 사물함 수 (실행 인자) */
int pwlen;                     /* 비밀번호 자릿수 (실행 인자) */

static struct client *head = NULL;
static int dbfd;

static void add_client(int pid, int fd)
{
    struct client *p = (struct client *) malloc(sizeof(struct client));

    p->pid = pid;
    p->fd = fd;
    p->name[0] = '\0';
    p->next = head;
    head = p;
}

static void remove_client(int pid)
{
    struct client *p = head, *prev = NULL;

    while (p != NULL && p->pid != pid) {
        prev = p;
        p = p->next;
    }
    if (p == NULL)
        return;
    if (prev == NULL)
        head = p->next;
    else
        prev->next = p->next;
    close(p->fd);
    free(p);
}

static void send_note(struct client *p, char *text)
{
    struct note nt;

    memset(&nt, 0, sizeof(nt));
    nt.type = N_MSG;
    strcpy(nt.text, text);
    if (write(p->fd, &nt, sizeof(nt)) == -1)
        p->name[0] = '\0';         /* 비정상 종료된 자식: 더 이상 보내지 않음 */
}

/* name에게 알림 */
static void route_to(char *name, char *text)
{
    struct client *p;

    for (p = head; p != NULL; p = p->next)
        if (strcmp(p->name, name) == 0)
            send_note(p, text);
}

/* except_pid를 뺀 모두에게 알림 */
static void route_all(char *text, int except_pid)
{
    struct client *p;

    for (p = head; p != NULL; p = p->next)
        if (p->pid != except_pid && p->name[0])
            send_note(p, text);
}

/* 사물함 파일 준비. 크기가 맞지 않거나 init이면 새로 만든다 */
static void prepare_db(int reset)
{
    struct locker *list;
    struct stat st;
    int fd, i;

    if (!reset && stat(DB_FILE, &st) == 0 && st.st_size == nlockers * sizeof(struct locker)) {
        printf("기존 사물함 파일을 사용합니다.\n");
        return;
    }

    list = (struct locker *) calloc(nlockers, sizeof(struct locker));
    for (i = 0; i < nlockers; i++) {
        list[i].id = i + 1;
        list[i].large = (i + 1 > nlockers - nlockers / 4);   /* 뒤쪽 1/4은 대형 */
    }
    if ((fd = open(DB_FILE, O_RDWR | O_CREAT | O_TRUNC, 0600)) == -1) {
        perror(DB_FILE);
        exit(1);
    }
    write(fd, list, nlockers * sizeof(struct locker));
    close(fd);
    free(list);
    printf("사물함 %d개를 만들었습니다.\n", nlockers);
}

/*
 * 1초마다 실행
 * - 우선권 시간이 지난 예약은 취소
 * - 비어 있는 사물함에 대기자가 있으면 첫 번째 대기자에게 우선권을 주고 알림
 */
static void check_reserve(void)
{
    struct locker rec;
    char text[200];
    time_t now = time(NULL);
    int id, changed;

    for (id = 1; id <= nlockers; id++) {
        lock_record(dbfd, id, F_WRLCK);
        read_locker(dbfd, id, &rec);
        changed = 0;

        if (rec.reserved[0] && rec.hold_until <= now) {
            sprintf(text, "[알림] %d번 사물함 우선권 시간이 지나 예약이 취소되었습니다.", id);
            route_to(rec.reserved, text);
            printf("%d번 예약 만료 (%s)\n", id, rec.reserved);
            rec.reserved[0] = '\0';
            changed = 1;
        }
        if (!rec.in_use && !rec.reserved[0] && rec.nwait > 0) {
            strcpy(rec.reserved, rec.waiting[0]);
            memmove(rec.waiting[0], rec.waiting[1], (rec.nwait - 1) * NAMELEN);
            rec.nwait--;
            rec.hold_until = now + HOLD_SEC;
            sprintf(text, "[알림] 예약한 %d번 사물함이 비었습니다. %d초 안에 사용하기를 하세요.",
                    id, HOLD_SEC);
            route_to(rec.reserved, text);
            printf("%d번 -> %s 에게 우선권\n", id, rec.reserved);
            changed = 1;
        }
        if (changed)
            write_locker(dbfd, &rec);
        unlock_record(dbfd, id);
    }
}

/* 자식에게서 온 알림 처리 */
static void read_child(int upfd)
{
    struct note nt;
    struct client *p;

    if (read(upfd, &nt, sizeof(nt)) != sizeof(nt))
        return;

    switch (nt.type) {
    case N_REG:
        for (p = head; p != NULL; p = p->next)
            if (p->pid == nt.pid)
                strcpy(p->name, nt.name);
        printf("[%s] 로그인 (PID %d)\n", nt.name, nt.pid);
        break;
    case N_TO:
        route_to(nt.name, nt.text);
        break;
    case N_ALL:
        route_all(nt.text, nt.pid);
        break;
    case N_BYE:
        remove_client(nt.pid);
        break;
    }
}

/* 서버 콘솔 입력: list 는 현황, 그 외는 전체 공지 */
static int read_console(void)
{
    char line[200], text[250], out[MAXMSG];
    int n;

    if ((n = read(0, line, sizeof(line) - 1)) <= 0)
        return 0;
    line[n] = '\0';
    if (line[n - 1] == '\n')
        line[n - 1] = '\0';
    if (line[0] == '\0')
        return 1;

    if (strcmp(line, "list") == 0) {
        make_list(dbfd, out);
        printf("%s\n", out);
    } else {
        sprintf(text, "[공지] %.150s", line);
        route_all(text, 0);
        printf("공지 전송: %s\n", line);
    }
    return 1;
}

int main(int argc, char *argv[])
{
    int listenfd, connfd, port, pid, maxfd, use_console = 1;
    int up[2], down[2];
    socklen_t clientlen;
    struct sockaddr_in serveraddr, clientaddr;
    struct client *p;
    struct timeval tv;
    fd_set fds;

    if (argc < 4) {
        fprintf(stderr, "사용법: %s <port> <사물함 수> <비밀번호 자릿수> [init]\n", argv[0]);
        exit(1);
    }
    port = atoi(argv[1]);
    nlockers = atoi(argv[2]);
    pwlen = atoi(argv[3]);
    if (nlockers < 1 || nlockers > 30 || pwlen < 4 || pwlen > 8) {
        fprintf(stderr, "사물함 수는 1~30, 비밀번호 자릿수는 4~8\n");
        exit(1);
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);       /* 후면 실행 시 콘솔 읽기로 멈추지 않도록 */

    prepare_db(argc >= 5 && strcmp(argv[4], "init") == 0);
    if ((dbfd = open(DB_FILE, O_RDWR)) == -1) {
        perror(DB_FILE);
        exit(1);
    }

    pipe(up);                       /* 모든 자식 -> 부모 */

    listenfd = socket(AF_INET, SOCK_STREAM, DEFAULT_PROTOCOL);
    memset(&serveraddr, 0, sizeof(serveraddr));
    serveraddr.sin_family = AF_INET;
    serveraddr.sin_addr.s_addr = htonl(INADDR_ANY);
    serveraddr.sin_port = htons((unsigned short) port);
    if (bind(listenfd, (struct sockaddr *) &serveraddr, sizeof(serveraddr)) == -1) {
        perror("bind");
        exit(1);
    }
    listen(listenfd, 5);
    printf("서버 시작: 포트 %d, 사물함 %d개, 비밀번호 %d자리\n", port, nlockers, pwlen);
    printf("콘솔 입력: list = 현황, 그 외 = 전체 공지\n");

    while (1) {
        FD_ZERO(&fds);
        FD_SET(listenfd, &fds);
        FD_SET(up[0], &fds);
        maxfd = (listenfd > up[0]) ? listenfd : up[0];
        if (use_console)
            FD_SET(0, &fds);
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        if (select(maxfd + 1, &fds, NULL, NULL, &tv) > 0) {
            if (FD_ISSET(listenfd, &fds)) {
                clientlen = sizeof(clientaddr);
                connfd = accept(listenfd, (struct sockaddr *) &clientaddr, &clientlen);
                pipe(down);                     /* 부모 -> 이 자식 */
                if ((pid = fork()) == 0) {
                    close(listenfd);
                    close(up[0]);
                    close(down[1]);
                    close(dbfd);
                    for (p = head; p != NULL; p = p->next)
                        close(p->fd);
                    handle_client(connfd, down[0], up[1]);
                }
                close(connfd);
                close(down[0]);
                add_client(pid, down[1]);
                printf("%s:%d 접속 (PID %d)\n", inet_ntoa(clientaddr.sin_addr),
                       ntohs(clientaddr.sin_port), pid);
            }
            if (FD_ISSET(up[0], &fds))
                read_child(up[0]);
            if (use_console && FD_ISSET(0, &fds))
                use_console = read_console();
        }
        check_reserve();
    }
}
