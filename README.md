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
# 배포용: 이미 빌드한 앱으로 설치 프로그램과 DMG 생성
bash make_mac_package.sh
```

### macOS 설치 프로그램 만들기와 배포

프로젝트 루트의 `make_mac_package.sh`는 기존 `build/macos-release/LinSCP.app`을
**복사해서** 패키징합니다. 원본 빌드에는 손대지 않으며, Qt 플러그인과 libssh2,
OpenSSL 등 앱이 사용하는 비시스템 동적 라이브러리를 `macdeployqt`로 포함합니다.
받는 Mac에는 Homebrew나 빌드 도구를 설치할 필요가 없습니다.

```bash
bash make_mac_package.sh
# 선택: 기존 CMake 빌드를 다시 빌드한 뒤 패키징
bash make_mac_package.sh --build
# 다른 빌드/Qt 설치를 사용하는 경우
bash make_mac_package.sh --app /path/to/LinSCP.app \
    --macdeployqt /path/to/Qt/bin/macdeployqt --output-dir dist
```

`--build-dir`로 빌드 폴더를 지정할 수 있으며, `--help`에서 전체 옵션을 확인할 수 있습니다.
가능하면 빌드 캐시에 기록된 Qt의 배포 도구를 자동 선택합니다.

`dist/`에 버전과 CPU 아키텍처가 붙은 다음 파일이 생성됩니다.

| 파일 | 받는 Mac에서 설치하는 방법 |
|---|---|
| `LinSCP-0.1.0-macos-arm64.pkg` | 더블클릭 → 설치 안내 진행 → `/Applications/LinSCP.app` 설치 (관리자 승인) |
| `LinSCP-0.1.0-macos-arm64.dmg` | 열고 `LinSCP.app`을 Applications로 드래그하거나, 안의 `.pkg` 실행 |
| `LinSCP-0.1.0-macos-arm64-SHA256SUMS.txt` | `shasum -a 256 -c …SHA256SUMS.txt`로 배포 파일 무결성 확인 |

위 이름은 Apple Silicon 단일 아키텍처 빌드 예시입니다. Intel 빌드는 `x86_64`,
양쪽 아키텍처가 모두 포함된 빌드는 실제 아키텍처 목록으로 이름을 만듭니다.
스크립트가 universal 앱으로 변환하지는 않습니다. **대상 CPU를 지원하는 Qt와
모든 라이브러리**로 먼저 빌드해야 합니다. 지원되는 macOS 버전도 CMake의 `11.0`
설정만으로 정해지지 않고 포함된 Qt 등 모든 바이너리의 최소 요구 버전에 따라 달라집니다.
지원할 가장 오래된 macOS와 호환되는 의존성으로 빌드하세요.

스크립트는 외부 라이브러리 경로/누락 및 아키텍처를 검사하고, 앱을 ad-hoc 서명한 뒤
`--version` 실행과 DMG 검증을 수행합니다. SCP 서버 연결 테스트를 대신하지는 않습니다.
기존 앱을 종료한 뒤 설치하고 Applications에서 실행하세요. 제거하려면
`/Applications/LinSCP.app`을 삭제하면 됩니다. 사용자 설정은 보존됩니다.

**공개 배포 주의:** 기본 패키지는 Developer ID 서명·Apple 공증을 하지 않으므로,
다른 Mac에서 Gatekeeper가 차단할 수 있습니다. 신뢰하는 본인 빌드에 한해 macOS가
허용하는 경우 시스템 설정 → 개인정보 보호 및 보안 → 확인 없이 열기를 사용하세요.
Gatekeeper를 비활성화하지 마세요. 일반 사용자에게 경고 없이 배포하려면
Developer ID Application/Installer 인증서 서명 및 Apple 공증이 별도로 필요합니다.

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

## Linux 패키지 만들기와 배포 (Ubuntu 계열)

빌드한 PC(예: Xubuntu)에서 패키지를 만들고, 다른 Ubuntu PC 에서는 **빌드 도구 없이** 설치합니다.
세 가지 형식을 한 번에 만듭니다.

| 파일 | 크기 | 받는 쪽에서 하는 일 | 특징 |
|---|---|---|---|
| `linscp_0.1.0_amd64.deb` | 작음 (~1 MB) | `sudo apt install ./linscp_0.1.0_amd64.deb` | Ubuntu 정식 방식. 필요한 Qt/libssh2/libvterm 을 apt 가 자동 설치. **인터넷 필요** |
| `linscp-0.1.0-ubuntu24.04-x86_64.run` | 큼 (~40 MB) | `bash linscp-…run` | 파일 하나로 설치. Qt 등 라이브러리 포함 → **인터넷·관리자 권한 없이** 설치 |
| `linscp-0.1.0-ubuntu24.04-x86_64.tar.gz` | 큼 (~40 MB) | 압축 풀고 `./install.sh` | `.run` 과 같은 내용. 설치 없이 `./linscp.sh` 로 바로 실행도 가능 |

어느 것을 줄지 모르겠다면: 인터넷이 되는 Ubuntu 에는 `.deb`, 그 외(오프라인, 관리자 권한 없음, Linux Mint 등)에는 `.run`.

### 1) 패키지 만들기 (빌드한 PC 에서, 한 번)

```bash
sudo apt install dpkg-dev            # .deb 생성에 필요한 dpkg-shlibdeps
cd linscp                            # 소스 폴더
bash packaging/linux/make-package.sh # 빌드 + .deb + .tar.gz + .run 생성
ls dist/
#   linscp_0.1.0_amd64.deb
#   linscp-0.1.0-ubuntu24.04-x86_64.run
#   linscp-0.1.0-ubuntu24.04-x86_64.tar.gz
#   SHA256SUMS
```

옵션:

| 옵션 | 의미 |
|---|---|
| `--deb` / `--portable` | 하나만 만들기 (`--portable` = .tar.gz + .run) |
| `--system-qt` | Qt 등을 넣지 않은 작은 휴대용 패키지. 받는 쪽에서 `./install.sh --deps` 로 apt 설치 |
| `--maintainer "이름 <메일>"` | .deb 의 Maintainer 항목 (배포 전 꼭 바꾸세요) |
| `--no-build` | 이미 빌드된 `build/package` 재사용 |

스크립트가 하는 일은 다음과 같습니다.
1. Release 로 빌드합니다.
2. `cpack -G DEB` 로 .deb 를 만듭니다. 의존성은 `dpkg-shlibdeps` 가 자동으로 계산합니다.
3. 휴대용 패키지를 만듭니다. 실행 파일이 쓰는 Qt/libssh2/libvterm/ICU 라이브러리와 Qt 플러그인을 `lib/`, `plugins/` 에 복사합니다.
   - 화면(xcb/wayland), 한글 입력(ibus/fcitx), 이미지 형식 플러그인이 들어갑니다.
   - glibc, X11, OpenGL, fontconfig, OpenSSL 처럼 모든 Ubuntu 데스크톱에 있는 기본 라이브러리는 넣지 않습니다. OpenSSL 은 보안 업데이트를 받도록 시스템 것을 씁니다.
4. 만든 패키지로 `--version` 을 실행해 보는 자체 점검을 합니다.

휴대용 패키지 안의 구성:

```text
linscp-0.1.0-ubuntu24.04-x86_64/
├── install.sh      설치 스크립트
├── uninstall.sh    제거 스크립트 (설치 폴더에 복사됨)
├── linscp.sh       실행 스크립트 (lib/, plugins/ 를 찾아 bin/linscp 실행)
├── INSTALL.txt     초보자용 안내
├── BUILDINFO       버전, 아키텍처, 빌드한 OS/glibc
├── bin/linscp      프로그램 (+ qt.conf)
├── lib/            포함된 라이브러리
├── plugins/        Qt 플러그인
└── share/          아이콘, README
```

### 2) 호환성: 어느 Ubuntu 에서 만들어야 하나

Linux 프로그램은 **빌드한 시스템과 같거나 더 새로운 버전**에서만 실행됩니다. 기준은 glibc 버전입니다.
그래서 **지원할 가장 오래된 Ubuntu 에서 패키지를 만드세요.**

| 패키지를 만든 곳 | glibc | 휴대용(.run/.tar.gz) 실행 가능 | .deb |
|---|---|---|---|
| Ubuntu / Xubuntu 22.04 | 2.35 | 22.04, 24.04, 그 이후 | 22.04 용 (다른 버전은 각 버전에서 따로 만드는 것이 확실) |
| Ubuntu / Xubuntu 24.04 | 2.39 | 24.04 이후 | 24.04 이후 용 |

- `install.sh` 는 대상 PC 의 glibc 가 더 오래되면 경고합니다.
- 여러 버전에 확실히 배포하려면 버전별 PC 나 VM 에서 각각 `make-package.sh` 를 돌리세요. 파일 이름에 `ubuntu22.04` 처럼 버전이 붙습니다.
- Linux Mint 21.x 는 Ubuntu 22.04, Mint 22.x 는 Ubuntu 24.04 와 같습니다.
- 64비트 Intel/AMD(x86_64) 용입니다. ARM PC 용은 ARM PC 에서 만드세요.

### 3) 설치하기 (받는 사람용, 초보자 안내)

**방법 A — .deb (인터넷 되는 Ubuntu, 가장 간단)**

1. 파일 관리자에서 `linscp_0.1.0_amd64.deb` 가 있는 폴더를 엽니다 → 빈 곳 오른쪽 클릭 → **"여기서 터미널 열기"**
2. 다음을 입력하고 비밀번호를 넣습니다.
   ```bash
   sudo apt install ./linscp_0.1.0_amd64.deb
   ```
   앞의 `./` 를 꼭 붙이세요. 빠뜨리면 apt 가 인터넷 저장소에서 같은 이름을 찾습니다.
3. 프로그램 메뉴 → 인터넷 → **LinSCP**, 또는 터미널에서 `linscp`

제거: `sudo apt remove linscp`

**방법 B — .run (파일 하나, 관리자 권한 없이)**

```bash
bash linscp-0.1.0-ubuntu24.04-x86_64.run                 # 내 계정에만 설치
bash linscp-0.1.0-ubuntu24.04-x86_64.run --desktop-icon  # + 바탕 화면 아이콘
bash linscp-0.1.0-ubuntu24.04-x86_64.run --system        # 모든 사용자용 (sudo 비밀번호)
```

**방법 C — .tar.gz**

```bash
tar xzf linscp-0.1.0-ubuntu24.04-x86_64.tar.gz
cd linscp-0.1.0-ubuntu24.04-x86_64
./install.sh                 # 설치  (설치 없이 써 보기만: ./linscp.sh)
```

`install.sh` / `.run` 옵션: `--system` 모든 사용자용, `--deps` 빠진 라이브러리를 apt 로 설치, `--desktop-icon` 바탕 화면 아이콘,
`-y` 질문 없이 진행, `--help` 도움말.

### 4) 설치되는 위치와 PATH 등록 방식

| | 내 계정 설치 (기본) | 모든 사용자 설치 (`--system`) |
|---|---|---|
| 프로그램 폴더 | `~/.local/share/linscp/` | `/opt/linscp/` |
| `linscp` 명령 | `~/.local/bin/linscp` | `/usr/local/bin/linscp` |
| 프로그램 메뉴 | `~/.local/share/applications/linscp.desktop` | `/usr/local/share/applications/linscp.desktop` |
| 아이콘 | `~/.local/share/icons/hicolor/scalable/apps/linscp.svg` | `/usr/local/share/icons/hicolor/scalable/apps/linscp.svg` |
| 제거 | `~/.local/share/linscp/uninstall.sh` | `/opt/linscp/uninstall.sh` |

터미널에서 `linscp` 만 입력해 실행되는 원리는 다음과 같습니다.
- `install.sh` 가 PATH 에 포함된 폴더(`~/.local/bin` 또는 `/usr/local/bin`)에 작은 실행 파일 `linscp` 를 만듭니다. 이 파일은 설치 폴더의 `linscp.sh` 를 실행합니다.
- `linscp.sh` 는 함께 들어 있는 `lib/`, `plugins/` 를 `LD_LIBRARY_PATH` 와 `QT_PLUGIN_PATH` 에 넣고 `bin/linscp` 를 실행합니다.
- Ubuntu 는 `~/.local/bin` 폴더가 **로그인할 때 이미 있었던 경우에만** PATH 에 넣습니다. 그래서 이 폴더가 PATH 에 없으면 `install.sh` 가 `~/.bashrc` 끝에 다음 줄을 추가합니다. 제거할 때 함께 지워집니다.
  ```bash
  export PATH="$HOME/.local/bin:$PATH" # added by LinSCP installer
  ```
- 그 경우 **새 터미널을 열거나** `source ~/.bashrc` 를 한 번 실행해야 `linscp` 명령이 잡힙니다. 프로그램 메뉴는 바로 동작합니다.

같은 방식으로 다시 설치하면 이전 버전을 교체합니다(업데이트). 설정과 저장된 사이트(`~/.config/LinSCP`)는 그대로 둡니다.
제거할 때 `--purge` 를 붙이면 설정까지 지웁니다.

### 5) 문제 해결

| 증상 | 해결 |
|---|---|
| `linscp: command not found` | 새 터미널을 열거나 `source ~/.bashrc`. 아니면 `~/.local/share/linscp/linscp.sh` 로 직접 실행 |
| `bash: ./install.sh: Permission denied` | 내려받는 과정에서 실행 권한이 빠진 경우: `bash install.sh` 로 실행하거나 `chmod +x install.sh linscp.sh uninstall.sh` |
| 실행해도 창이 안 뜸 / 라이브러리 오류 | `~/.local/share/linscp/linscp.sh --check-deps` 로 빠진 라이브러리 확인 → 압축 푼 폴더에서 `./install.sh --deps` |
| `could not load the Qt platform plugin "xcb"` (.deb 설치) | `sudo apt install qt6-qpa-plugins libxcb-cursor0` |
| 터미널/입력창에서 한글이 안 써짐 | fcitx5 사용 시 `sudo apt install fcitx5-frontend-qt6`, ibus 사용 시 `sudo apt install ibus` 후 로그아웃·로그인 |
| `glibc … 오래되어` 경고 | 대상 PC 의 Ubuntu 가 빌드 PC 보다 오래됨 → 오래된 Ubuntu 에서 패키지를 다시 만들기 |
| `.deb` 설치 시 의존성 오류 | 다른 Ubuntu 버전에서 만든 .deb 입니다. 그 버전에서 만든 .deb 를 쓰거나 `.run` 사용 |

### 6) 직접 `make install` 하는 방법 (개발자용)

```bash
cmake --preset linux-release && cmake --build --preset linux-release
sudo cmake --install build/linux-release            # /usr/local/bin/linscp + 메뉴 + 아이콘
# 제거: sudo xargs rm < build/linux-release/install_manifest.txt
```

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
packaging      linscp.desktop, linux/ (make-package.sh, install.sh, uninstall.sh, linscp.sh, INSTALL.txt)
tools          gen_icons.py (resources/icons/*.svg + linscp.qrc 생성)
```

한 세션은 SSH 연결 3개를 씁니다: 탐색용, 전송용, 셸용. 각각 자기 스레드에서 돌아서 큰 전송 중에도 탐색과 터미널이 막히지 않습니다.

## 제한 사항 / 할 일

- 이어받기(resume)와 덮어쓰기 확인 대화상자가 없습니다. 같은 이름은 덮어씁니다.
- 터미널에서 `cd` 해도 파일 패널은 따라가지 않습니다 (OSC 7 연동 미구현). 반대 방향("현재 폴더로 cd" 버튼)은 됩니다.
- Windows 에서 OpenSSL 없이 빌드하면(WinCNG) **ed25519 키와 curve25519 키 교환을 지원하지 않습니다**.
  배포 빌드는 vcpkg(OpenSSL) 를 쓰세요.
- 비밀번호는 메모리에만 있고 저장하지 않습니다 (OS 키체인 연동 미구현).
