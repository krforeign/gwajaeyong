// locker_db.c
// locker.db 파일 읽기, 쓰기랑 잠금 함수들

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include "locker_common.h"

// id번 레코드 잠금. F_SETLKW라서 다른 프로세스가 잡고 있으면 기다림
int lock_record(int fd, int id, int type)
{
    struct flock lock;

    lock.l_type = type;
    lock.l_whence = SEEK_SET;
    lock.l_start = (id - 1) * sizeof(struct locker);
    lock.l_len = sizeof(struct locker);
    return fcntl(fd, F_SETLKW, &lock);
}

void unlock_record(int fd, int id)
{
    struct flock lock;

    lock.l_type = F_UNLCK;
    lock.l_whence = SEEK_SET;
    lock.l_start = (id - 1) * sizeof(struct locker);
    lock.l_len = sizeof(struct locker);
    fcntl(fd, F_SETLK, &lock);
}

int read_locker(int fd, int id, struct locker *rec)
{
    lseek(fd, (id - 1) * sizeof(struct locker), SEEK_SET);
    if (read(fd, (char *) rec, sizeof(struct locker)) > 0)
        return 1;
    return 0;
}

int write_locker(int fd, struct locker *rec)
{
    lseek(fd, (rec->id - 1) * sizeof(struct locker), SEEK_SET);
    if (write(fd, (char *) rec, sizeof(struct locker)) > 0)
        return 1;
    return 0;
}

/*
 * 사물함 열 때 SESSION_BASE+id 위치 1바이트를 잠가서 "열려있음" 표시
 * F_SETLK라 이미 누가 잡고 있으면 기다리지 않고 바로 -1 리턴 (errno = EAGAIN)
 * 프로세스가 죽으면 커널이 알아서 풀어줌
 */
int try_session(int fd, int id)
{
    struct flock lock;

    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    lock.l_start = SESSION_BASE + id;
    lock.l_len = 1;
    return fcntl(fd, F_SETLK, &lock);
}

void end_session(int fd, int id)
{
    struct flock lock;

    lock.l_type = F_UNLCK;
    lock.l_whence = SEEK_SET;
    lock.l_start = SESSION_BASE + id;
    lock.l_len = 1;
    fcntl(fd, F_SETLK, &lock);
}

// 다른 프로세스가 그 사물함 열고 있는지 F_GETLK로 확인
int is_busy(int fd, int id)
{
    struct flock lock;

    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    lock.l_start = SESSION_BASE + id;
    lock.l_len = 1;
    fcntl(fd, F_GETLK, &lock);
    if (lock.l_type == F_UNLCK)
        return 0;
    return 1;
}

// 사물함 목록 문자열 만들기 (비번, 내용물, 이름은 안 보여줌)
void make_list(int fd, char *out)
{
    struct locker rec;
    char line[200], tmp[80];
    time_t now;
    int id;

    now = time(NULL);
    strcpy(out, "번호  크기  상태\n");
    for (id = 1; id <= nlockers; id++) {
        lock_record(fd, id, F_RDLCK);
        read_locker(fd, id, &rec);
        unlock_record(fd, id);

        if (rec.large)
            sprintf(line, " %2d   대형  ", id);
        else
            sprintf(line, " %2d   소형  ", id);

        if (rec.in_use) {
            strcat(line, "사용 중");
        }
        else if (rec.reserved[0] != '\0' && rec.hold_until > now) {
            sprintf(tmp, "예약자 대기 (%d초)", (int)(rec.hold_until - now));
            strcat(line, tmp);
        }
        else {
            strcat(line, "비어 있음");
        }

        if (rec.lock_until > now) {
            sprintf(tmp, ", 잠김 %d초", (int)(rec.lock_until - now));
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
