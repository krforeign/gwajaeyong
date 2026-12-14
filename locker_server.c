// locker_server.c
// 사물함 서버 (부모 프로세스)
// 실행: ./locker_server 포트 사물함개수 비번자릿수 [init]
//
// 부모 - 접속 받으면 fork, 자식들이 보낸 알림 다른 자식한테 전달(pipe), 예약 처리, 공지
// 자식 - 클라이언트 한명 담당 (client_handler.c)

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

// 접속한 클라이언트(자식 프로세스) 목록, 연결리스트로 관리
struct client {
    int pid;
    int fd;              // 이 자식한테 알림 보내는 파이프
    char name[NAMELEN];
    struct client *next;
};

struct client *head = NULL;
int nlockers;
int pwlen;
int pdb;   // 부모가 쓰는 locker.db

void add_client(int pid, int fd)
{
    struct client *p;

    p = (struct client *) malloc(sizeof(struct client));
    p->pid = pid;
    p->fd = fd;
    strcpy(p->name, "");
    p->next = head;
    head = p;
}

void remove_client(int pid)
{
    struct client *p, *prev;

    prev = NULL;
    for (p = head; p != NULL; p = p->next) {
        if (p->pid == pid)
            break;
        prev = p;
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

// 자식한테 알림 보내기 -> 자식이 클라이언트한테 전달
void send_child(struct client *p, char *text)
{
    struct note nt;

    memset(&nt, 0, sizeof(nt));
    nt.type = N_MSG;
    strcpy(nt.text, text);
    if (write(p->fd, &nt, sizeof(nt)) == -1)
        strcpy(p->name, "");   // 자식이 이상하게 죽은 경우. 이제 안 보냄
}

// name인 사람한테만
void send_to(char *name, char *text)
{
    struct client *p;

    for (p = head; p != NULL; p = p->next) {
        if (strcmp(p->name, name) == 0)
            send_child(p, text);
    }
}

// 전체한테 (except_pid는 빼고)
void send_all(char *text, int except_pid)
{
    struct client *p;

    for (p = head; p != NULL; p = p->next) {
        if (p->pid != except_pid && p->name[0] != '\0')
            send_child(p, text);
    }
}

/*
 * 1초마다 호출
 * 1. 우선권 시간 지난 예약 취소
 * 2. 빈 사물함에 대기자 있으면 첫번째 사람한테 우선권 주고 알림
 */
void check_reserve()
{
    struct locker rec;
    char text[200];
    time_t now;
    int id, changed;

    now = time(NULL);
    for (id = 1; id <= nlockers; id++) {
        lock_record(pdb, id, F_WRLCK);
        read_locker(pdb, id, &rec);
        changed = 0;

        if (rec.reserved[0] != '\0' && rec.hold_until <= now) {
            sprintf(text, "[알림] %d번 사물함 우선권 시간이 지나 예약이 취소되었습니다.", id);
            send_to(rec.reserved, text);
            printf("%d번 예약 만료 (%s)\n", id, rec.reserved);
            strcpy(rec.reserved, "");
            changed = 1;
        }

        if (rec.in_use == 0 && rec.reserved[0] == '\0' && rec.nwait > 0) {
            // 대기열 맨 앞 사람 꺼내기
            strcpy(rec.reserved, rec.waiting[0]);
            memmove(rec.waiting[0], rec.waiting[1], (rec.nwait - 1) * NAMELEN);
            rec.nwait--;
            rec.hold_until = now + HOLD_SEC;

            sprintf(text, "[알림] 예약한 %d번 사물함이 비었습니다. %d초 안에 사용하기를 하세요.", id, HOLD_SEC);
            send_to(rec.reserved, text);
            printf("%d번 -> %s 에게 우선권\n", id, rec.reserved);
            changed = 1;
        }

        if (changed)
            write_locker(pdb, &rec);
        unlock_record(pdb, id);
    }
}

int main(int argc, char *argv[])
{
    int listenfd, connfd, port, pid, maxfd, fd, i, n;
    int up[2], down[2];
    int use_console = 1;
    socklen_t clientlen;
    struct sockaddr_in serveraddr, clientaddr;
    struct client *p;
    struct locker *list;
    struct stat st;
    struct note nt;
    struct timeval tv;
    fd_set fds;
    char line[200], text[250], out[MAXMSG];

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

    setvbuf(stdout, NULL, _IOLBF, 0);   // fork할때 출력 버퍼 복사돼서 로그 두번 찍히는거 방지
    signal(SIGCHLD, SIG_IGN);   // 좀비 방지
    signal(SIGPIPE, SIG_IGN);   // 죽은 자식 파이프에 쓸때 서버 안 죽게
    signal(SIGTTIN, SIG_IGN);   // & 로 실행해도 멈추지 않게

    // locker.db 준비. 크기가 다르거나(사물함 개수 바뀜) init 이면 새로 만들기
    if (argc >= 5 && strcmp(argv[4], "init") == 0)
        n = 0;
    else if (stat(DB_FILE, &st) == 0 && st.st_size == nlockers * sizeof(struct locker))
        n = 1;
    else
        n = 0;

    if (n == 1) {
        printf("기존 사물함 파일을 사용합니다.\n");
    }
    else {
        list = (struct locker *) calloc(nlockers, sizeof(struct locker));
        for (i = 0; i < nlockers; i++) {
            list[i].id = i + 1;
            if (i + 1 > nlockers - nlockers / 4)   // 뒤쪽 1/4은 대형
                list[i].large = 1;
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

    if ((pdb = open(DB_FILE, O_RDWR)) == -1) {
        perror(DB_FILE);
        exit(1);
    }

    pipe(up);   // 자식들 -> 부모 (자식 전부 이거 하나 같이 씀)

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
        // 접속요청, 자식 알림, 서버 키보드 입력 3개 같이 기다림
        // 1초 지나면 그냥 리턴 -> 예약 체크
        FD_ZERO(&fds);
        FD_SET(listenfd, &fds);
        FD_SET(up[0], &fds);
        if (use_console)
            FD_SET(0, &fds);
        if (listenfd > up[0])
            maxfd = listenfd;
        else
            maxfd = up[0];
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        n = select(maxfd + 1, &fds, NULL, NULL, &tv);
        if (n > 0 && FD_ISSET(listenfd, &fds)) {
            clientlen = sizeof(clientaddr);
            connfd = accept(listenfd, (struct sockaddr *) &clientaddr, &clientlen);
            pipe(down);   // 부모 -> 이 자식
            pid = fork();
            if (pid == 0) {
                // 자식은 필요없는거 다 닫음
                close(listenfd);
                close(up[0]);
                close(down[1]);
                close(pdb);
                for (p = head; p != NULL; p = p->next)
                    close(p->fd);
                handle_client(connfd, down[0], up[1]);   // 여기서 안 돌아옴
            }
            close(connfd);
            close(down[0]);
            add_client(pid, down[1]);
            printf("%s:%d 접속 (PID %d)\n", inet_ntoa(clientaddr.sin_addr), ntohs(clientaddr.sin_port), pid);
        }

        if (n > 0 && FD_ISSET(up[0], &fds)) {
            // 자식이 보낸 거
            if (read(up[0], &nt, sizeof(nt)) == sizeof(nt)) {
                if (nt.type == N_REG) {
                    for (p = head; p != NULL; p = p->next) {
                        if (p->pid == nt.pid)
                            strcpy(p->name, nt.name);
                    }
                    printf("[%s] 로그인 (PID %d)\n", nt.name, nt.pid);
                }
                else if (nt.type == N_TO) {
                    send_to(nt.name, nt.text);
                }
                else if (nt.type == N_ALL) {
                    send_all(nt.text, nt.pid);
                }
                else if (nt.type == N_BYE) {
                    remove_client(nt.pid);
                }
            }
        }

        if (n > 0 && use_console && FD_ISSET(0, &fds)) {
            // 서버 창 입력: list면 현황 출력, 아니면 전체 공지
            i = read(0, line, sizeof(line) - 1);
            if (i <= 0) {
                use_console = 0;   // 입력 끝났거나 & 로 실행한 경우
            }
            else {
                line[i] = '\0';
                if (line[i - 1] == '\n')
                    line[i - 1] = '\0';

                if (strcmp(line, "list") == 0) {
                    make_list(pdb, out);
                    printf("%s\n", out);
                }
                else if (strlen(line) > 0) {
                    sprintf(text, "[공지] %.150s", line);
                    send_all(text, 0);
                    printf("공지 전송: %s\n", line);
                }
            }
        }

        check_reserve();
    }
}
