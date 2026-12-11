/* locker_common.h : 서버와 클라이언트가 같이 쓰는 상수, 사물함 레코드, 함수 선언 */
#ifndef LOCKER_COMMON_H
#define LOCKER_COMMON_H

#include <time.h>

#define DB_FILE   "locker.db"
#define MAXMSG    4096
#define NAMELEN   20
#define HASHLEN   128
#define CONTLEN   200
#define MAXWAIT   5        /* 사물함 하나당 예약 대기 인원 */
#define SMALL_MAX 3        /* 소형 사물함에 넣을 수 있는 물건 수 */
#define LARGE_MAX 6        /* 대형 사물함에 넣을 수 있는 물건 수 */
#define MAX_FAIL  3        /* 이 횟수만큼 틀리면 잠금 */
#define LOCK_SEC  30       /* 잠금 시간 */
#define HOLD_SEC  60       /* 예약자에게 사물함을 잡아두는 시간 */
#define SESSION_BASE 100000000L   /* "사용 중" 표시용 잠금 영역 */

struct locker {
    int id;
    int large;                     /* 1이면 대형 */
    int in_use;
    char owner[NAMELEN];
    char pw[HASHLEN];              /* crypt()로 만든 해시 */
    int count;                     /* 들어 있는 물건 수 */
    char content[CONTLEN];
    int fail;                      /* 비밀번호 틀린 횟수 */
    time_t lock_until;             /* 잠금 해제 시각 */
    char waiting[MAXWAIT][NAMELEN];/* 예약 대기열 */
    int nwait;
    char reserved[NAMELEN];        /* 비었을 때 우선권을 받은 사람 */
    time_t hold_until;
};

/* 서버 부모 <-> 자식 사이 파이프로 주고받는 알림 */
#define N_REG 1   /* 자식 -> 부모: 접속자 이름 등록 */
#define N_TO  2   /* 자식 -> 부모: 특정 사용자에게 알림 */
#define N_ALL 3   /* 자식 -> 부모: 전체 알림 */
#define N_BYE 4   /* 자식 -> 부모: 접속 종료 */
#define N_MSG 5   /* 부모 -> 자식: 클라이언트에게 보낼 알림 */

struct note {
    int type;
    int pid;
    char name[NAMELEN];
    char text[200];
};

extern int nlockers;
extern int pwlen;

/* message.c */
int send_msg(int fd, char *msg);
int recv_msg(int fd, char *buf, int size);

/* locker_db.c */
int lock_record(int fd, int id, short type);
void unlock_record(int fd, int id);
int read_locker(int fd, int id, struct locker *rec);
int write_locker(int fd, struct locker *rec);
int try_session(int fd, int id);
void end_session(int fd, int id);
int is_busy(int fd, int id);
void make_list(int fd, char *out);

/* password.c */
void make_hash(char *pw, char *out);
int check_hash(char *pw, char *hash);

/* client_handler.c */
void handle_client(int connfd, int downfd, int upfd);

#endif
