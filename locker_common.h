// locker_common.h
// 서버, 클라이언트 같이 쓰는 헤더

#ifndef LOCKER_COMMON_H
#define LOCKER_COMMON_H

#include <time.h>

#define DB_FILE "locker.db"
#define MAXMSG 4096
#define NAMELEN 20

#define MAX_FAIL 3      // 비번 이만큼 틀리면 잠금
#define LOCK_SEC 30     // 잠금 시간(초)
#define HOLD_SEC 60     // 예약자한테 사물함 잡아주는 시간(초)
#define SMALL_MAX 3     // 소형에 넣을 수 있는 물건 개수
#define LARGE_MAX 6     // 대형
#define MAXWAIT 5       // 사물함 하나당 예약 대기 인원

// 사물함 열려있는지 표시할 때 잠그는 위치. 레코드랑 안 겹치게 파일 끝보다 훨씬 뒤로 잡음
#define SESSION_BASE 100000000L

struct locker {
    int id;
    int large;          // 1이면 대형
    int in_use;
    char owner[NAMELEN];
    char pw[128];       // crypt로 암호화한 비번
    int count;          // 물건 개수
    char content[200];
    int fail;           // 비번 틀린 횟수
    time_t lock_until;  // 이 시간까지 잠김
    char waiting[MAXWAIT][NAMELEN];   // 예약 대기자
    int nwait;
    char reserved[NAMELEN];   // 비었을 때 우선권 받은 사람
    time_t hold_until;
};

/* 서버 부모 <-> 자식 파이프로 주고받는 메시지 종류 */
#define N_REG 1   // 자식->부모 이름 등록
#define N_TO  2   // 자식->부모 특정 사람한테 알림
#define N_ALL 3   // 자식->부모 전체 알림
#define N_BYE 4   // 자식->부모 접속 종료
#define N_MSG 5   // 부모->자식 클라이언트한테 보낼 알림

struct note {
    int type;
    int pid;
    char name[NAMELEN];
    char text[200];
};

extern int nlockers;
extern int pwlen;

// message.c
int send_msg(int fd, char *msg);
int recv_msg(int fd, char *buf, int size);

// locker_db.c
int lock_record(int fd, int id, int type);
void unlock_record(int fd, int id);
int read_locker(int fd, int id, struct locker *rec);
int write_locker(int fd, struct locker *rec);
int try_session(int fd, int id);
void end_session(int fd, int id);
int is_busy(int fd, int id);
void make_list(int fd, char *out);

// password.c
void make_hash(char *pw, char *out);
int check_hash(char *pw, char *hash);

// client_handler.c
void handle_client(int connfd, int downfd, int ufd);

#endif
