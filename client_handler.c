/* client_handler.c : 서버의 자식 프로세스. 클라이언트 하나의 요청(사용, 열기, 예약 등)을 처리 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#include "locker_common.h"

static int dbfd, connfd, upfd;
static char myname[NAMELEN] = "?";
static int opened = 0;              /* 지금 열고 있는 사물함 번호 */

static void notify(int type, char *name, char *text)
{
    struct note nt;

    memset(&nt, 0, sizeof(nt));
    nt.type = type;
    nt.pid = getpid();
    strcpy(nt.name, name);
    strcpy(nt.text, text);
    write(upfd, &nt, sizeof(nt));
}

static int valid_id(int id)
{
    return id >= 1 && id <= nlockers;
}

/* 비밀번호는 정해진 자릿수의 숫자 */
static int valid_pin(char *pw)
{
    int i;

    if (strlen(pw) != pwlen)
        return 0;
    for (i = 0; pw[i]; i++)
        if (!isdigit(pw[i]))
            return 0;
    return 1;
}

static void do_use(char *req, char *resp)
{
    struct locker rec;
    char pw[100], text[200];
    time_t now = time(NULL);
    int id, i;

    if (sscanf(req, "USE %d %99s", &id, pw) != 2 || !valid_id(id)) {
        strcpy(resp, "ERR 없는 사물함 번호입니다.");
        return;
    }
    if (!valid_pin(pw)) {
        sprintf(resp, "ERR 비밀번호는 숫자 %d자리입니다.", pwlen);
        return;
    }
    if (opened) {
        strcpy(resp, "ERR 열려 있는 사물함을 먼저 닫으세요.");
        return;
    }

    lock_record(dbfd, id, F_WRLCK);
    read_locker(dbfd, id, &rec);
    if (rec.in_use) {
        sprintf(resp, "ERR %d번은 사용 중입니다. 예약하면 비었을 때 알려줍니다.", id);
    } else if (rec.reserved[0] && rec.hold_until > now && strcmp(rec.reserved, myname) != 0) {
        sprintf(resp, "ERR %d번은 예약자에게 %d초간 보관 중입니다.", id, (int) (rec.hold_until - now));
    } else {
        rec.in_use = 1;
        strcpy(rec.owner, myname);
        make_hash(pw, rec.pw);
        rec.count = 0;
        rec.content[0] = '\0';
        rec.fail = 0;
        rec.lock_until = 0;
        rec.reserved[0] = '\0';
        for (i = 0; i < rec.nwait; i++)          /* 내가 대기열에 있었다면 뺀다 */
            if (strcmp(rec.waiting[i], myname) == 0) {
                memmove(rec.waiting[i], rec.waiting[i + 1], (rec.nwait - i - 1) * NAMELEN);
                rec.nwait--;
                break;
            }
        write_locker(dbfd, &rec);
        try_session(dbfd, id);
        opened = id;
        sprintf(resp, "OK %d번 사물함을 할당했습니다. (%s, 물건 %d개까지)",
                id, rec.large ? "대형" : "소형", rec.large ? LARGE_MAX : SMALL_MAX);
        printf("[%s] %d번 사용 시작\n", myname, id);
        sprintf(text, "[실시간] %d번 사물함 사용 시작", id);
        notify(N_ALL, "", text);
    }
    unlock_record(dbfd, id);
}

static void do_open(char *req, char *resp)
{
    struct locker rec;
    char pw[100], text[200];
    time_t now = time(NULL);
    int id;

    if (sscanf(req, "OPEN %d %99s", &id, pw) != 2 || !valid_id(id)) {
        strcpy(resp, "ERR 없는 사물함 번호입니다.");
        return;
    }
    if (opened) {
        strcpy(resp, "ERR 열려 있는 사물함을 먼저 닫으세요.");
        return;
    }

    lock_record(dbfd, id, F_WRLCK);
    read_locker(dbfd, id, &rec);
    if (!rec.in_use) {
        sprintf(resp, "ERR %d번은 비어 있습니다.", id);
    } else if (rec.lock_until > now) {
        sprintf(resp, "ERR 비밀번호를 %d번 틀려 잠긴 사물함입니다. %d초 남았습니다.",
                MAX_FAIL, (int) (rec.lock_until - now));
    } else if (is_busy(dbfd, id)) {
        sprintf(resp, "ERR 다른 사용자가 %d번 사물함을 이용 중입니다.", id);
    } else if (!check_hash(pw, rec.pw)) {
        rec.fail++;
        if (rec.fail >= MAX_FAIL) {
            rec.fail = 0;
            rec.lock_until = now + LOCK_SEC;
            sprintf(resp, "ERR 비밀번호를 %d번 틀려 %d초 동안 잠깁니다.", MAX_FAIL, LOCK_SEC);
            sprintf(text, "[보안] 누군가 %d번 사물함 비밀번호를 %d번 틀려 %d초간 잠겼습니다.",
                    id, MAX_FAIL, LOCK_SEC);
            notify(N_TO, rec.owner, text);
            printf("[%s] %d번 비밀번호 %d회 실패 -> 잠금\n", myname, id, MAX_FAIL);
        } else {
            sprintf(resp, "ERR 비밀번호가 틀렸습니다. (%d/%d)", rec.fail, MAX_FAIL);
        }
        write_locker(dbfd, &rec);
    } else if (try_session(dbfd, id) == -1) {
        sprintf(resp, "ERR 다른 사용자가 %d번 사물함을 이용 중입니다.", id);
    } else {
        rec.fail = 0;
        write_locker(dbfd, &rec);
        opened = id;
        sprintf(resp, "OK %d번 사물함이 열렸습니다.", id);
        printf("[%s] %d번 열기\n", myname, id);
    }
    unlock_record(dbfd, id);
}

