// locker_client.c
// 사물함 클라이언트
// 실행: ./locker_client 서버IP 포트
// 키보드 입력이랑 서버 소켓을 select로 같이 봐서 입력 기다리는 중에도 알림 뜨게 함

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

int nlockers;   // 접속하면 서버가 알려줌
int pwlen;
int sockfd;

// 한줄 입력받기. 기다리는 동안 서버에서 알림 오면 출력하고 프롬프트 다시 띄움
void input(char *prompt, char *buf, int size)
{
    fd_set fds;
    char msg[MAXMSG], tmp[256];
    int n;

    printf("%s", prompt);
    fflush(stdout);

    while (1) {
        FD_ZERO(&fds);
        FD_SET(0, &fds);
        FD_SET(sockfd, &fds);
        if (select(sockfd + 1, &fds, NULL, NULL, NULL) == -1)
            continue;

        if (FD_ISSET(sockfd, &fds)) {
            if (recv_msg(sockfd, msg, MAXMSG) == 0) {
                printf("\n서버와의 연결이 끊어졌습니다.\n");
                exit(1);
            }
            printf("\n%s\n%s", msg + 5, prompt);   // 앞에 "NOTI " 떼고 출력
            fflush(stdout);
        }

        if (FD_ISSET(0, &fds)) {
            n = read(0, tmp, sizeof(tmp) - 1);
            if (n <= 0) {   // Ctrl+D
                printf("\n");
                exit(0);
            }
            tmp[n] = '\0';
            if (tmp[n - 1] == '\n')
                tmp[n - 1] = '\0';
            strncpy(buf, tmp, size - 1);
            buf[size - 1] = '\0';
            return;
        }
    }
}

// 숫자 입력. 숫자 아니면 -1
int input_num(char *prompt)
{
    char buf[32];
    int n;

    input(prompt, buf, sizeof(buf));
    if (sscanf(buf, "%d", &n) != 1)
        return -1;
    return n;
}

// 서버에 요청 보내고 응답 받기
// 응답 오기 전에 알림(NOTI)이 먼저 올 수도 있어서 그건 출력하고 계속 기다림
// OK면 1, ERR면 0 리턴. msg에는 OK/ERR 뗀 나머지
int request(char *req, char *msg)
{
    char resp[MAXMSG];

    if (send_msg(sockfd, req) == 0) {
        printf("서버와의 연결이 끊어졌습니다.\n");
        exit(1);
    }
    while (1) {
        if (recv_msg(sockfd, resp, MAXMSG) == 0) {
            printf("서버와의 연결이 끊어졌습니다.\n");
            exit(1);
        }
        if (strncmp(resp, "NOTI ", 5) == 0)
            printf("%s\n", resp + 5);
        else
            break;
    }

    if (strncmp(resp, "OK ", 3) == 0) {
        strcpy(msg, resp + 3);
        return 1;
    }
    if (strncmp(resp, "ERR ", 4) == 0)
        strcpy(msg, resp + 4);
    else
        strcpy(msg, resp);
    return 0;
}

// 비번 입력 (termios로 에코 꺼서 화면에 안 보이게)
int input_pin(char *prompt, char *pw)
{
    struct termios t;
    char buf[100];
    int i, tty;

    tty = isatty(0);
    if (tty) {
        tcgetattr(0, &t);
        t.c_lflag &= ~ECHO;
        tcsetattr(0, TCSANOW, &t);
    }
    input(prompt, buf, sizeof(buf));
    if (tty) {
        t.c_lflag |= ECHO;
        tcsetattr(0, TCSANOW, &t);
        printf("\n");   // 엔터도 안 보이니까 줄바꿈 해줌
    }

    if (strlen(buf) != pwlen) {
        printf("비밀번호는 숫자 %d자리입니다.\n", pwlen);
        return 0;
    }
    for (i = 0; i < strlen(buf); i++) {
        if (!isdigit(buf[i])) {
            printf("비밀번호는 숫자만 쓸 수 있습니다.\n");
            return 0;
        }
    }
    strcpy(pw, buf);
    return 1;
}

// 새 비번 두번 입력해서 같은지 확인
int new_pin(char *pw)
{
    char pw2[100];

    if (input_pin("새 비밀번호: ", pw) == 0)
        return 0;
    if (input_pin("한 번 더 입력: ", pw2) == 0)
        return 0;
    if (strcmp(pw, pw2) != 0) {
        printf("두 비밀번호가 다릅니다.\n");
        return 0;
    }
    return 1;
}

