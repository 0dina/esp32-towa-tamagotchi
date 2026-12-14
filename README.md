# ESP32 토와 다마고치

토코야미 토와를 모티브로 한 64 × 64 픽셀 캐릭터를 OLED에 표시하는 육성 장치이다. 버튼 세 개로 밥주기, 놀아주기, 청소를 조작하고, 조도센서로 수면과 기상을, PIR 센서로 인사 동작을 제어한다.

**최종 펌웨어 v1.2.** 백색 LED 1개, 조작 버튼 3개, AO 조도 입력을 사용하며 부저는 없다. 2026-12-07 조도센서 교체 후 자동 수면·기상 동작을 확인하였다.

![토와 다마고치 배선도](docs/images/wiring.png)

## 파일 안내

| 경로 | 내용 |
|---|---|
| [towa_pet/towa_pet.ino](towa_pet/towa_pet.ino) | Arduino 진입점 |
| [towa_pet/pet_app.cpp](towa_pet/pet_app.cpp) | 하드웨어 입력, 화면, LED, 저장 처리 |
| [towa_pet/pet_logic.h](towa_pet/pet_logic.h) | 핀과 시간 설정, 상태 및 관리 수치 로직 |
| [towa_pet/pet_tests.h](towa_pet/pet_tests.h) | 기기에서 실행하는 제어 로직 자체 검사 |
| [towa_pet/towa_expressions.h](towa_pet/towa_expressions.h) | 표정 비트맵 |
| [towa_pet/towa_animation.h](towa_pet/towa_animation.h) | 상태별 애니메이션 |
| [diagram.json](diagram.json) | 최종 핀 기준 Wokwi 배선도 |
| [docs/HARDWARE.md](docs/HARDWARE.md) | 부품과 전원 연결 |
| [docs/VALIDATION.md](docs/VALIDATION.md) | 빌드, 실물 동작 및 센서 교체 후 확인 결과 |
| [docs/report.docx](docs/report.docx) | 한국어 제작 보고서 |

## 핀 연결

| 부품 | ESP32 핀 | 연결 |
|---|---|---|
| OLED SDA / SCL | GPIO21 / GPIO22 | VCC 3.3 V, 공통 GND |
| 조도센서 AO | GPIO34 | VCC 3.3 V, DO 미사용 |
| HC-SR501 PIR OUT | GPIO25 | VCC는 USB 전원 사용 시 VIN의 약 5 V |
| FEED 버튼 | GPIO32 | 반대편 GND, 내부 풀업 |
| PLAY 버튼 | GPIO33 | 반대편 GND, 내부 풀업 |
| CLEAN 버튼 | GPIO26 | 반대편 GND, 내부 풀업 |
| 백색 LED | GPIO18 | GPIO → 1 kΩ → 애노드(+), 캐소드(−) → GND |

브레드보드 위쪽 양극은 3.3 V, 아래쪽 양극은 5 V이다. **두 양극 레일은 분리하고 GND 레일만 서로 연결한다.** GPIO19, GPIO23, GPIO27은 사용하지 않는다.

## 조작과 환경 반응

| 입력/상태 | 동작 |
|---|---|
| FEED | FOOD +20, MOOD +3, CLEAN −2, 약 1.33초 식사 |
| PLAY | MOOD +20, FOOD −4, CLEAN −3, 약 1.13초 놀이 |
| CLEAN | CLEAN +30, MOOD +5, 약 1.40초 청소 및 거품 |
| 밝은 상태 | 기본 표정과 눈 깜박임, 작은 움직임 |
| 어두움 | 2초 유지 후 졸림, 추가 3초 후 수면 |
| 밝아짐 | 밝음 기준을 0.8초 유지하면 기상 |
| PIR 새 감지 | 깨어 있는 경우 약 0.93초 인사 |

- 화면 갱신 간격은 33 ms, 애니메이션 재생 속도는 원본의 1.5배이다. 확정한 캐릭터 비트맵을 그대로 사용한다.
- 조도 판단은 12비트 ADC 원시값을 사용한다. `1986` 초과를 어두움, `1489` 미만을 밝음으로 판단하고 중간에서는 상태를 유지한다.
- PIR은 부팅 후 60초간 준비한다. 신호가 계속 HIGH인 동안 인사를 반복하지 않으며, 인사 간격은 최소 2초이다. 행동 중 감지는 최대 2초간 보관한다. 수면 상태에서는 인사하지 않는다.
- 잠든 중에도 버튼을 누르면 해당 행동을 표시하며, 행동이 끝나면 주변 밝기에 따른 상태로 돌아간다.
- LED는 깨어 있을 때 켜지고, 행동 중에는 빠르게 점멸한다. 관리 수치 중 하나라도 25 이하이면 느리게 점멸하며, 행동이 없는 어두운 상태에서는 꺼진다.

## 관리 수치와 저장

수치는 0~100 범위이다. 저장된 값이 없으면 FOOD 75, MOOD 75, CLEAN 85로 시작한다. 밝은 상태에서 1분마다 FOOD −2, MOOD −1, CLEAN −1을 적용하며, 어두운 상태에서는 FOOD −1, MOOD +1, CLEAN −1을 적용한다.

Preferences/NVS에 바뀐 수치를 주기적으로 저장한다. 행동 후에는 일정 지연을 두고 저장하며, 저장되기 전에 전원을 끄면 마지막 변경은 남지 않을 수 있다. 전원이 꺼져 있는 동안의 시간은 수치에 반영하지 않는다. 사망이나 게임 종료 상태는 구현하지 않았다.