static void do_show(char *resp)
{
    struct locker rec;

    lock_record(dbfd, opened, F_RDLCK);
    read_locker(dbfd, opened, &rec);
    unlock_record(dbfd, opened);
    sprintf(resp, "OK 내용물 (%d/%d): %s", rec.count,
            rec.large ? LARGE_MAX : SMALL_MAX, rec.count ? rec.content : "없음");
}

static void do_add(char *req, char *resp)
{
    struct locker rec;
    char *item = req + 4;
    int max;

    if (strlen(req) <= 4) {
        strcpy(resp, "ERR 넣을 물건을 입력하세요.");
        return;
    }
    lock_record(dbfd, opened, F_WRLCK);
    read_locker(dbfd, opened, &rec);
    max = rec.large ? LARGE_MAX : SMALL_MAX;
    if (rec.count >= max) {
        sprintf(resp, "ERR 사물함이 꽉 찼습니다. (%s %d개)", rec.large ? "대형" : "소형", max);
    } else if (strlen(rec.content) + strlen(item) + 2 >= CONTLEN) {
        strcpy(resp, "ERR 공간이 부족합니다.");
    } else {
        if (rec.count > 0)
            strcat(rec.content, ", ");
        strcat(rec.content, item);
        rec.count++;
        write_locker(dbfd, &rec);
        sprintf(resp, "OK 넣었습니다. (%d/%d)", rec.count, max);
    }
    unlock_record(dbfd, opened);
}

static void do_chpw(char *req, char *resp)
{
    struct locker rec;
    char pw[100];

    if (sscanf(req, "CHPW %99s", pw) != 1 || !valid_pin(pw)) {
        sprintf(resp, "ERR 비밀번호는 숫자 %d자리입니다.", pwlen);
        return;
    }
    lock_record(dbfd, opened, F_WRLCK);
    read_locker(dbfd, opened, &rec);
    make_hash(pw, rec.pw);
    write_locker(dbfd, &rec);
    unlock_record(dbfd, opened);
    strcpy(resp, "OK 비밀번호를 변경했습니다.");
    printf("[%s] %d번 비밀번호 변경\n", myname, opened);
}

static void do_return(char *resp)
{
    struct locker rec;
    char text[200];
    int n;

    lock_record(dbfd, opened, F_WRLCK);
    read_locker(dbfd, opened, &rec);
    n = rec.count;
    rec.in_use = 0;
    rec.owner[0] = '\0';
    rec.pw[0] = '\0';
    rec.count = 0;
    rec.content[0] = '\0';
    rec.fail = 0;
    rec.lock_until = 0;
    write_locker(dbfd, &rec);
    unlock_record(dbfd, opened);
    end_session(dbfd, opened);

    sprintf(resp, "OK %d번 사물함을 반납했습니다. (물건 %d개 회수)", opened, n);
    printf("[%s] %d번 반납\n", myname, opened);
    sprintf(text, "[실시간] %d번 사물함이 반납되었습니다.", opened);
    notify(N_ALL, "", text);
    opened = 0;
}

