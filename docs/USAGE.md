# DALi Font Explorer 사용 안내

Ubuntu에서 문자열 하나를 유지한 채 폰트의 문자 지원 여부, Fontconfig의 매칭 순서, Unicode 구성, HarfBuzz 출력과 실제 렌더링을 확인하는 C++17 데스크톱 앱입니다. 시스템 폰트와 현재 로케일을 사용합니다.

[디자인 가이드](DESIGN.md) · [프로젝트 라이선스](../LICENSE) · [외부 라이브러리 안내](../THIRD_PARTY_NOTICES.md)

## 빌드와 실행

DALi 3 데스크톱 SDK를 활성화하고 `DESKTOP_PREFIX`가 SDK 설치 위치를 가리키는지 확인합니다. [기본 빌드](../README.md)와 아래 별도 디렉터리 빌드는 각각 깨끗한 소스 트리에서 시작합니다.

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$DESKTOP_PREFIX" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/dali-font-explorer
```

실행 시 X11 또는 XWayland 디스플레이와 DALi용 GL 환경이 필요합니다. CMake 3.16 이상, pkg-config, C++17 컴파일러를 사용합니다.

| pkg-config 모듈 | 용도 |
|---|---|
| `dali3-ui-foundation`, `dali3-adaptor` | DALi 창, 레이아웃, 입력, Label, 그래픽. `Actor::SetLanguage`와 `Label::SetFontVariation`을 제공하는 SDK |
| `fontconfig`, `freetype2`, `harfbuzz` | 시스템 폰트와 매칭, Face 및 비트맵, OpenType 셰이핑 |
| `icu-uc >= 70` | Unicode 속성, 분할, 양방향 처리, 정규화, 문자 이름 |

데스크톱 빌드에서는 DALi의 `CanvasView`와 `CanvasRenderer::Shape`, Ubuntu용 UTF-8 클립보드를 지원하는 Adaptor를 사용합니다. 이 환경에서 아이콘과 윤곽선은 SDK에 포함된 ThorVG 지원을 이용합니다. 앱이 직접 요청하는 그래픽 모듈은 DALi뿐입니다.

창과 입력, 텍스처 표시는 DALi 공개 API를 사용합니다. SDK의 앱 생성과 실행, 종료에는 `dali/devel-api/adaptor-framework/application.h`의 `Application`이 필요합니다. 기본 창은 `UiContext::Get().GetDefaultWindow()`로 가져옵니다.

데스크톱과 헤드리스 빌드는 같은 COLRv1 렌더러를 사용합니다. CMake가 FreeType의 Paint, ColorStop, ClipBox API를 컴파일하고 링크해 지원 여부를 확인합니다. FreeType 2.13 이상을 권장하며 빌드와 실행에 같은 FreeType을 사용하세요. 전체 Noto Color Emoji COLRv1 파일이 있으면 `-DCOLRV1_TEST_FONT=/path/to/font.ttf`를 지정해 컬러 출력과 캐시 재사용을 검사할 수 있습니다.

DALi 없이 엔진과 화면 데이터 모델만 검증할 수도 있습니다.

```bash
cmake -S . -B build-headless -DBUILD_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-headless -j4
ctest --test-dir build-headless --output-on-failure
```

Python 3과 `fc-match`가 있으면 CLI 대조 테스트가 추가됩니다. `hb-shape`도 PATH에 있으면 해당 대조 테스트가 등록됩니다. 다른 설치 경로는 CMake의 `-DHB_SHAPE=/path/to/hb-shape`로 지정할 수 있습니다. 별도 하위 버전 또는 상위 버전 CLI를 사용할 때는 해당 실행 파일용 라이브러리 경로를 `HB_CLI_LIB`에 지정합니다. 앱은 CLI 출력을 파싱하지 않습니다.

## 빠른 사용법

문자열, 픽셀 크기와 언어는 메뉴 간에 공유하며 현재 분석에 쓰는 입력만 표시합니다. 예제나 Emoji로 원문을 바꾸거나 Builder에서 Clear를 누른 뒤에는 **Restore**로 직전 문자열을 한 번 복구할 수 있습니다. 언어를 비우면 요청에서 언어를 생략합니다. Fontconfig와 HarfBuzz의 기본 언어는 다를 수 있습니다. **Samples**에서 예제를 고르거나 문자열을 직접 붙여 넣으세요. Family 필터와 Unicode 검색은 바로 요청합니다. 매칭·셰이핑처럼 연속 편집 비용이 큰 동작은 20–50ms 동안 변경을 모읍니다.

| 메뉴 | 확인할 수 있는 내용과 조작 |
|---|---|
| **Fonts** | Family, 스타일, 파일 경로와 문자, Mono, Color, Variable 조건을 조합합니다. **Advanced filters**에서 Fontconfig weight 이름이나 수치(Regular 80), 포맷, 지원 언어를 지정합니다. 왼쪽 목록은 조건에 맞는 Family를 보여 줍니다. Family를 누르면 일치하는 첫 Face가 열리며, 스타일 행에서는 같은 Family의 다른 Face도 선택할 수 있습니다. ✓ 표시는 일치하는 스타일입니다. **Details → File faces & instances**는 같은 파일에 등록된 Face와 인스턴스를 모읍니다. |
| **Fallback** | Family 또는 Alias를 입력하고 **Advanced**에서 Fontconfig의 weight, width, slant와 Trim을 조절합니다. 기본값은 80, 100, 0입니다. **Charset**은 입력 문자 집합을 요청에 추가하고 **Trim**은 정렬 후보 중 커버리지를 늘리지 않는 항목을 제거합니다. **Pipeline**은 요청, 설정 치환, 기본값 추가, 최적 Face를 요약합니다. **Full pattern**에서 셀이나 단계 제목을 누르면 값과 타입, 바인딩을 볼 수 있습니다. 치환된 Family 우선순위와 **Candidates**의 실제 정렬 순서는 다를 수 있습니다. **Candidates**에서 후보를 선택해 파일, Index, 언어, 커버리지와 단독 셰이핑을 확인하고 **Open face**로 이동합니다. |
| **Unicode** | **String Inspector → Code points**에서 바이트, UTF-16 단위, 코드 포인트, 확장 자소 클러스터 수와 오프셋을 확인합니다. **Show invisibles**는 표시만 바꿉니다. **Graphemes & runs**는 자소, Script 속성 구간과 논리적 Bidi 구간을 분리합니다. **Characters**에서는 `U+1F600`, `0x1F600`, 실제 문자나 영문 이름을 검색합니다. **All**로 미할당과 surrogate를 포함한 전체 범위를 열 수 있습니다. **Characters**와 **Emoji**는 Grid로 전환할 수 있습니다. 이모지 격자는 컬러 폰트의 실제 단일 글리프를 우선하며 목록과 확대 보기는 DALi Label로 그립니다. Emoji 18.0 카탈로그에서 이름, 코드 포인트 열, 그룹, 도입 버전과 표기 형식을 조합해 검색합니다. 격자의 출처는 확대 보기 밑에 표시합니다. |
| **Shaping** | 기본적으로 선택된 Face를 사용합니다. **Advanced**에서 파일과 전체 Index를 직접 지정하거나 **Pin**으로 고정하고 **Auto**로 해제합니다. Script는 `Latn`, `Arab` 등 4자 코드, 방향은 `ltr`, `rtl`, `ttb`, `btt`, 레벨은 0–2입니다. 기능 버튼은 기본 → 꺼짐 → 켜짐 순으로 바뀝니다. `liga=0,kern=0` 형식도 지원합니다. 결과 행을 누르면 실제 글리프 메트릭이 열립니다. |
| **FontConfig** | 버전, 폰트·캐시 디렉터리, 설정 목록, 환경 변수와 시스템·앱 패턴 수를 확인합니다. **Rule files**에서 파일명이나 XML 내용을 검색합니다. 텍스트 검색만으로 규칙의 실행 여부를 판정할 수 없습니다. **Custom configuration**에서 완전한 XML 경로를 넣고 **Load & use**를 누릅니다. **Compare with System**은 Fallback의 같은 입력으로 Family 우선순위, 매칭, 글리프와 후보 순서를 비교합니다. **System**으로 돌아가도 설정은 남습니다. **Unload**로 해제합니다. |
| **Settings** | 현재 UI 서체와 배율을 확인합니다. Reset to 100%로 배율을 복원하고 Refresh fonts로 시스템 목록을 새로 읽습니다. |

### 이모지 조합 확인

**Fonts → Sequences**에서 선택한 Face로 입력 전체를 한 번에 셰이핑합니다. 폰트가 단색이어도 사용할 수 있습니다. **Glyphs**에서는 한 글리프의 윤곽과 메트릭을 확인합니다.

* 이름, 실제 문자열이나 `U+1F469 200D 1F4BB`를 검색합니다. **Type**에서 ZWJ, 국가 깃발(Flag), 지역 깃발(Tag), 키캡 등을 고릅니다. **Skin tones**는 피부색을 포함하는 ZWJ 조합까지, **Modifier**는 공식 Modifier Sequence만 보여 줍니다.
* 기본 목록과 **Versions**의 분모는 fully-qualified 입력입니다. 버전 행을 누르면 그 버전에 추가된 항목만 보입니다. **Fully-qualified** 메뉴에서 다른 표기와 **VS15 / VS16**을 볼 수 있습니다. 별도의 Emoji 버전이 없는 표준 변형에는 버전을 표시하지 않습니다.
* **Custom**에 실제 문자열 또는 `U+`로 시작하는 공백 구분 16진수 열을 입력합니다. 입력은 최대 256개 코드 포인트입니다. 표준 변형이 있는 문자에서는 Base, VS15, VS16 칸을 눌러 각각의 결과를 봅니다. **No cmap 14**는 변형 서브테이블이 없는 경우이고, **No UVS**는 해당 서브테이블에 이 조합의 매핑이 없는 경우입니다. 같은 글리프가 나와도 선택자가 무시됐다고 단정할 수 없습니다.
* **Single**과 **Multiple**은 HarfBuzz 출력 개수입니다. 같은 대체 글리프를 여러 입력에 쓸 수도 있고, 여러 글리프를 겹쳐 표현할 수도 있습니다. **Missing**은 GID 0이 관측된 경우입니다. 출력이 없거나 폭이 0인 글리프와 기본 무시 문자가 섞여 모호한 경우는 **Unclear**로 따로 셉니다.
* **Matches separate parts**는 따로 셰이핑한 부분들과 GID, 이동량, 오프셋이 같고 실제 잉크 영역이 가로로 분리된 경우입니다. 비교에서만 이동량과 잉크가 모두 없는 글리프를 뺍니다. 문자열을 나누면 문맥도 바뀌므로 결과는 조합 여부를 해석하는 단서로 사용하세요.
* **Shared GID**는 같은 GID로 출력된 fully-qualified 항목 수입니다. 설명을 누르면 예시를 볼 수 있습니다. 기본 문자와 피부색 한 개를 조합한 경우에는 현재 크기의 미리보기 픽셀도 기본형과 비교합니다. **Same preview**는 화면에 보이는 픽셀이 있고 선택한 크기에서 축소 전 비트맵까지 같은 경우에만 표시합니다.
* 목록과 확대 보기는 지정한 Face로만 그립니다. 색상, 빈 비트맵, SVG 또는 COLRv1 페인트 미지원 등은 실제로 그려 본 결과입니다. Unicode → Emoji의 시스템 폰트 대체 결과와 다를 수 있습니다.
* **Report**는 입력, Face와 셰이핑 조건, 글리프별 바이트 클러스터, 이동량, 오프셋, 래스터 결과와 비교 근거를 복사합니다. **ink**는 미리보기 축소 전 글리프 원점에서 오른쪽과 아래쪽으로 측정한 픽셀 경계입니다. GID 버튼은 **Glyphs**로, **Shape →**는 같은 폰트와 문자열로 **Shaping**을 엽니다. 언어, Script, 방향, Feature와 클러스터 수준은 Shaping과 공유합니다. 축은 Fonts에서 선택한 값을 사용합니다.

### 재현하기 좋은 분석 흐름

* **글리프 확인** · Unicode → Characters에서 `U+0041`을 검색하고 **Supporting fonts**를 누릅니다. 원문은 유지되며 현재 Face가 지원하지 않으면 실제 cmap에 문자가 있는 첫 일치 Face로 바뀝니다. **Glyphs**의 우측 이미지를 누르면 확대됩니다. 청록색은 원점과 베이스라인, 분홍색은 가로 advance, 파란색은 bearing과 크기로 그린 상자, 주황색은 실제 윤곽선입니다. **Glyph ID** 모드에서는 검색란에 10진 인덱스를 입력합니다. Unicode 매핑이 없는 글리프도 표시됩니다.
* **언어 선택** · 각 화면의 **Choose language**와 Fallback → Languages의 **Choose languages**는 같은 목록에서 영어 이름, 태그, 지역 또는 문자 체계로 검색합니다. 첫 항목인 **System Default**를 고르면 단일 언어 입력은 비워지고 비교 목록에는 `default`가 들어갑니다. 여러 언어를 비교할 때는 왼쪽에서 선택하고 오른쪽에서 순서를 확인하거나 ×로 제거한 뒤 **Apply**로 반영합니다. ↑/↓로 이동하고 Enter로 선택합니다. Ctrl+Enter는 적용, Esc는 취소입니다. ICU 기반 목록은 설치된 폰트의 지원 범위와 무관합니다.
* **직접 입력** · 쉼표로 구분한 태그는 입력한 표기와 중복을 유지합니다. `default`는 언어 속성을 생략합니다. **Reset list**로 기본 목록을 복원합니다. **Ref**로 기준을 바꾸고 비교할 행을 누릅니다. 한쪽을 제거하면 남은 쪽과 다른 첫 행을 사용합니다.
* **분석 예제** · **Presets**에서 **CJK Regional**을 고르고 **Charset**을 켜 지역별 한자 출력을 비교합니다. 기본값인 **Text + languages**는 예제 텍스트와 `default`로 시작하는 추천 언어 목록을 함께 적용합니다. 직접 입력한 목록을 유지하려면 먼저 **Text only**를 선택합니다. 두 방식 모두 패밀리 별칭과 FontConfig 설정을 유지합니다.
* **언어 비교** · **Font match**에서 파일과 언어 처리 결과를, **Glyphs**에서 출력 순서와 UTF-8 바이트 범위를 확인합니다. **Candidate order**는 순위 변화를 표시하고 **All ranks**는 전체 목록을 엽니다. 미리보기에는 각 행의 최적 Face 하나만 사용합니다.
* **테스트 문자열 생성** · Unicode → Builder에서 `1F469 200D 1F4BB`를 추가합니다. 행을 선택해 이동·삭제하거나 전체 문자열을 반복할 수 있습니다. Characters의 **+ Builder**도 현재 문자열 끝에 추가합니다. 내보내기 행을 누르면 원문, U+ 목록, UTF-8/16/32 hex, C++17 Unicode/UTF-8 소스 리터럴, Python 또는 JSON 리터럴이 복사됩니다. **String Inspector → Normalization**은 원문과 NFC, NFD, NFKC, NFKD를 별도로 계산합니다.
* **셰이핑 예제** · Shaping → **Presets**에서 **Text only**를 선택하면 현재 탭과 A/B 설정을 유지합니다. **Ligature**는 기존 `office AV`를 불러옵니다. **Combining marks**에는 분해형과 조합형, **Emoji sequences**에는 VS15와 VS16이 한 문자열에 함께 들어 있습니다. 혼합 문자도 단일 HarfBuzz 버퍼로 분석합니다.
* **A/B 비교** · Presets → **Compare A / B**에서 Ligature 또는 Kerning을 선택하면 예제 문자열을 적용하고 해당 기능만 A에서 켜고 B에서 끕니다. 대상 기능의 기존 범위 지정은 전체 문자열 설정으로 대체합니다. CJK와 Cyrillic은 예제 문자열과 두 언어만 바꿉니다. 다른 조건은 각자 유지되므로 차이를 한 가지로 한정하려면 먼저 비교 탭의 **Copy A to B**로 조건을 맞춥니다. 두 언어 입력 옆의 ⌄로 이름을 검색해 하나씩 선택하거나 태그를 직접 입력합니다.
* **비교 조건** · B의 초기 기능은 `liga=0,kern=0`입니다. 두 조건은 문자열, 크기, Script와 레벨을 공유합니다. A의 Auto는 Fonts의 축 설정을 따르고 Pin은 고정 시점의 축 값을 별도로 복사합니다. Preview의 **Shape**는 A를 Auto로 되돌립니다. B의 언어와 방향을 비우면 각각 기본값과 자동 판단을 사용합니다. 해당 폰트가 지원하는 축은 `wght=500,wdth=95`처럼 입력합니다.

### 조작과 단위

| 조작 | 동작 |
|---|---|
| Ctrl+1…6, Ctrl+L, Ctrl+F | 메뉴 전환, 공통 문자열이 보일 때 편집, 현재 화면의 첫 추가 입력란 선택 |
| F5 | 시스템 Catalog와 설정 새로고침. 사용자 XML은 Reload & use로 다시 읽습니다. |
| Tab, Ctrl+A/C/X/V | 입력란 순회, 전체 선택과 클립보드 조작 |
| 휠, 스크롤바 클릭·드래그, ↑/↓, Page Up/Down, Home/End | 포인터 아래 목록을 행 단위로 이동합니다. 키보드는 입력 포커스를 해제한 상태에서 사용합니다. |
| 마우스 오른쪽 버튼, Copy visible results | 라벨 원문 복사, 현재 뷰포트의 분석 텍스트 복사. 긴 속성은 클릭하여 펼칠 수 있습니다. **Full report → Copy value**로 Pipeline 전체 또는 선택한 비교 쌍의 요청과 상세 데이터를 복사합니다. |
| Esc, Ctrl+Q | 포커스·상세 보기 해제, 종료 |
| 좌측 하단 − / % / + | 배율 숫자를 누르면 100%로 복원합니다. 창에 맞춰 80–160% 범위에서 UI 배율 조정. 권장 최소 크기는 1100×740입니다. |

* **Details**의 `du`는 폰트 설계 단위입니다. 글리프와 HarfBuzz 위치값은 26.6 고정소수점 값을 64로 나눈 px입니다. 비트맵 전용 Face는 가장 가까운 실제 strike에서 측정합니다. 미리보기 이미지는 주어진 영역에 맞춰 축소될 수 있습니다. FG/BG에는 여섯 자리 RGB 값을 입력합니다.
* **Coverage**의 **First FC hit**는 각 코드 포인트를 Fontconfig 문자 집합에 포함하는 첫 후보의 순위입니다. 현재 Trim과 Charset 조건의 FcFontSort 목록을 1부터 셉니다. Missing은 이 목록에 지원 후보가 없다는 뜻입니다. 실제 cmap이나 DALi가 선택한 Face와 다를 수 있습니다. ZWJ, VS, 결합 문자에 대한 시퀀스 지원은 이 결과로 확정할 수 없습니다. 각 후보의 실제 HB 출력과 Shaping 화면을 함께 확인하세요.
* **Raw**는 선택한 Face만 사용합니다. Fonts → Preview에서 확장형 글꼴은 배율에 맞춰 다시 그립니다. **Glyphs**의 확대 영역은 분석 크기의 원본 비트맵을 정수 배로 확대합니다. 픽셀 간격이 3px 이상이면 Grid를 표시할 수 있습니다. 잘못된 문자 지원을 감추지 않도록 glyph 0을 밑줄로 표시합니다. **DALi**는 별도 Label에 Family, 스타일, Language와 축을 요청합니다. 공개 API로 최종 파일이나 글리프별 선택을 확인할 수 없어 그 정보는 표시하지 않습니다.
* **Shaping**은 단일 HarfBuzz 버퍼를 분석합니다. `cluster`는 UTF-8 바이트 위치이고 표시한 범위는 다음 고유 클러스터까지입니다. 재정렬된 다대다 대응에서는 개별 문자에 대한 유일한 역매핑이 아닙니다. Script 구간은 ICU의 문자별 Script 속성 기준이며 Bidi 범위는 UTF-16 단위입니다.

## 구조와 제한

* `src/font`는 Fontconfig 패턴 참조와 독립 설정, FreeType Face와 HB 객체를 RAII로 관리합니다. 시스템 목록은 파일, 전체 FC index, variable 패턴 여부, variation 값으로 구분합니다. `src/unicode`는 ICU 기반 분석과 코드 생성을 담당합니다.
* `src/ui`의 페이지는 화면 크기와 상태로 보이는 행, 셀, 이미지, 입력란과 클릭 동작을 만듭니다. `src/main.cpp`에서 단일 작업 스레드가 폰트와 분석 캐시를 소유합니다. 새 분석이 이전 요청을 대체합니다. 연속 스크롤에서는 진행 중인 결과를 표시한 다음 마지막 위치를 처리합니다. DALi AbsoluteLayout, View, Label, InputField, InputEditor를 재사용하며 Raw 비트맵은 PixelData와 Texture로 전달합니다.
* 활성 Face, 최근 문자 검색 및 문자열 분석, 최대 12개 비교 요청을 유지합니다. 설정을 다시 로드하면 비교 캐시를 비웁니다. 설치·제거·교체 후 F5로 목록을 갱신합니다. 타일 캐시는 글리프 4MiB, 이모지 2MiB, Family 샘플 1MiB를 한도로 사용합니다.
* Raw는 명시적 줄바꿈을 기준으로 문자열을 나눈 후 줄별 ICU Bidi 순서와 단순 Script 구간을 사용합니다. 자동 줄바꿈과 전체 문단 조판은 지원하지 않습니다. OpenType 표는 존재 여부와 바이트 크기를 보여 줍니다. 비트맵에는 윤곽선을 합성하지 않습니다.
* **Glyphs**는 원래 글리프의 메트릭과 실제 비트맵의 위치 및 크기를 구분합니다. CBDT와 COLRv0는 FreeType의 컬러 출력을 사용합니다. **COLRv1**은 선택한 Face, 가변 축과 크기에서 CPAL 0과 전경색을 적용한 결과입니다. 확대 가이드는 알파가 남은 픽셀의 경계와 원래 advance를 사용합니다.
* COLRv1은 단색, 선형·방사형 그라디언트(PAD), 레이어, 이동·배율·행렬 변환과 일부 합성을 지원합니다. Sweep이나 지원하지 않는 합성이 포함되면 글리프 전체를 **Unsupported COLRv1 paint**로 표시합니다. 한 글리프에 SVG와 COLRv1이 함께 있으면 Paint를 사용합니다. SVG 단독 글리프의 **Missing SVG hooks**는 별도 상태입니다.
* Ubuntu X11에서는 앱이 클립보드 소유권을 갖습니다. 클립보드 관리자가 없으면 종료 후 복사한 내용이 사라집니다. 로컬 DALi Adaptor의 정보 로그에 복사하거나 붙여 넣은 내용이 포함될 수 있습니다. 로그를 공유하기 전에 확인하세요.
* Emoji 카탈로그는 오프라인 정적 데이터입니다. 문자 이름, 속성, 자소 경계와 정규화는 설치된 ICU 기준이므로 최신 이모지가 미할당으로 보일 수 있습니다. 잘못된 UTF-8은 엔진에서 오류로 반환합니다. U+0000이 포함된 문자열은 Builder에서 편집하고 escape 형식으로 복사하세요. 일반 클립보드의 내장 NUL은 지원하지 않습니다.
* 설정 파일은 읽기 전용으로 앞 4 MiB까지 표시합니다. 사용자 XML은 별도 FcConfig로 읽습니다. 상대 파일 경로는 앱의 작업 디렉터리 기준이며 폰트 디렉터리와 include는 XML을 따릅니다. include 경고가 뜨면 **Rule files**와 Fontconfig 진단을 확인하세요. 최상위 파일의 보조 검사로 모든 하위 규칙의 로드를 보장할 수는 없습니다. 활성 설정은 Fallback, Environment와 Rule files에 적용됩니다. Fonts 목록과 DALi Label은 시스템 환경을 유지하며 Shaping Auto는 선택한 Face를 사용합니다.


## Emoji 카탈로그 갱신

[Unicode의 정식 릴리스](https://www.unicode.org/releases/)와 [UTS #51](https://www.unicode.org/reports/tr51/)을 확인합니다. [Emoji 디렉터리](https://www.unicode.org/Public/18.0.0/emoji/)의 `emoji-test.txt`, `emoji-sequences.txt`, `emoji-zwj-sequences.txt`와 [UCD의 변형 목록](https://www.unicode.org/Public/18.0.0/ucd/emoji/emoji-variation-sequences.txt)을 같은 외부 디렉터리에 저장합니다. 네 파일의 버전은 일치해야 합니다.

```bash
python3 tools/generate-emoji.py /path/to/unicode-emoji-files
```

생성기는 `emoji-test.txt` 순서와 E 버전을 보존하고 RGI 집합을 교차 확인합니다. 입력 SHA-256은 `src/unicode/emoji-data.inc` 상단에 기록됩니다. 버전을 올릴 때는 공식 집계와 출력 개수를 비교하고 테스트 기대값, 문서와 [라이선스 고지](../THIRD_PARTY_NOTICES.md)를 함께 갱신하세요. 일반 빌드와 실행에는 원본 파일, 생성 도구나 네트워크가 필요 없습니다.
