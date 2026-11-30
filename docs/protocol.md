# G3910 / G3010 시리즈 IVEC 프로토콜 정리

## 1. 모델 확인

- G3910은 G3010 시리즈의 한국 판매명입니다. VueScan 문서에 따르면 같은 기기가 G3010, G3012, G3110, G3111, G3310, G3410, G3411, G3415, G3510, G3610, G3810, G3915로도 팔렸습니다.
- 캐논 리눅스 드라이버 cnijfilter2 5.60 이상에 `canong3010.ppd`가 있습니다.
- PPD 안의 인코딩 블록(`*% #CNIJ-...>`)은 16진 문자를 a–p로 쓰고 0x39와 XOR한 형식입니다. 디코딩하면 다음이 나옵니다.
  - `CNIJ-DEVCE-INFO`: `MFG:Canon;CMD:BJRaster3,NCCe,IVEC;SOJ:CHMP;MDL:G3010 series;...;CID:CA_IVEC1TYPE4_IJP;`
  - `CNIJ-IVEC-CAPABILITY`: 인쇄 capability XML. `support_data_format = JPEG,RAW,JPEGPAGE,PWGRaster`이고 `host_environment`와 `datetime` 요소가 있으며, `duplexprint`는 없습니다
  - `CNIJ-IVEC-CAPABILITY-MAINTENANCE`: Cleaning(regular/deep/choke × all/group1/group2), TestPrint(nozzle_check 등)

## 2. 작업 스트림

길이 접두사, 체크섬, 이스케이프가 전혀 없습니다. XML 문서들이 그냥 이어지고, `SendData` 뒤에는 정확히 `datasize` 바이트의 PWG Raster가 따라옵니다.

```
StartJob            servicetype=print, jobID=00000002, bidi=0,
                    vcn:forcepmdetection=OFF, jobname/username/computername 빈 요소,
                    job_description=<CUPS job UUID>, vcn:host_environment=linux
SetJobConfiguration mismatch_mode=none, datetime=YYYYMMDDhhmmss (로컬 시각)
SetConfiguration    papersize, papertype, borderlessprint, printcolormode, duplexprint
  ┌ VendorCmd       vcn:ijoperation=SetPageConfiguration, vcn:nextpage=ON (마지막 페이지만 OFF)
  │ SendData        format=PWGRaster, datasize=N
  └ <PWG Raster 한 페이지, N 바이트>           … 페이지마다 반복
EndJob
```

- jobID: 캐논 드라이버는 IVEC 프린터에 항상 `00000002`를 보냅니다(`CN_START_JOBID2`). CUPS 작업 번호는 쓰지 않습니다.
- `host_environment`: capability 목록에 `mac`도 있지만, 캐논 리눅스 드라이버가 보내는 값과 바이트 단위로 같게 하려고 `linux`를 보냅니다.
- `duplexprint`: 캐논 라이브러리는 capability와 관계없이 Duplex=None일 때 `OFF`를 넣습니다. 그대로 따릅니다.

## 3. 페이지 데이터

- PWG Raster(`RaS2`), 페이지마다 독립된 스트림입니다.
- 8-bit sRGB(색공간 19), 3채널, chunked, 600 dpi입니다.
- 흑백 인쇄도 데이터는 RGB 그대로 보내고 `printcolormode=monochrome`만 바꿉니다. G3010은 tocnpwg의 optimization이 꺼진 모델이라 캐논 드라이버도 이렇게 합니다.
- 크기는 용지 전체가 아니라 **인쇄 가능 영역**입니다(PPD의 `*%CNSizeToPrintArea`, capability의 `printarea_border(less)`). 예를 들어 A4는 4800×6826, A4 테두리 없음은 5092×7181입니다.
- 크기 조정: 입력 래스터를 인쇄 가능 영역 안에 가로세로 비율을 유지해 맞추고 가운데 정렬하며, 빈 곳은 흰색으로 채웁니다. 최근접 이웃 방식이고, 단계 계산은 tocnpwg의 `ComputeDestinationSize`/`h_extend`와 같습니다. 수학적으로는 `round_half_up(i·(src−1)/(dst−1))`에 해당하며, 테스트가 이 식으로 픽셀 단위 검증을 합니다.
- PWG 헤더는 캐논 tocnpwg와 같은 필드만 채웁니다. MediaClass="PwgRaster", TotalPageCount=1, AlternatePrimary=0xFFFFFF이고, ImageBox(cupsInteger[3..6])는 캐논 방식(bbox×dpi, ÷72 없음)을 따릅니다.