static void do_reserve(char *req, char *resp)
{
    struct locker rec;
    time_t now = time(NULL);
    int id, i;

    if (sscanf(req, "RESERVE %d", &id) != 1 || !valid_id(id)) {
        strcpy(resp, "ERR 없는 사물함 번호입니다.");
        return;
    }
    lock_record(dbfd, id, F_WRLCK);
    read_locker(dbfd, id, &rec);
    for (i = 0; i < rec.nwait; i++)
        if (strcmp(rec.waiting[i], myname) == 0)
            break;

    if (!rec.in_use && !(rec.reserved[0] && rec.hold_until > now)) {
        sprintf(resp, "ERR %d번은 비어 있습니다. 바로 사용하세요.", id);
    } else if (rec.in_use && strcmp(rec.owner, myname) == 0) {
        strcpy(resp, "ERR 내가 사용 중인 사물함입니다.");
    } else if (i < rec.nwait || strcmp(rec.reserved, myname) == 0) {
        strcpy(resp, "ERR 이미 예약한 사물함입니다.");
    } else if (rec.nwait >= MAXWAIT) {
        strcpy(resp, "ERR 예약 대기 인원이 가득 찼습니다.");
    } else {
        strcpy(rec.waiting[rec.nwait], myname);
        rec.nwait++;
        write_locker(dbfd, &rec);
        sprintf(resp, "OK %d번 사물함 대기 %d번째로 예약했습니다. 비면 알려드립니다.", id, rec.nwait);
        printf("[%s] %d번 예약 (대기 %d번째)\n", myname, id, rec.nwait);
    }
    unlock_record(dbfd, id);
}

static void do_request(char *req, char *resp)
{
    char cmd[16] = "";

    sscanf(req, "%15s", cmd);

    if (strcmp(cmd, "HELLO") == 0) {
        sscanf(req, "HELLO %19s", myname);
        notify(N_REG, myname, "");
        sprintf(resp, "OK %d %d", nlockers, pwlen);
    } else if (strcmp(cmd, "LIST") == 0) {
        strcpy(resp, "OK ");
        make_list(dbfd, resp + 3);
    } else if (strcmp(cmd, "USE") == 0) {
        do_use(req, resp);
    } else if (strcmp(cmd, "OPEN") == 0) {
        do_open(req, resp);
    } else if (strcmp(cmd, "RESERVE") == 0) {
        do_reserve(req, resp);
    } else if (!opened) {
        strcpy(resp, "ERR 열린 사물함이 없습니다.");
    } else if (strcmp(cmd, "SHOW") == 0) {
        do_show(resp);
    } else if (strcmp(cmd, "ADD") == 0) {
        do_add(req, resp);
    } else if (strcmp(cmd, "CHPW") == 0) {
        do_chpw(req, resp);
    } else if (strcmp(cmd, "RETURN") == 0) {
        do_return(resp);
    } else if (strcmp(cmd, "CLOSE") == 0) {
        end_session(dbfd, opened);
        sprintf(resp, "OK %d번 사물함을 닫았습니다.", opened);
        opened = 0;
    } else {
        strcpy(resp, "ERR 알 수 없는 요청입니다.");
    }
}

/*
 * 클라이언트 소켓과 부모가 보내는 알림 파이프를 select()로 같이 기다린다.
 * 알림이 오면 클라이언트에게 "NOTI ..."로 바로 보낸다.
 */
void handle_client(int cfd, int downfd, int ufd)
{
    char req[MAXMSG], resp[MAXMSG];
    struct note nt;
    fd_set fds;
    int maxfd, n;

    connfd = cfd;
    upfd = ufd;
    if ((dbfd = open(DB_FILE, O_RDWR)) == -1) {
        perror(DB_FILE);
        exit(1);
    }
    srand(time(NULL) ^ getpid());
    maxfd = (connfd > downfd) ? connfd : downfd;

    while (1) {
        FD_ZERO(&fds);
        FD_SET(connfd, &fds);
        FD_SET(downfd, &fds);
        if (select(maxfd + 1, &fds, NULL, NULL, NULL) == -1)
            continue;

        if (FD_ISSET(downfd, &fds)) {
            n = read(downfd, &nt, sizeof(nt));
            if (n <= 0) {                        /* 부모(서버)가 종료됨 */
                send_msg(connfd, "NOTI [공지] 서버가 종료되었습니다.");
                break;
            }
            sprintf(resp, "NOTI %s", nt.text);
            send_msg(connfd, resp);
        }
        if (FD_ISSET(connfd, &fds)) {
            if (!recv_msg(connfd, req, sizeof(req)))
                break;
            do_request(req, resp);
            send_msg(connfd, resp);
        }
    }

    printf("[%s] 접속 종료\n", myname);
    notify(N_BYE, myname, "");
    close(dbfd);                                 /* 사용 중 잠금도 같이 풀림 */
    close(connfd);
    exit(0);
}
