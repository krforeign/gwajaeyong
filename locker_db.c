/* locker_db.c : 사물함 파일(locker.db) 레코드 입출력과 잠금, 현황 문자열 생성 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include "locker_common.h"

static void set_lock(struct flock *lock, short type, long start, long len)
{
    memset(lock, 0, sizeof(*lock));
    lock->l_type = type;
    lock->l_whence = SEEK_SET;
    lock->l_start = start;
    lock->l_len = len;
}

/* 레코드 잠금 (풀릴 때까지 기다림) */
int lock_record(int fd, int id, short type)
{
    struct flock lock;

    set_lock(&lock, type, (id - 1) * sizeof(struct locker), sizeof(struct locker));
    return fcntl(fd, F_SETLKW, &lock);
}

void unlock_record(int fd, int id)
{
    struct flock lock;

    set_lock(&lock, F_UNLCK, (id - 1) * sizeof(struct locker), sizeof(struct locker));
    fcntl(fd, F_SETLK, &lock);
}

int read_locker(int fd, int id, struct locker *rec)
{
    lseek(fd, (long) (id - 1) * sizeof(struct locker), SEEK_SET);
    return read(fd, (char *) rec, sizeof(struct locker)) == sizeof(struct locker);
}

int write_locker(int fd, struct locker *rec)
{
    lseek(fd, (long) (rec->id - 1) * sizeof(struct locker), SEEK_SET);
    return write(fd, (char *) rec, sizeof(struct locker)) == sizeof(struct locker);
}

/*
 * 사물함을 열고 있는 동안 SESSION_BASE + id 위치 1바이트에 쓰기 잠금을 건다.
 * F_SETLK라서 다른 프로세스가 잡고 있으면 바로 -1 (errno = EAGAIN).
 * 프로세스가 죽으면 커널이 잠금을 풀어준다.
 */
int try_session(int fd, int id)
{
    struct flock lock;

    set_lock(&lock, F_WRLCK, SESSION_BASE + id, 1);
    return fcntl(fd, F_SETLK, &lock);
}

void end_session(int fd, int id)
{
    struct flock lock;

    set_lock(&lock, F_UNLCK, SESSION_BASE + id, 1);
    fcntl(fd, F_SETLK, &lock);
}

/* 다른 프로세스가 사물함을 열고 있는지 F_GETLK로 검사 */
int is_busy(int fd, int id)
{
    struct flock lock;

    set_lock(&lock, F_WRLCK, SESSION_BASE + id, 1);
    fcntl(fd, F_GETLK, &lock);
    return lock.l_type != F_UNLCK;
}

/* 사물함 현황 문자열 (비밀번호, 내용물, 사용자 이름은 넣지 않음) */
void make_list(int fd, char *out)
{
    struct locker rec;
    char line[200], tmp[80];
    time_t now = time(NULL);
    int id;

    sprintf(out, "번호  크기  상태\n");
    for (id = 1; id <= nlockers; id++) {
        lock_record(fd, id, F_RDLCK);
        read_locker(fd, id, &rec);
        unlock_record(fd, id);

        sprintf(line, " %2d   %s  ", id, rec.large ? "대형" : "소형");
        if (rec.in_use)
            strcat(line, "사용 중");
        else if (rec.reserved[0] && rec.hold_until > now) {
            sprintf(tmp, "예약자 대기 (%d초)", (int) (rec.hold_until - now));
            strcat(line, tmp);
        } else
            strcat(line, "비어 있음");

        if (rec.lock_until > now) {
            sprintf(tmp, ", 잠김 %d초", (int) (rec.lock_until - now));
            strcat(line, tmp);
        }
        if (is_busy(fd, id))
            strcat(line, ", 열려 있음");
        if (rec.nwait > 0) {
            sprintf(tmp, ", 예약 %d명", rec.nwait);
            strcat(line, tmp);
        }
        strcat(line, "\n");
        strcat(out, line);
    }
    sprintf(line, "(소형 %d개, 대형 %d개까지 보관 가능)", SMALL_MAX, LARGE_MAX);
    strcat(out, line);
}