## 4. 용지/매체 표

| PPD PageSize | IVEC papersize | 인쇄 영역(px) |
|---|---|---|
| A4 / A4.bl | iso_a4_210x297mm | 4800×6826 / 5092×7181 |
| A5 | iso_a5_148x210mm | 3335×4771 |
| B5 | jis_b5_182x257mm | 4138×5881 |
| Letter / .bl | na_letter_8.5x11in | 4800×6411 / 5232×6765 |
| legal | na_legal_8.5x14in | 4800×8211 |
| 4x6 / .bl | na_index-4x6_4x6in | 2239×3411 / 2532×3765 |
| 5x7in / .bl | na_5x7_5x7in | 2839×4011 / 3132×4365 |
| 8x10 / .bl | custom_canon_203x254mm | 4639×5811 / 4932×6165 |
| l / .bl | custom_canon_89x127mm | 1941×2811 / 2234×3165 |
| Postcard / .bl | jpn_hagaki_100x148mm | 2201×3307 / 2494×3661 |
| envelop10p | na_number-10_4.125x9.5in | 2314×4825 |
| envelopdlp | iso_dl_110x220mm | 2437×4322 |
| businesscard / .bl | custom_canon_55x91mm | 1138×1960 / 1431×2314 |
| square127 / .bl | custom_canon_127x127mm | 2716×2716 / 3132×3165 |

| PPD MediaType | IVEC papertype | 테두리 없음 |
|---|---|---|
| plain | stationery | ✗ |
| glossygold | custom-media-type-canon-3 | ✓ |
| luster | custom-media-type-canon-17 | ✓ |
| semigloss | custom-media-type-canon-6 | ✓ |
| glossypaper | custom-media-type-canon-14 | ✓ |
| matte | custom-media-type-canon-15 | ✓ |
| photopaper | photographic | ✓ |
| envelope | custom-media-type-canon-18 | ✗ |
| ijpostcard | custom-media-type-canon-11 | ✓ |
| postcard | custom-media-type-canon-12 | ✓ |
| highres | custom-media-type-canon-9 | ✗ |

인쇄 영역 23개는 PPD 값과 capability 값이 모두 일치합니다. papertype 11개도 모두 capability 목록에 있습니다.

## 5. 유지보수 작업

```
StartJob (servicetype=maintenance, forcepmdetection 없음, host_environment=linux)
SetJobConfiguration (servicetype=maintenance, datetime)
Cleaning  <inkgroup>all|group1|group2</inkgroup><type>regular|deep</type><jobID/>
  또는 TestPrint <type>nozzle_check</type><jobID/>
EndJob
```

`group1`이 검정이고 `group2`가 컬러라는 대응은 캐논 UI(딥 클리닝에 「검정」만 따로 있음)와 capability(deep은 all과 group1만 허용)를 보고 추정한 것입니다.

## 6. 전송

- 네트워크: raw TCP 9100(macOS에서는 「HP Jetdirect – Socket」, `socket://IP:9100`). IPP(631)는 없습니다.
- USB: macOS 기본 usb 백엔드를 씁니다. 캐논 리눅스 백엔드(cnijbe2)도 같은 스트림을 그대로 씁니다(bidi=0). 실물로는 확인하지 못했습니다.
