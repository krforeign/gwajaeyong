// password.c
// 비밀번호 암호화해서 저장, 확인 (crypt 함수, SHA-512 방식)
// 컴파일할 때 -lcrypt 붙여야 됨

#include <stdlib.h>
#include <string.h>
#include <crypt.h>
#include "locker_common.h"

// pw를 암호화해서 out에 저장
// salt를 "$6$" + 랜덤 8글자 + "$" 로 주면 SHA-512로 암호화됨
void make_hash(char *pw, char *out)
{
    char chars[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    char salt[20];
    int i;

    strcpy(salt, "$6$");
    for (i = 3; i < 11; i++)
        salt[i] = chars[rand() % 64];
    salt[11] = '$';
    salt[12] = '\0';

    strcpy(out, crypt(pw, salt));
}

// 입력한 비번을 저장된 해시랑 같은 salt로 암호화해서 비교
// (crypt에 해시를 salt자리에 그대로 넣으면 앞부분 salt만 알아서 씀)
int check_hash(char *pw, char *hash)
{
    char *result;

    result = crypt(pw, hash);
    if (result != NULL && strcmp(result, hash) == 0)
        return 1;
    return 0;
}