// 사물함 연 다음 메뉴
void locker_menu(int id)
{
    char req[MAXMSG], msg[MAXMSG], item[100], pw[20];
    int menu;

    while (1) {
        printf("\n--- %d번 사물함 ---\n", id);
        printf(" 1. 내용물 보기\n");
        printf(" 2. 물건 넣기\n");
        printf(" 3. 비밀번호 변경\n");
        printf(" 4. 반납\n");
        printf(" 0. 닫기\n");
        menu = input_num("선택: ");

        if (menu == 1) {
            request("SHOW", msg);
            printf("%s\n", msg);
        }
        else if (menu == 2) {
            input("넣을 물건: ", item, sizeof(item));
            if (strlen(item) == 0)
                continue;
            sprintf(req, "ADD %s", item);
            request(req, msg);
            printf("%s\n", msg);
        }
        else if (menu == 3) {
            if (new_pin(pw) == 0)
                continue;
            sprintf(req, "CHPW %s", pw);
            request(req, msg);
            printf("%s\n", msg);
        }
        else if (menu == 4) {
            input("반납하면 물건을 모두 꺼냅니다. 반납할까요? (y/n): ", item, sizeof(item));
            if (item[0] != 'y' && item[0] != 'Y')
                continue;
            request("RETURN", msg);
            printf("%s\n", msg);
            return;
        }
        else if (menu == 0) {
            request("CLOSE", msg);
            printf("%s\n", msg);
            return;
        }
    }
}

int main(int argc, char *argv[])
{
    struct sockaddr_in serveraddr;
    struct hostent *hp;
    char name[NAMELEN], req[100], msg[MAXMSG], pw[20], prompt[50];
    int menu, id;

    if (argc != 3) {
        fprintf(stderr, "사용법: %s <서버 IP> <port>\n", argv[0]);
        exit(1);
    }
    signal(SIGPIPE, SIG_IGN);   // 서버 끊겨도 바로 안 죽고 에러 메시지 띄우게

    sockfd = socket(AF_INET, SOCK_STREAM, DEFAULT_PROTOCOL);
    memset(&serveraddr, 0, sizeof(serveraddr));
    serveraddr.sin_family = AF_INET;
    serveraddr.sin_addr.s_addr = inet_addr(argv[1]);
    if (serveraddr.sin_addr.s_addr == INADDR_NONE) {
        // IP 형식 아니면 호스트 이름으로 찾아봄 (localhost 같은거)
        hp = gethostbyname(argv[1]);
        if (hp == NULL) {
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

    // 이름 (공백 X)
    while (1) {
        input("이름: ", name, sizeof(name));
        if (strlen(name) > 0 && strchr(name, ' ') == NULL)
            break;
    }
    sprintf(req, "HELLO %s", name);
    request(req, msg);
    sscanf(msg, "%d %d", &nlockers, &pwlen);
    printf("%s님 접속했습니다. (사물함 %d개, 비밀번호 %d자리)\n", name, nlockers, pwlen);
    sprintf(prompt, "사물함 번호 (1~%d): ", nlockers);

    while (1) {
        printf("\n===== 사물함 =====\n");
        printf(" 1. 목록 보기\n");
        printf(" 2. 사용하기\n");
        printf(" 3. 열기\n");
        printf(" 4. 예약하기\n");
        printf(" 0. 종료\n");
        menu = input_num("선택: ");

        if (menu == 0)
            break;

        if (menu == 1) {
            request("LIST", msg);
            printf("%s\n", msg);
            continue;
        }
        if (menu < 1 || menu > 4)
            continue;

        // 2, 3, 4는 사물함 번호 먼저 받음
        id = input_num(prompt);
        if (id < 1 || id > nlockers) {
            printf("없는 번호입니다.\n");
            continue;
        }

        if (menu == 2) {
            if (new_pin(pw) == 0)
                continue;
            sprintf(req, "USE %d %s", id, pw);
            if (request(req, msg) == 1) {
                printf("%s\n", msg);
                locker_menu(id);
            }
            else
                printf("%s\n", msg);
        }
        else if (menu == 3) {
            if (input_pin("비밀번호: ", pw) == 0)
                continue;
            sprintf(req, "OPEN %d %s", id, pw);
            if (request(req, msg) == 1) {
                printf("%s\n", msg);
                locker_menu(id);
            }
            else
                printf("%s\n", msg);
        }
        else if (menu == 4) {
            sprintf(req, "RESERVE %d", id);
            request(req, msg);
            printf("%s\n", msg);
        }
    }

    close(sockfd);
    return 0;
}
