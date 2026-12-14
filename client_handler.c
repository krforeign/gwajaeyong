// client_handler.c
// 서버 자식 프로세스 부분. 클라이언트 한명 요청 처리함

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#include "locker_common.h"

int dbfd, upfd;
char myname[NAMELEN] = "?";
int opened = 0;    // 지금 열어놓은 사물함 번호, 없으면 0

// 부모한테 파이프로 알림 보내기
void send_note(int type, char *name, char *text)
{
    struct note nt;

    memset(&nt, 0, sizeof(nt));
    nt.type = type;
    nt.pid = getpid();
    strcpy(nt.name, name);
    strcpy(nt.text, text);
    write(upfd, &nt, sizeof(nt));
}

// 비번이 숫자 pwlen자리인지 검사
int check_pin(char *pw)
{
    int i;

    if (strlen(pw) != pwlen)
        return 0;
    for (i = 0; i < strlen(pw); i++) {
        if (!isdigit(pw[i]))
            return 0;
    }
    return 1;
}

void handle_client(int connfd, int downfd, int ufd)
{
    struct locker rec;
    struct note nt;
    fd_set fds;
    char req[MAXMSG], resp[MAXMSG], cmd[16];
    char pw[100], text[200], *item;
    int maxfd, n, id, i, max;
    time_t now;

    upfd = ufd;
    if ((dbfd = open(DB_FILE, O_RDWR)) == -1) {
        perror(DB_FILE);
        exit(1);
    }
    srand(time(NULL) ^ getpid());   // salt 만들 때 씀

    if (connfd > downfd)
        maxfd = connfd;
    else
        maxfd = downfd;

    while (1) {
        // 클라이언트 요청이랑 부모가 보내는 알림 둘 다 기다림
        FD_ZERO(&fds);
        FD_SET(connfd, &fds);
        FD_SET(downfd, &fds);
        if (select(maxfd + 1, &fds, NULL, NULL, NULL) == -1)
            continue;

        if (FD_ISSET(downfd, &fds)) {
            n = read(downfd, &nt, sizeof(nt));
            if (n <= 0) {   // 부모가 죽음
                send_msg(connfd, "NOTI [공지] 서버가 종료되었습니다.");
                break;
            }
            sprintf(resp, "NOTI %s", nt.text);
            send_msg(connfd, resp);
        }

        if (!FD_ISSET(connfd, &fds))
            continue;
        if (recv_msg(connfd, req, MAXMSG) == 0)   // 클라이언트 접속 끊김
            break;

        // printf("debug req: %s\n", req);
        cmd[0] = '\0';
        sscanf(req, "%15s", cmd);
        now = time(NULL);

        if (strcmp(cmd, "HELLO") == 0) {
            sscanf(req, "HELLO %19s", myname);
            send_note(N_REG, myname, "");
            sprintf(resp, "OK %d %d", nlockers, pwlen);
        }
        else if (strcmp(cmd, "LIST") == 0) {
            strcpy(resp, "OK ");
            make_list(dbfd, resp + 3);
        }
        else if (strcmp(cmd, "USE") == 0) {
            // 사물함 할당 + 비번 설정
            if (sscanf(req, "USE %d %99s", &id, pw) != 2 || id < 1 || id > nlockers)
                strcpy(resp, "ERR 없는 사물함 번호입니다.");
            else if (!check_pin(pw))
                sprintf(resp, "ERR 비밀번호는 숫자 %d자리입니다.", pwlen);
            else if (opened)
                strcpy(resp, "ERR 열려 있는 사물함을 먼저 닫으세요.");
            else {
                lock_record(dbfd, id, F_WRLCK);
                read_locker(dbfd, id, &rec);
                if (rec.in_use) {
                    sprintf(resp, "ERR %d번은 사용 중입니다. 예약하면 비었을 때 알려줍니다.", id);
                }
                else if (rec.reserved[0] && rec.hold_until > now && strcmp(rec.reserved, myname) != 0) {
                    // 다른 사람이 우선권 가지고 있음
                    sprintf(resp, "ERR %d번은 예약자에게 %d초간 보관 중입니다.", id, (int)(rec.hold_until - now));
                }
                else {
                    rec.in_use = 1;
                    strcpy(rec.owner, myname);
                    make_hash(pw, rec.pw);
                    rec.count = 0;
                    strcpy(rec.content, "");
                    rec.fail = 0;
                    rec.lock_until = 0;
                    strcpy(rec.reserved, "");
                    // 내가 대기열에 있었으면 빼기
                    for (i = 0; i < rec.nwait; i++) {
                        if (strcmp(rec.waiting[i], myname) == 0) {
                            memmove(rec.waiting[i], rec.waiting[i + 1], (rec.nwait - i - 1) * NAMELEN);
                            rec.nwait--;
                            break;
                        }
                    }
                    write_locker(dbfd, &rec);
                    try_session(dbfd, id);
                    opened = id;

                    if (rec.large)
                        sprintf(resp, "OK %d번 사물함을 할당했습니다. (대형, 물건 %d개까지)", id, LARGE_MAX);
                    else
                        sprintf(resp, "OK %d번 사물함을 할당했습니다. (소형, 물건 %d개까지)", id, SMALL_MAX);
                    printf("[%s] %d번 사용 시작\n", myname, id);
                    sprintf(text, "[실시간] %d번 사물함 사용 시작", id);
                    send_note(N_ALL, "", text);
                }
                unlock_record(dbfd, id);
            }
        }
        else if (strcmp(cmd, "OPEN") == 0) {
            if (sscanf(req, "OPEN %d %99s", &id, pw) != 2 || id < 1 || id > nlockers)
                strcpy(resp, "ERR 없는 사물함 번호입니다.");
            else if (opened)
                strcpy(resp, "ERR 열려 있는 사물함을 먼저 닫으세요.");
            else {
                lock_record(dbfd, id, F_WRLCK);
                read_locker(dbfd, id, &rec);
                if (!rec.in_use) {
                    sprintf(resp, "ERR %d번은 비어 있습니다.", id);
                }
                else if (rec.lock_until > now) {
                    sprintf(resp, "ERR 비밀번호를 %d번 틀려 잠긴 사물함입니다. %d초 남았습니다.", MAX_FAIL, (int)(rec.lock_until - now));
                }
                else if (is_busy(dbfd, id)) {
                    sprintf(resp, "ERR 다른 사용자가 %d번 사물함을 이용 중입니다.", id);
                }
                else if (!check_hash(pw, rec.pw)) {
                    // 비번 틀림
                    rec.fail++;
                    if (rec.fail >= MAX_FAIL) {
                        rec.fail = 0;
                        rec.lock_until = now + LOCK_SEC;
                        sprintf(resp, "ERR 비밀번호를 %d번 틀려 %d초 동안 잠깁니다.", MAX_FAIL, LOCK_SEC);
                        // 주인한테 알림
                        sprintf(text, "[보안] 누군가 %d번 사물함 비밀번호를 %d번 틀려 %d초간 잠겼습니다.", id, MAX_FAIL, LOCK_SEC);
                        send_note(N_TO, rec.owner, text);
                        printf("[%s] %d번 비밀번호 %d회 실패 -> 잠금\n", myname, id, MAX_FAIL);
                    }
                    else {
                        sprintf(resp, "ERR 비밀번호가 틀렸습니다. (%d/%d)", rec.fail, MAX_FAIL);
                    }
                    write_locker(dbfd, &rec);
                }
                else if (try_session(dbfd, id) == -1) {
                    // is_busy 검사 후에 다른 사람이 먼저 연 경우
                    sprintf(resp, "ERR 다른 사용자가 %d번 사물함을 이용 중입니다.", id);
                }
                else {
                    rec.fail = 0;
                    write_locker(dbfd, &rec);
                    opened = id;
                    sprintf(resp, "OK %d번 사물함이 열렸습니다.", id);
                    printf("[%s] %d번 열기\n", myname, id);
                }
                unlock_record(dbfd, id);
            }
        }
        else if (strcmp(cmd, "RESERVE") == 0) {
            if (sscanf(req, "RESERVE %d", &id) != 1 || id < 1 || id > nlockers) {
                strcpy(resp, "ERR 없는 사물함 번호입니다.");
            }
            else {
                lock_record(dbfd, id, F_WRLCK);
                read_locker(dbfd, id, &rec);
                // 이미 대기중인지 찾기
                for (i = 0; i < rec.nwait; i++) {
                    if (strcmp(rec.waiting[i], myname) == 0)
                        break;
                }

                if (!rec.in_use && !(rec.reserved[0] && rec.hold_until > now))
                    sprintf(resp, "ERR %d번은 비어 있습니다. 바로 사용하세요.", id);
                else if (rec.in_use && strcmp(rec.owner, myname) == 0)
                    strcpy(resp, "ERR 내가 사용 중인 사물함입니다.");
                else if (i < rec.nwait || strcmp(rec.reserved, myname) == 0)
                    strcpy(resp, "ERR 이미 예약한 사물함입니다.");
                else if (rec.nwait >= MAXWAIT)
                    strcpy(resp, "ERR 예약 대기 인원이 가득 찼습니다.");
                else {
                    strcpy(rec.waiting[rec.nwait], myname);
                    rec.nwait++;
                    write_locker(dbfd, &rec);
                    sprintf(resp, "OK %d번 사물함 대기 %d번째로 예약했습니다. 비면 알려드립니다.", id, rec.nwait);
                    printf("[%s] %d번 예약 (대기 %d번째)\n", myname, id, rec.nwait);
                }
                unlock_record(dbfd, id);
            }
        }
        // 여기부터는 사물함 열어놓은 상태에서만 가능
        else if (opened == 0) {
            strcpy(resp, "ERR 열린 사물함이 없습니다.");
        }
        else if (strcmp(cmd, "SHOW") == 0) {
            lock_record(dbfd, opened, F_RDLCK);
            read_locker(dbfd, opened, &rec);
            unlock_record(dbfd, opened);
            if (rec.large)
                max = LARGE_MAX;
            else
                max = SMALL_MAX;
            if (rec.count == 0)
                sprintf(resp, "OK 내용물 (0/%d): 없음", max);
            else
                sprintf(resp, "OK 내용물 (%d/%d): %s", rec.count, max, rec.content);
        }
        else if (strcmp(cmd, "ADD") == 0) {
            item = req + 4;   // "ADD " 다음부터
            if (strlen(req) <= 4) {
                strcpy(resp, "ERR 넣을 물건을 입력하세요.");
            }
            else {
                lock_record(dbfd, opened, F_WRLCK);
                read_locker(dbfd, opened, &rec);
                if (rec.large)
                    max = LARGE_MAX;
                else
                    max = SMALL_MAX;

                if (rec.count >= max) {
                    if (rec.large)
                        sprintf(resp, "ERR 사물함이 꽉 찼습니다. (대형 %d개)", max);
                    else
                        sprintf(resp, "ERR 사물함이 꽉 찼습니다. (소형 %d개)", max);
                }
                else if (strlen(rec.content) + strlen(item) + 2 >= sizeof(rec.content)) {
                    strcpy(resp, "ERR 공간이 부족합니다.");
                }
                else {
                    if (rec.count > 0)
                        strcat(rec.content, ", ");
                    strcat(rec.content, item);
                    rec.count++;
                    write_locker(dbfd, &rec);
                    sprintf(resp, "OK 넣었습니다. (%d/%d)", rec.count, max);
                }
                unlock_record(dbfd, opened);
            }
        }
        else if (strcmp(cmd, "CHPW") == 0) {
            if (sscanf(req, "CHPW %99s", pw) != 1 || !check_pin(pw)) {
                sprintf(resp, "ERR 비밀번호는 숫자 %d자리입니다.", pwlen);
            }
            else {
                lock_record(dbfd, opened, F_WRLCK);
                read_locker(dbfd, opened, &rec);
                make_hash(pw, rec.pw);
                write_locker(dbfd, &rec);
                unlock_record(dbfd, opened);
                strcpy(resp, "OK 비밀번호를 변경했습니다.");
                printf("[%s] %d번 비밀번호 변경\n", myname, opened);
            }
        }
        else if (strcmp(cmd, "RETURN") == 0) {
            lock_record(dbfd, opened, F_WRLCK);
            read_locker(dbfd, opened, &rec);
            n = rec.count;
            // 사용 정보 다 지우기 (대기열은 남겨둠 -> 부모가 다음 사람한테 넘겨줌)
            rec.in_use = 0;
            strcpy(rec.owner, "");
            strcpy(rec.pw, "");
            rec.count = 0;
            strcpy(rec.content, "");
            rec.fail = 0;
            rec.lock_until = 0;
            write_locker(dbfd, &rec);
            unlock_record(dbfd, opened);
            end_session(dbfd, opened);

            sprintf(resp, "OK %d번 사물함을 반납했습니다. (물건 %d개 회수)", opened, n);
            printf("[%s] %d번 반납\n", myname, opened);
            sprintf(text, "[실시간] %d번 사물함이 반납되었습니다.", opened);
            send_note(N_ALL, "", text);
            opened = 0;
        }
        else if (strcmp(cmd, "CLOSE") == 0) {
            end_session(dbfd, opened);
            sprintf(resp, "OK %d번 사물함을 닫았습니다.", opened);
            opened = 0;
        }
        else {
            strcpy(resp, "ERR 알 수 없는 요청입니다.");
        }

        send_msg(connfd, resp);
    }

    printf("[%s] 접속 종료\n", myname);
    send_note(N_BYE, myname, "");
    close(dbfd);   // 이때 열려있던 사물함 잠금도 풀림
    close(connfd);
    exit(0);
}
