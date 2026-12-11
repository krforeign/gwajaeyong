# 사물함 관리 시스템

소켓 기반 서버-클라이언트 사물함 관리 프로그램입니다.
서버는 사물함 파일(locker.db)을 관리하고, 여러 클라이언트가 동시에 접속해서 사물함을 사용, 예약할 수 있습니다.

## 파일 구성

| 파일 | 역할 |
|---|---|
| locker_common.h | 공통 상수, 사물함 레코드 구조체, 함수 선언 |
| locker_server.c | 서버 부모 프로세스: 접속 수락(fork), 알림 중계(pipe), 예약 처리, 관리자 공지 |
| client_handler.c | 서버 자식 프로세스: 클라이언트 한 명의 요청 처리 |
| locker_db.c | 사물함 파일 레코드 입출력, 레코드 잠금(fcntl), 현황 출력 |
| password.c | 비밀번호 해시 저장과 확인(crypt) |
| message.c | 소켓 메시지 송수신 (서버, 클라이언트 공용) |
| locker_client.c | 사용자 프로그램: 메뉴, 입력, 실시간 알림 표시 |
| Makefile | 컴파일 규칙 |

## 개발 환경

- Ubuntu 20.04 (VMware)
- gcc, make

## 컴파일

### 1. 필요한 패키지 설치 (처음 한 번)

```
sudo apt update
sudo apt install build-essential libcrypt-dev
```

build-essential에는 gcc와 make가 들어 있습니다.
libcrypt-dev는 비밀번호 해시에 쓰는 crypt() 함수용이며, 보통 build-essential과 함께 설치되어 있습니다.

### 2. make로 컴파일

소스 파일이 있는 디렉터리에서 실행합니다.

```
make
```

성공하면 실행 파일 `locker_server`, `locker_client`가 만들어집니다.
서버는 crypt 라이브러리를 쓰기 때문에 링크할 때 `-lcrypt` 옵션이 붙습니다 (Makefile에 포함되어 있음).

오브젝트 파일과 실행 파일을 지우려면 다음과 같이 합니다.

```
make clean
```

### make 없이 직접 컴파일하는 경우

```
gcc -Wall -o locker_server locker_server.c client_handler.c locker_db.c password.c message.c -lcrypt
gcc -Wall -o locker_client locker_client.c message.c
```

## 실행

### 서버

```
./locker_server <포트> <사물함 수> <비밀번호 자릿수> [init]
```

예) 포트 9000, 사물함 8개, 비밀번호 4자리

```
./locker_server 9000 8 4
```

- 사물함 수: 1~30, 뒤쪽 1/4은 대형 사물함
- 비밀번호 자릿수: 4~8 (숫자)
- 마지막에 `init`을 붙이면 기존 사물함 정보를 지우고 새로 만듭니다.
- 사물함 수가 이전 실행과 다르면 자동으로 새로 만듭니다.

서버 창에서 입력할 수 있는 명령

- `list` : 사물함 현황 출력
- 그 외 문장 : 접속한 모든 사용자에게 공지로 전송
- Ctrl+C : 서버 종료

### 클라이언트

터미널을 새로 열어서 실행합니다. 여러 개를 동시에 실행할 수 있습니다.

```
./locker_client <서버 IP> <포트>
```

같은 컴퓨터에서 실행할 때

```
./locker_client 127.0.0.1 9000
```

다른 컴퓨터에서 접속할 때는 서버 컴퓨터에서 `ifconfig`로 IP를 확인해서 입력합니다.

접속하면 이름을 입력합니다. 예약과 알림을 이름으로 구분하므로 사용자마다 다른 이름을 써야 합니다.

## 사용 방법

### 메인 메뉴

| 메뉴 | 설명 |
|---|---|
| 1. 목록 보기 | 사물함 번호, 크기, 상태(사용 중, 잠김, 열려 있음, 예약 인원) |
| 2. 사용하기 | 빈 사물함 할당. 비밀번호를 두 번 입력해서 설정 |
| 3. 열기 | 비밀번호 확인 후 사물함 열기 |
| 4. 예약하기 | 사용 중인 사물함 대기 등록. 비면 알림이 오고 60초 동안 우선권을 가짐 |
| 0. 종료 | |

### 사물함 메뉴 (사용하기, 열기 후)

| 메뉴 | 설명 |
|---|---|
| 1. 내용물 보기 | |
| 2. 물건 넣기 | 소형 3개, 대형 6개까지 |
| 3. 비밀번호 변경 | 두 번 입력해서 확인 |
| 4. 반납 | 물건을 모두 꺼내고 비밀번호, 사용 권한 해제 |
| 0. 닫기 | |

### 주요 동작

- 비밀번호를 3번 틀리면 30초 동안 잠기고, 접근하면 남은 시간을 보여줍니다. 사물함 주인에게 보안 알림이 갑니다.
- 한 사람이 사물함을 열고 있으면 다른 사람은 열 수 없습니다. 클라이언트가 비정상 종료되면 잠금은 자동으로 풀립니다.
- 다른 사용자가 사물함을 사용하거나 반납하면 입력 중에도 바로 알림이 표시됩니다.
- 비밀번호는 SHA-512 해시로 저장되고, 입력할 때 화면에 표시되지 않습니다.

## 설정 변경

locker_common.h의 값을 바꾸고 다시 `make` 합니다.

| 상수 | 기본값 | 의미 |
|---|---|---|
| MAX_FAIL | 3 | 잠금까지 허용하는 비밀번호 오류 횟수 |
| LOCK_SEC | 30 | 잠금 시간(초) |
| HOLD_SEC | 60 | 예약자 우선권 시간(초) |
| SMALL_MAX | 3 | 소형 사물함 보관 개수 |
| LARGE_MAX | 6 | 대형 사물함 보관 개수 |
| MAXWAIT | 5 | 사물함 하나당 예약 대기 인원 |

헤더 파일을 바꾼 뒤에는 `make clean` 후 `make` 하는 것이 안전합니다.

## 문제 해결

| 증상 | 해결 |
|---|---|
| `crypt.h: No such file or directory` | `sudo apt install libcrypt-dev` |
| `make: command not found` | `sudo apt install build-essential` |
| `Makefile: missing separator` | Makefile의 명령 줄 앞을 공백이 아닌 Tab으로 |
| `bind: Address already in use` | 서버를 막 종료한 경우 잠시 후 다시 실행하거나 다른 포트 사용 |
| `connect: Connection refused` | 서버가 실행 중인지, IP와 포트가 맞는지 확인 |
