# 리눅스 프로그래밍 텀프로젝트 - 사물함 관리 시스템

서버-클라이언트 구조로 만든 사물함 관리 프로그램.
서버가 사물함 정보를 locker.db 파일에 저장해서 관리하고, 클라이언트는 소켓으로 서버에 접속해서 사물함을 사용한다.
클라이언트 여러 개 동시 접속 가능.

## 팀 소개
202012173 김상은
윤준상

## 실행 환경
Ubuntu 20.04, gcc, make

## 파일 설명
- locker_common.h : 공통으로 쓰는 상수, 구조체, 함수 선언
- locker_server.c : 서버 메인 (접속 받으면 fork, 알림 전달, 예약 처리)
- client_handler.c : 서버 자식 프로세스에서 클라이언트 요청 처리하는 부분
- locker_db.c : locker.db 읽기/쓰기, 레코드 잠금
- password.c : 비밀번호 암호화 (crypt 사용)
- message.c : 소켓으로 메시지 보내고 받는 함수
- locker_client.c : 클라이언트
- Makefile

## 컴파일 방법
gcc, make 없으면 먼저 설치

    sudo apt install build-essential

비밀번호 암호화에 crypt()를 써서 crypt.h가 필요하다. 컴파일할 때 crypt.h 없다고 나오면 이것도 설치

    sudo apt install libcrypt-dev

소스 파일 있는 폴더에서

    make

하면 locker_server, locker_client 두 개가 만들어진다.
코드 고치고 다시 컴파일할 때는 make clean 하고 make 하면 됨.

make 안 쓰고 직접 컴파일할 때는

    gcc -Wall -o locker_server locker_server.c client_handler.c locker_db.c password.c message.c -lcrypt
    gcc -Wall -o locker_client locker_client.c message.c

서버는 -lcrypt 꼭 붙여야 함 (안 붙이면 crypt 함수 못 찾는다고 에러남)

## 실행 방법
서버 먼저 실행

    ./locker_server [포트] [사물함 개수] [비밀번호 자릿수]
    예) ./locker_server 9000 8 4

- 사물함 개수는 1~30개, 비밀번호는 4~8자리 숫자
- 뒤쪽 1/4은 대형 사물함 (8개면 7, 8번)
- 처음 상태로 다시 시작하려면 뒤에 init 붙이기 (./locker_server 9000 8 4 init)

서버 창에 list 치면 사물함 현황이 나오고, 그 외 다른 말을 치면 접속한 사람 전부한테 공지로 간다.

클라이언트는 터미널 새로 열어서 실행

    ./locker_client 127.0.0.1 9000

다른 컴퓨터에서 접속할 때는 127.0.0.1 대신 서버 컴퓨터 IP 입력 (ifconfig로 확인)

접속하면 이름을 입력하는데, 예약이랑 알림을 이름으로 구분하기 때문에 사람마다 다른 이름 써야 됨.

## 기능
메인 메뉴
1. 목록 보기 - 사물함 번호, 크기, 상태 표시
2. 사용하기 - 빈 사물함 받고 비밀번호 설정 (두 번 입력해서 확인)
3. 열기 - 비밀번호 맞으면 열림
4. 예약하기 - 사용 중인 사물함에 대기 등록. 비면 알림 오고 60초 동안 먼저 쓸 수 있음

사물함 열고 나서 메뉴
1. 내용물 보기
2. 물건 넣기 (소형 3개, 대형 6개까지)
3. 비밀번호 변경
4. 반납 (물건 다 빼고 비밀번호, 사용 권한 해제)

그 외
- 비밀번호 3번 틀리면 30초 동안 잠기고 사물함 주인한테 알림 감
- 누가 사물함 열어놓고 있으면 다른 사람은 못 엶
- 다른 사람이 사물함 쓰거나 반납하면 입력 중이어도 바로 알림 뜸
- 비밀번호는 암호화해서 저장하고, 입력할 때 화면에 안 보이게 함

## 시간, 개수 바꾸기
locker_common.h에서 값 바꾸고 make clean, make 다시 하면 됨
- LOCK_SEC : 잠금 시간 (기본 30초)
- HOLD_SEC : 예약자 먼저 쓸 수 있는 시간 (기본 60초)
- MAX_FAIL : 몇 번 틀리면 잠글지 (기본 3번)
- SMALL_MAX, LARGE_MAX : 소형, 대형에 넣을 수 있는 개수 (3개, 6개)
- MAXWAIT : 사물함 하나당 예약 대기 인원 (5명)

## 오류 났을 때
- bind: Address already in use
  서버 끄고 바로 다시 켜면 나옴. 조금 기다렸다 켜거나 포트 번호 바꾸기
- connect: Connection refused
  서버가 켜져 있는지, IP랑 포트 맞는지 확인
- Makefile:...: missing separator
  Makefile 명령어 줄 앞에 스페이스 말고 탭으로 써야 됨
- crypt.h: No such file or directory
  libcrypt-dev 설치