## 빌드 및 실행

검증 환경은 **Arduino CLI 1.6.0, ESP32 Arduino 코어 3.3.12**, 보드 식별자는 `esp32:esp32:esp32`이다. 라이브러리 버전은 [project.json](project.json)에 고정하였다. PlatformIO는 필요하지 않다.

### Windows와 VS Code

1. [Arduino CLI](https://docs.arduino.cc/arduino-cli/installation/)를 설치하고 `arduino-cli version`이 실행되도록 PATH에 추가한다.
2. 이 저장소의 루트 폴더를 VS Code에서 연다.
3. **터미널 → 작업 실행 → ESP32: Setup**으로 보드 패키지와 라이브러리를 설치한다. 최초 설치 시 인터넷 연결이 필요하다.
4. **Ctrl+Shift+B** 또는 **ESP32: Build**로 컴파일한다.
5. 보드 본체 USB를 연결한 뒤 **ESP32: Ports**로 포트를 확인한다.
6. **ESP32: Upload**를 실행하고 실제 포트를 입력한다. Upload는 빌드를 먼저 수행한다.
7. **ESP32: Monitor**에서 115200 baud 출력을 확인한다. 업로드 전에는 시리얼 모니터를 종료한다.

PowerShell에서도 같은 작업을 실행할 수 있다.

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\esp32.ps1 -Action Setup
powershell -ExecutionPolicy Bypass -File .\tools\esp32.ps1 -Action Build
powershell -ExecutionPolicy Bypass -File .\tools\esp32.ps1 -Action Ports
powershell -ExecutionPolicy Bypass -File .\tools\esp32.ps1 -Action Upload -Port COM5
powershell -ExecutionPolicy Bypass -File .\tools\esp32.ps1 -Action Monitor -Port COM5
```

`COM5`는 예시이며 PC에 따라 다르다. CLI가 PATH에 없으면 각 명령에 `-CliPath "Arduino CLI 실행 파일 경로"`를 추가한다. 기존 Arduino 설정을 사용할 때는 `-ConfigPath "설정 파일 경로"`를 지정할 수 있다. 저장소에는 개인 PC의 절대 경로나 설치된 컴파일러를 포함하지 않았다.

### Arduino IDE 및 다른 운영체제

Arduino IDE에서 ESP32 보드 패키지 3.3.12와 위 라이브러리 버전을 설치하고, 아래에 표시한 `.ino`를 연다. 보드는 **ESP32 Dev Module**, 시리얼 통신 속도는 **115200**으로 선택한다. macOS/Linux에서는 Arduino CLI의 `core install`, `lib install`, `compile`, `upload`를 사용할 수 있다. Windows 외 환경은 이번 제출 검증 범위에 포함하지 않았다.


열 파일: **`towa_pet/towa_pet.ino`**. 같은 폴더의 `.cpp`, `.h` 파일을 모두 함께 유지해야 한다. 라이브러리는 Adafruit BusIO 1.17.4, Adafruit GFX Library 2.0.0, Adafruit SSD1306 2.5.18이다. Preferences는 ESP32 코어에 포함된다.

## 시리얼 진단

통신 속도는 115200 baud이다. 부팅 시 자체 검사 결과가 출력되고 2초마다 센서와 상태를 기록한다.

| 문자 | 기능 |
|---|---|
| `?` | 현재 상태 출력 |
| `l` | GPIO34 ADC 최소/최대/평균과 전압 진단 |
| `t` | 하드웨어 상태와 저장값을 바꾸지 않는 자체 검사 |
| `v` | 7가지 화면 상태를 10.5초간 미리보기 |
| `a` | 자동 밝기 모드 활성화 |
| `w` | 점검용 수동 깨어 있기 모드 |

`a`와 `w`의 설정은 저장된다. 자동 수면이 필요하면 `a`를 입력하고 `lightAuto=1`인지 확인한다.

## Wokwi 사용

VS Code에서는 먼저 빌드한 후 Wokwi 확장의 **Wokwi: Start Simulator**를 실행한다. `wokwi.toml`은 `build/towa_pet.ino.bin`과 `.elf`를 참조한다. 확장의 계정 및 이용 설정은 Wokwi 안내를 따른다.

웹 편집기에서는 ESP32 프로젝트를 만들고 `towa_pet` 폴더의 모든 소스 파일, `diagram.json`, `libraries.txt`를 넣는다. 웹 편집기의 시작 파일명에 맞춰 `towa_pet.ino`를 `sketch.ino`로 옮겨도 되며 내용은 유지한다. 버튼 단축키는 `1`, `2`, `3`이다. 조도센서의 lux를 바꾸고 PIR의 **Simulate Motion**으로 입력을 시험한다. PIR 준비 시간 60초를 기다려야 한다.

## 검증 및 자료

실물 OLED와 버튼 세 개, PIR 인사, 조도센서 교체 후 수면·기상, NVS 쓰기 성공을 확인하였다. 새 제출본의 컴파일 결과와 확인 범위는 [검증 기록](docs/VALIDATION.md)을 참고한다. 보고서는 센서 교체 확인 전 작성본이며, 최신 실물 확인 내용은 검증 기록에 보완하였다.

캐릭터는 토코야미 토와를 모티브로 한 개인 학습·과제용 표현이다. 원작 캐릭터의 권리가 이전되는 것은 아니며 이 저장소에는 별도 오픈소스 재배포 라이선스를 부여하지 않았다.
