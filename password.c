/* password.c : 비밀번호 해시 저장과 확인 (crypt, SHA-512) */
#include <stdlib.h>
#include <string.h>
#include <crypt.h>
#include "locker_common.h"

/* 비밀번호를 SHA-512 해시로 바꾼다. salt는 매번 무작위 */
void make_hash(char *pw, char *out)
{
    char chars[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    char salt[20] = "$6$";
    int i;

    for (i = 0; i < 8; i++)
        salt[3 + i] = chars[rand() % 64];
    salt[11] = '$';
    salt[12] = '\0';
    strcpy(out, crypt(pw, salt));
}

/* 입력한 비밀번호를 저장된 해시의 salt로 다시 해시해서 비교 */
int check_hash(char *pw, char *hash)
{
    char *res = crypt(pw, hash);

    return res != NULL && strcmp(res, hash) == 0;
}
