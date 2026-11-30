# Canon PIXMA G3910 macOS 드라이버 (비공식)

캐논이 맥용 드라이버를 내놓지 않은 **PIXMA G3910**(해외명 G3010 시리즈: G3010 / G3110 / G3410 / G3415 / G3510 / G3610 / G3810 / G3915)을 macOS에서 쓸 수 있게 해 주는 네이티브 CUPS 드라이버입니다. 캐논 바이너리는 들어 있지 않고, Docker나 백그라운드 프로그램도 필요 없습니다. Apple Silicon과 Intel 맥 모두 지원합니다.

> ⚠️ 비공식 드라이버입니다. 캐논과 관련이 없으며, 실제 G3910 실물로는 아직 시험하지 않았습니다(아래 「검증 상태」 참고).

## 왜 따로 드라이버가 필요한가

이 프린터의 IEEE 1284 Device ID는 `CMD:BJRaster3,NCCe,IVEC`입니다. PWG/URF/PDF를 지원하지 않으니 AirPrint도 IPP Everywhere도 안 됩니다. 대신 **IVEC**라는 캐논 형식을 받습니다. XML 명령 사이에 표준 PWG Raster 페이지를 끼워 보내는 단순한 구조이고, 이 드라이버가 바로 그 스트림을 만들어 냅니다.

## 설치

필요한 것: macOS 11 이상, Xcode 명령줄 도구(`xcode-select --install`)

```bash
cd canon-g3910-mac
./scripts/install.sh                     # 빌드 + 설치 (관리자 암호 입력)
./scripts/add-printer.sh 192.168.0.23    # Wi-Fi: 프린터 IP
# 또는
./scripts/add-printer.sh usb             # USB 케이블
```

프린터 IP는 공유기 관리 화면에서 찾거나, 프린터의 네트워크 설정 정보 인쇄(정지 버튼과 Wi-Fi 버튼 조합, 사용설명서 참고)로 확인할 수 있습니다. 공유기에서 IP를 고정해 두는 것을 권장합니다.

### 시스템 설정에서 직접 추가하는 경우

시스템 설정 → 프린터 및 스캐너 → 프린터 추가 → **IP** 탭에서:
- 프로토콜: **HP Jetdirect – Socket**. macOS는 기본값으로 IPP를 고르는데, 이 프린터는 IPP를 지원하지 않습니다.
- 주소: 프린터 IP
- 사용: 소프트웨어 선택 → **Canon G3910 / G3010 series (native IVEC)**

## 사용

일반 앱의 인쇄 대화상자에서 다음을 설정할 수 있습니다.

| 옵션 | 값 |
|---|---|
| 용지 크기 | A4, A5, B5, 레터, 리갈, 4x6, 5x7, 8x10, L판, 엽서, 봉투 #10/DL, 명함, 정사각형 127mm, 그리고 사진 용지용 테두리 없음 버전 |
| 용지 종류 | 일반 용지, 포토 용지 플러스 광택 II, 프로 러스터, 플러스 반광택, 광택 포토 용지, 매트, 포토 용지, 봉투, 잉크젯 엽서, 엽서, 고해상도 용지 |
| 색상 모드 | 컬러 / 흑백 (프린터 기능 → 색상 모드. IPP `print-color-mode=monochrome` 도 흑백으로 처리) |

테두리 없음 인쇄는 사진 용지에서만 됩니다. 프린터가 일반 용지·봉투·고해상도 용지의 테두리 없음 인쇄를 거부하기 때문에, 이 조합을 고르면 드라이버가 자동으로 테두리 있는 인쇄로 바꿉니다.

### 유지보수

시스템 설정 → 프린터 → 옵션 및 소모품 → 유틸리티에서 「프린트 헤드 청소」와 「테스트 페이지 인쇄(노즐 체크)」를 쓸 수 있습니다. 터미널에서도 할 수 있습니다.

