# LinSCP

WinSCP 스타일의 **SFTP / SCP 파일 전송 클라이언트**에 **로컬 터미널 + SSH 터미널**을 붙인 데스크톱 앱입니다.
하나의 C++17 소스를 CMake 로 **Linux / macOS / Windows** 각각에서 네이티브 빌드합니다.

- **UI**: Qt 6 Widgets (+ Qt Svg 아이콘)
- **SSH / SFTP / SCP**: libssh2
- **터미널 에뮬레이션**: libvterm (xterm-256color, truecolor)
- **로컬 셸**: Linux/macOS `forkpty()` + 로그인 셸, Windows ConPTY + PowerShell

## 주요 기능

| 영역 | 내용 |
|---|---|
| 세션 | 사이트 관리자(저장된 사이트, 비밀번호는 저장 안 함), 탭으로 여러 세션, 다시 연결, 세션 복제 |
| 보안 | `~/.ssh/known_hosts` 로 호스트 키 확인(처음: 신뢰하고 저장/이번만, 불일치: 강한 경고 + 이번만), SHA256 지문 |
| 인증 | 개인 키 파일 → ssh-agent → 기본 키(id_ed25519/ecdsa/rsa) → 비밀번호(3회) → keyboard-interactive |
| 파일 패널 | 좌: 로컬, 우: 원격. 경로 콤보(상위 경로 + 북마크), 뒤로/앞으로/상위/홈, 트리 On/Off, 자세히·목록·작은/큰 아이콘, 미리보기 창, 숨김 파일, 찾기(와일드카드) |
| 파일 작업 | 새 폴더/파일, 이름 바꾸기, 휴지통(원격은 `~/.local/share/Trash`), 영구 삭제, 속성·권한(chmod, 재귀), 내장 텍스트 편집기 |
| 선택 | 마스크 선택, 모두 선택, 반전, 해제, 같은 확장자, 선택 정보 바(개수/크기/권한/소유자) |
| 전송 | F5 / 드래그&드롭(패널 간, OS 파일 관리자 → 원격), 폴더 재귀 전송, 대기열, 일시 정지/취소, 속도·남은 시간, 원격 파일 열기(임시 폴더로 받아 기본 앱 실행) |
| 터미널 | 왼쪽 패널 아래 로컬 터미널, 오른쪽 아래 SSH 터미널. 스크롤백 5000줄, 선택·복사·붙여넣기(bracketed paste), 한글 IME 조합 표시, "현재 폴더로 cd" 버튼 |
| 상태 바 | 현재 전송 진행률·속도, 프로토콜·서버, 연결 시간 |

SCP 모드는 메타데이터를 POSIX 셸 명령(`ls -la`, `mkdir`, `mv`, `rm -rf`, `chmod`)으로 처리하므로 Linux/BSD/macOS 서버용입니다.

## 빌드

필요: CMake ≥ 3.21, C++17 컴파일러, Qt ≥ 6.2 (Widgets, Svg).
libssh2(≥ 1.9)와 libvterm(≥ 0.2)은 시스템 패키지를 먼저 찾고, 없거나 너무 오래되면 **소스를 자동으로 내려받아 정적 빌드**합니다
(libssh2 1.11.1, libvterm 0.3.3, SHA256 고정).

### Linux

```bash
# Ubuntu 24.04 / Debian 13
sudo apt install build-essential cmake ninja-build pkg-config libgl-dev \
                 qt6-base-dev qt6-svg-dev libssh2-1-dev libvterm-dev
# Fedora
sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel qt6-qtsvg-devel libssh2-devel libvterm-devel
# Arch
sudo pacman -S base-devel cmake ninja qt6-base qt6-svg libssh2 libvterm

cmake --preset linux-release
cmake --build --preset linux-release
./build/linux-release/linscp
sudo cmake --install build/linux-release     # .desktop 파일 + 아이콘 포함
```

Ubuntu 22.04 의 libvterm(0.1.x)은 너무 오래되어 자동으로 0.3.3 을 소스 빌드합니다.

### macOS

```bash
brew install cmake ninja qt libssh2 libvterm
cmake --preset macos-release
cmake --build --preset macos-release
open build/macos-release/LinSCP.app
# 배포용: macdeployqt build/macos-release/LinSCP.app -dmg
```

### Windows (MSVC + vcpkg, 권장)

1. Qt 온라인 설치기로 **Qt 6.x MSVC 2022 64-bit** + **Qt SVG** 설치 → `QTDIR` 를 예: `C:\Qt\6.8.3\msvc2022_64` 로 설정
2. vcpkg 설치 후 `VCPKG_ROOT` 설정 (libssh2 + OpenSSL 은 `vcpkg.json` 매니페스트로 자동 설치)
3. "x64 Native Tools Command Prompt for VS 2022" 에서:

```bat
cmake --preset windows-msvc-release
cmake --build --preset windows-msvc-release
%QTDIR%\bin\windeployqt build\windows-msvc-release\linscp.exe
```

### Windows (MinGW, vcpkg 없이)

Qt 설치기의 MinGW 키트만으로도 빌드됩니다. 이때 libssh2 는 소스 빌드되며 OpenSSL 이 없으면 **WinCNG** 백엔드를 씁니다
(아래 제한 사항 참고).

```bat
set QTDIR=C:\Qt\6.8.3\mingw_64
set PATH=C:\Qt\Tools\mingw1310_64\bin;%PATH%
cmake --preset windows-mingw-release
cmake --build --preset windows-mingw-release
```

## 실행

```text
linscp                                  사이트 관리자/시작 화면
linscp user@host[:port][/path]          바로 접속 (sftp:// 또는 scp:// 접두사 가능)
linscp --scp -i ~/.ssh/id_rsa user@host SCP 모드, 키 파일 지정
```

환경 변수 `LINSCP_SHELL` 로 로컬 터미널 셸을 바꿀 수 있습니다 (예: `pwsh.exe`, `/bin/zsh`).

주요 단축키: `F5` 전송, `F2` 이름 바꾸기, `F4` 편집, `F7` 새 폴더, `F9` 속성, `Del`/`Shift+Del` 휴지통/영구 삭제,
`Ctrl+F` 찾기, `F6` 패널 전환, `Ctrl+Shift+L`/`Ctrl+Shift+T` 로컬/SSH 터미널, ``Ctrl+` `` 터미널 영역 토글,
`Ctrl+Shift+C`/`V` 터미널 복사/붙여넣기 (macOS 는 ⌘C/⌘V). 전체 목록은 **도움말 → 단축키 목록 (F1)**.

## 통합 테스트

SSH/SFTP/전송 계층을 실제 서버에 대고 검사합니다 (호스트 키는 이번 실행에만 수락, known_hosts 는 건드리지 않음).

```bash
cmake -B build -DLINSCP_BUILD_TESTS=ON && cmake --build build --target linscp_itest
LINSCP_TEST_HOST=127.0.0.1 LINSCP_TEST_PORT=22 LINSCP_TEST_USER=$USER LINSCP_TEST_KEY=~/.ssh/id_ed25519 ./build/linscp_itest
```

원격 홈에 `linscp-itest-*` 폴더를 만들어 mkdir/쓰기/읽기/목록/이름 변경/chmod/3 MB 스트리밍 전송·체크섬/취소/exec/폴더 재귀 전송을
확인한 뒤 폴더를 지웁니다.

## 소스 구조

```text
src/core       FileEntry, 경로/크기/권한 포맷, 사이트 저장(QSettings)
src/ssh        SshConnection(소켓·핸드셰이크·호스트 키·인증), RemoteOps(SFTP/SCP 작업), RemoteWorker(탐색용 스레드)
src/fs         FileSource 추상화, LocalFileSource, RemoteFileSource, FileListModel(+정렬/필터 프록시)
src/transfer   TransferWorker(전송 전용 연결·스레드), TransferQueue
src/term       VTermWidget(libvterm 렌더링), LocalPty(unix/win), SshShellBackend, TerminalPanel
src/ui         MainWindow, SessionWidget, FilePane, LoginDialog, PropertiesDialog, TextEditorDialog, ...
tools          gen_icons.py (resources/icons/*.svg + linscp.qrc 생성)
```

한 세션은 SSH 연결 3개를 씁니다: 탐색용, 전송용, 셸용. 각각 자기 스레드에서 돌아서 큰 전송 중에도 탐색과 터미널이 막히지 않습니다.

## 제한 사항 / 할 일

- 이어받기(resume)와 덮어쓰기 확인 대화상자가 없습니다. 같은 이름은 덮어씁니다.
- 터미널에서 `cd` 해도 파일 패널은 따라가지 않습니다 (OSC 7 연동 미구현). 반대 방향("현재 폴더로 cd" 버튼)은 됩니다.
- Windows 에서 OpenSSL 없이 빌드하면(WinCNG) **ed25519 키와 curve25519 키 교환을 지원하지 않습니다**.
  배포 빌드는 vcpkg(OpenSSL) 를 쓰세요.
- 비밀번호는 메모리에만 있고 저장하지 않습니다 (OS 키체인 연동 미구현).
