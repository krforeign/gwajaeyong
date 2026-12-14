// message.c
// 소켓으로 문자열 주고받는 함수 (서버, 클라이언트 둘 다 씀)

#include <string.h>
#include <unistd.h>
#include "locker_common.h"

// 문자열 끝 널문자까지 같이 보냄
int send_msg(int fd, char *msg)
{
    int len;

    len = strlen(msg) + 1;
    if (write(fd, msg, len) == len)
        return 1;
    return 0;
}

// 수업 예제 readLine처럼 널문자 나올때까지 한글자씩 읽음
// 연결 끊기면 0 리턴
int recv_msg(int fd, char *buf, int size)
{
    int i = 0, n;
    char c;

    while ((n = read(fd, &c, 1)) > 0) {
        if (c == '\0')
            break;
        if (i < size - 1) {
            buf[i] = c;
            i++;
        }
    }
    buf[i] = '\0';

    if (n > 0)
        return 1;
    return 0;
}
