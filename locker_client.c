/* locker_client.c : 사물함 사용자 프로그램
 * 사용법: ./locker_client <서버 IP> <port>
 * 키보드와 서버 소켓을 select()로 같이 기다려서, 입력 중에도 알림을 바로 보여준다.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <signal.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include "locker_common.h"

#define DEFAULT_PROTOCOL 0

int nlockers;                   /* 접속할 때 서버에게 받음 */
int pwlen;

static int sockfd;
static char inbuf[MAXMSG];      /* 키보드에서 읽었지만 아직 안 쓴 입력 */
static int inlen = 0;
static char *cur_prompt = "";

static void lost(void)
{
    printf("\n서버와의 연결이 끊어졌습니다.\n");
    exit(1);
}

/* 입력 중에 온 알림 출력 후 프롬프트를 다시 보여준다 */
static void show_noti(char *msg)
{
    printf("\n%s\n%s", msg + 5, cur_prompt);
    fflush(stdout);
}

/* 한 줄 입력. 기다리는 동안 서버 알림이 오면 출력 */
static void get_line(char *prompt, char *buf, int size)
{
    char msg[MAXMSG], *p;
    fd_set fds;
    int n, len;

    cur_prompt = prompt;
    printf("%s", prompt);
    fflush(stdout);

    while ((p = memchr(inbuf, '\n', inlen)) == NULL) {
        FD_ZERO(&fds);
        FD_SET(0, &fds);
        FD_SET(sockfd, &fds);
        if (select(sockfd + 1, &fds, NULL, NULL, NULL) == -1)
            continue;

        if (FD_ISSET(sockfd, &fds)) {
            if (!recv_msg(sockfd, msg, sizeof(msg)))
                lost();
            show_noti(msg);
        }
        if (FD_ISSET(0, &fds)) {
            n = read(0, inbuf + inlen, sizeof(inbuf) - inlen - 1);
            if (n <= 0) {                       /* Ctrl+D */
                if (inlen == 0) {
                    printf("\n");
                    exit(0);
                }
                inbuf[inlen++] = '\n';
            } else {
                inlen += n;
            }
            if (inlen >= sizeof(inbuf) - 1 && memchr(inbuf, '\n', inlen) == NULL)
                inbuf[inlen - 1] = '\n';
        }
    }

    len = p - inbuf;
    n = (len < size - 1) ? len : size - 1;
    memcpy(buf, inbuf, n);
    buf[n] = '\0';
    inlen -= len + 1;
    memmove(inbuf, p + 1, inlen);
}

static int get_int(char *prompt)
{
    char buf[32];
    int n;

    get_line(prompt, buf, sizeof(buf));
    if (sscanf(buf, "%d", &n) != 1)
        return -1;
    return n;
}

/* 비밀번호 입력 시 화면에 표시하지 않음 */
static void echo_mode(int on)
{
    struct termios t;

    if (!isatty(0) || tcgetattr(0, &t) == -1)
        return;
    if (on)
        t.c_lflag |= ECHO;
    else
        t.c_lflag &= ~ECHO;
    tcsetattr(0, TCSANOW, &t);
}

/* 요청을 보내고 응답을 받는다. 응답 전에 온 알림은 먼저 출력. OK면 1 */
static int request(char *req, char *msg)
{
    char resp[MAXMSG];

    if (!send_msg(sockfd, req))
        lost();
    while (1) {
        if (!recv_msg(sockfd, resp, sizeof(resp)))
            lost();
        if (strncmp(resp, "NOTI ", 5) == 0)
            printf("%s\n", resp + 5);
        else
            break;
    }
    if (strncmp(resp, "OK ", 3) == 0) {
        strcpy(msg, resp + 3);
        return 1;
    }
    strcpy(msg, strncmp(resp, "ERR ", 4) == 0 ? resp + 4 : resp);
    return 0;
}

static int input_pin(char *prompt, char *pw)
{
    char buf[100];
    int i;

    echo_mode(0);
    get_line(prompt, buf, sizeof(buf));
    echo_mode(1);
    if (isatty(0))
        printf("\n");

    if (strlen(buf) != pwlen) {
        printf("비밀번호는 숫자 %d자리입니다.\n", pwlen);
        return 0;
    }
    for (i = 0; buf[i]; i++)
        if (!isdigit(buf[i])) {
            printf("비밀번호는 숫자만 쓸 수 있습니다.\n");
            return 0;
        }
    strcpy(pw, buf);
    return 1;
}

/* 새 비밀번호를 두 번 입력받아 확인 */
static int new_pin(char *pw)
{
    char again[100];

    if (!input_pin("새 비밀번호: ", pw))
        return 0;
    if (!input_pin("한 번 더 입력: ", again))
        return 0;
    if (strcmp(pw, again) != 0) {
        printf("두 비밀번호가 다릅니다.\n");
        return 0;
    }
    return 1;
}