```bash
./scripts/maintenance.sh nozzle        # 노즐 체크 패턴 (A4 일반 용지 넣고)
./scripts/maintenance.sh clean         # 헤드 클리닝 (전체)
./scripts/maintenance.sh clean-black   # 검정만
./scripts/maintenance.sh clean-color   # 컬러만
./scripts/maintenance.sh deepclean     # 딥 클리닝 (잉크 많이 소모)
```

### 제거

```bash
./scripts/uninstall.sh
```

여러 대의 맥에 설치하려면 `./scripts/build-pkg.sh`로 `.pkg`를 만든 뒤 `sudo installer -pkg dist/CanonG3910Mac-1.0.0.pkg -target /`로 설치하세요.

## 지원하지 않는 것

- **스캔**: 이 드라이버는 인쇄 전용입니다. 스캔은 VueScan(유료)이나, 맥의 「이미지 캡처」에서 인식되는지 확인해 보세요.
- 양면 인쇄 (프린터에 양면 장치가 없음), 인쇄 품질 선택, 잉크 잔량 표시
- 헤드 정렬 (G3010 maintenance capability에 자동 정렬이 없어서 넣지 않음)

## 검증 상태

| 항목 | 상태 |
|---|---|
| 프로토콜 사양 | 캐논 cnijfilter2(리눅스 드라이버) 소스와 G3010 PPD에 들어 있는 capability XML로 확정 |
| 출력 스트림 구조·옵션 매핑·픽셀 | 자동 테스트 1186개 통과 (`tests/`) |
| 실제 CUPS 경로 (PPD → RIP → 필터 → 백엔드) | 리눅스 CUPS 2.4에서 PDF 인쇄 작업으로 확인 |
| macOS에서 빌드·실행 | **미확인**: 작성 환경에 맥이 없었습니다 |
| G3910 실물 인쇄 | **미확인** |

첫 인쇄는 A4 일반 용지 한 장짜리 문서로 해 보세요. 문제가 생기면 다음 명령으로 로그를 확인할 수 있습니다.

```bash
sudo cupsctl --debug-logging
lp -d Canon_G3910 문서.pdf
log show --last 5m --predicate 'process == "cupsd"' | grep -i -E 'canonij|error'
```

## 구조

```
src/rastertocanonijg3910.c  CUPS 래스터 → IVEC + PWG Raster (인쇄)
src/cmdtocanonijg3910.c     CUPS 명령 → IVEC 유지보수 작업
src/ivec.c, ivec.h          IVEC XML 명령 블록
src/pwgwrite.c              PWG Raster 인코더 (캐논과 같은 헤더)
src/g3910_tables.h          용지/매체 표 (캐논 PPD + capability에서 추출)
ppd/generate_ppd.py         PPD 생성기 → ppd/canon-g3910-mac.ppd
scripts/                    설치·프린터 추가·유지보수·제거·pkg 빌드
tests/                      자동 테스트 (리눅스/맥 공용, `make test`)
docs/protocol.md            프로토콜 분석 정리
```

## 라이선스와 출처

GPL-2.0-or-later. 다음을 참고했습니다.

- Canon **cnijfilter2** (IJ Printer Driver for Linux, GPL-2): G3010 PPD의 용지 치수와 capability 정보, tocnpwg의 크기 조정 알고리즘(포팅함), tocanonij의 옵션 처리 흐름
- **sendlan/cnijfilter2-loong64**: cnijfilter2의 비공개 라이브러리(libcnbpcnclapicom2)를 다시 구현한 프로젝트. IVEC 명령 템플릿과 ID→문자열 표의 근거
- **fzhnet/canon-gm2080-macos** (MIT): 같은 방식으로 Canon GM2080용 맥 드라이버를 만든 프로젝트. 캐논 정식 드라이버 출력을 캡처해 얻은 블록 형식을 교차 확인하는 데 썼습니다

Canon, PIXMA, IVEC는 Canon Inc.의 상표입니다.
