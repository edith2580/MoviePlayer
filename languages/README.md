# Language files / 언어 파일

MoviePlayer shows its text in the language chosen in **Settings > General > Language**.
Each language is one JSON file. Korean (`ko.json`) and English (`en.json`) are built in;
the copies here are examples and can be edited.

MoviePlayer는 **설정 > 일반 > 언어**에서 고른 언어로 표시됩니다. 언어 하나가 JSON 파일
하나입니다. 한국어와 영어는 앱에 내장되어 있고, 이 폴더의 파일은 예시이자 수정용입니다.

## Adding a language / 언어 추가하기

1. Copy `en.json` and name the copy after the language code: `ja.json`, `zh-TW.json`, `pt-BR.json`...
2. Change `meta.name` to the name shown in the list, such as `"日本語 (Japanese)"`.
3. Translate the values in `strings`. Keep the keys as they are.
4. Put the file in the language folder shown in the settings window and restart the app.

1. `en.json`을 복사해 언어 코드로 이름을 바꿉니다 (`ja.json`, `zh-TW.json`, `pt-BR.json` 등).
2. `meta.name`을 목록에 보일 이름으로 바꿉니다.
3. `strings`의 값만 번역합니다. 키는 그대로 둡니다.
4. 설정 창에 표시된 언어 폴더에 넣고 앱을 다시 시작합니다.

```json
{
  "meta": { "name": "日本語 (Japanese)", "author": "Your name" },
  "strings": {
    "menu.openFile": "ファイルを開く...",
    "osd.speed": "速度 %1倍"
  }
}
```

## Rules / 규칙

- **%1, %2...** mark where numbers and names go. Use the same ones as the Korean text, in any
  order; a translation that drops or adds one is ignored and the English text shows instead.
- Keys left out show in English, so a file can be translated a little at a time.
- Text is plain text: anything that looks like HTML is refused.
- A file in the language folder overrides the built-in text key by key, so `ko.json` there can
  change a few Korean phrases.
- With log files on (Settings > General > Logs), problems in language files are written to the log.

- **%1, %2...**는 숫자나 이름이 들어갈 자리입니다. 한국어 문구와 같은 것을 써야 하며 순서는
  바꿔도 됩니다. 빠지거나 더해지면 그 문구는 무시되고 영어로 표시됩니다.
- 빠진 키는 영어로 표시되므로 조금씩 번역해도 됩니다.
- 문구는 일반 텍스트로만 표시되며, HTML처럼 보이는 문구는 거부됩니다.
- 언어 폴더의 파일은 내장 문구를 키 단위로 덮어씁니다. 그래서 `ko.json`으로 한국어 문구
  몇 개만 바꿀 수도 있습니다.
- 로그 파일을 켜 두면(설정 > 일반 > 로그) 언어 파일의 문제가 로그에 기록됩니다.

## Where language files are read / 언어 파일을 읽는 곳

Later places win / 아래쪽이 우선합니다:

| | |
|---|---|
| Built in / 내장 | `ko`, `en` |
| Windows | `languages` beside `MoviePlayer.exe` |
| macOS | `MoviePlayer.app/Contents/Resources/languages` |
| Linux | `/usr/share/movieplayer/languages`; for an AppImage, also `languages` beside the `.AppImage` file |
| Every system / 공통 | the folder shown in the settings window: `%APPDATA%\MoviePlayer\languages` on Windows, `~/Library/Application Support/MoviePlayer/languages` on macOS, `~/.local/share/MoviePlayer/languages` on Linux |