static int input_id(void)
{
    char prompt[50];
    int id;

    sprintf(prompt, "사물함 번호 (1~%d): ", nlockers);
    id = get_int(prompt);
    if (id < 1 || id > nlockers) {
        printf("없는 번호입니다.\n");
        return -1;
    }
    return id;
}

/* 열린 사물함 메뉴 */
static void locker_menu(int id)
{
    char req[MAXMSG], msg[MAXMSG], item[100], pw[20];
    int menu;

    while (1) {
        printf("\n--- %d번 사물함 ---\n", id);
        printf(" 1. 내용물 보기\n 2. 물건 넣기\n 3. 비밀번호 변경\n 4. 반납\n 0. 닫기\n");
        menu = get_int("선택: ");

        if (menu == 1) {
            request("SHOW", msg);
            printf("%s\n", msg);
        } else if (menu == 2) {
            get_line("넣을 물건: ", item, sizeof(item));
            if (item[0] == '\0')
                continue;
            sprintf(req, "ADD %s", item);
            request(req, msg);
            printf("%s\n", msg);
        } else if (menu == 3) {
            if (!new_pin(pw))
                continue;
            sprintf(req, "CHPW %s", pw);
            request(req, msg);
            printf("%s\n", msg);
        } else if (menu == 4) {
            get_line("반납하면 물건을 모두 꺼냅니다. 반납할까요? (y/n): ", item, sizeof(item));
            if (item[0] != 'y' && item[0] != 'Y')
                continue;
            request("RETURN", msg);
            printf("%s\n", msg);
            return;
        } else if (menu == 0) {
            request("CLOSE", msg);
            printf("%s\n", msg);
            return;
        }
    }
}

static void use_locker(void)
{
    char req[100], msg[MAXMSG], pw[20];
    int id;

    if ((id = input_id()) == -1 || !new_pin(pw))
        return;
    sprintf(req, "USE %d %s", id, pw);
    if (request(req, msg)) {
        printf("%s\n", msg);
        locker_menu(id);
    } else {
        printf("%s\n", msg);
    }
}

static void open_locker(void)
{
    char req[100], msg[MAXMSG], pw[20];
    int id;

    if ((id = input_id()) == -1 || !input_pin("비밀번호: ", pw))
        return;
    sprintf(req, "OPEN %d %s", id, pw);
    if (request(req, msg)) {
        printf("%s\n", msg);
        locker_menu(id);
    } else {
        printf("%s\n", msg);
    }
}

static void reserve_locker(void)
{
    char req[100], msg[MAXMSG];
    int id;

    if ((id = input_id()) == -1)
        return;
    sprintf(req, "RESERVE %d", id);
    request(req, msg);
    printf("%s\n", msg);
}

int main(int argc, char *argv[])
{
    struct sockaddr_in serveraddr;
    struct hostent *hp;
    char name[NAMELEN], req[100], msg[MAXMSG];
    int menu;

    if (argc != 3) {
        fprintf(stderr, "사용법: %s <서버 IP> <port>\n", argv[0]);
        exit(1);
    }
    signal(SIGPIPE, SIG_IGN);

    sockfd = socket(AF_INET, SOCK_STREAM, DEFAULT_PROTOCOL);
    memset(&serveraddr, 0, sizeof(serveraddr));
    serveraddr.sin_family = AF_INET;
    serveraddr.sin_addr.s_addr = inet_addr(argv[1]);
    if (serveraddr.sin_addr.s_addr == INADDR_NONE) {
        if ((hp = gethostbyname(argv[1])) == NULL) {
            fprintf(stderr, "%s: 서버를 찾을 수 없습니다.\n", argv[1]);
            exit(1);
        }
        memcpy(&serveraddr.sin_addr, hp->h_addr_list[0], hp->h_length);
    }
    serveraddr.sin_port = htons(atoi(argv[2]));
    if (connect(sockfd, (struct sockaddr *) &serveraddr, sizeof(serveraddr)) == -1) {
        perror("connect");
        exit(1);
    }

    do {
        get_line("이름: ", name, sizeof(name));
    } while (name[0] == '\0' || strchr(name, ' ') != NULL);
    sprintf(req, "HELLO %s", name);
    request(req, msg);
    sscanf(msg, "%d %d", &nlockers, &pwlen);
    printf("%s님 접속했습니다. (사물함 %d개, 비밀번호 %d자리)\n", name, nlockers, pwlen);

    while (1) {
        printf("\n===== 사물함 =====\n");
        printf(" 1. 목록 보기\n 2. 사용하기\n 3. 열기\n 4. 예약하기\n 0. 종료\n");
        menu = get_int("선택: ");

        if (menu == 1) {
            request("LIST", msg);
            printf("%s\n", msg);
        } else if (menu == 2)
            use_locker();
        else if (menu == 3)
            open_locker();
        else if (menu == 4)
            reserve_locker();
        else if (menu == 0)
            break;
    }
    close(sockfd);
    return 0;
}
