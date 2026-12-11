/* message.c : 소켓으로 문자열 메시지 주고받기 (서버, 클라이언트 공용) */
#include <string.h>
#include <unistd.h>
#include "locker_common.h"

/* 널 문자까지 보낸다 */
int send_msg(int fd, char *msg)
{
    int len = strlen(msg) + 1;

    return write(fd, msg, len) == len;
}

/* 널 문자가 나올 때까지 읽는다. 연결이 끊기면 0 */
int recv_msg(int fd, char *buf, int size)
{
    int i = 0, n;
    char c;

    while ((n = read(fd, &c, 1)) > 0) {
        if (c == '\0')
            break;
        if (i < size - 1)
            buf[i++] = c;
    }
    buf[i] = '\0';
    return n > 0;
}
