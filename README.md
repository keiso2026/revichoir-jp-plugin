# ReviChoir

フォルマント・グレイン合成による合唱／歌唱音源（VSTi）です。
フィルターで母音を作るのではなく、フォルマントそのものを短い粒
（グレイン）としてピッチ周期ごとに発生させる古典方式3種
（FOF／VOSIM／PAF）をエンジン切替で搭載しています。録音素材は
使っていません。

- エンジン3種：FOF（減衰正弦波グレイン）／VOSIM（sin²パルス列）／
  PAF（波形整形＋位相整列キャリア）。同じ母音表・同じ操作系で
  聴き比べできます
- 日本語の音節セレクト操作：ノート48未満で子音・母音を選び
  （ラッチ式）、48以上で音程を弾きます。姉妹機のビープ音声
  音源と操作系が共通なので、その例MIDIやスコア変換MIDIが
  そのまま使えます
- 和音対応：無音からの最初の音だけが子音を担当し、追加音は
  母音から参加します（合唱）。音程16音×アンサンブル最大4声
- 子音15種＋ん／っ／息＋拗音修飾、異音（shi／chi／tsu／fu／ji）は自動
- 楽器プラグインのためONチェックボックス／バイパス／Mixはありません
- 14 factory presets, user preset save/delete
  ("User: <name>"), A/B comparison with A->B copy (persisted in the
  DAW project)

Formats: VST3 / AU / Standalone (JUCE 8.0.10).
Minimum macOS: Intel 10.13 or later / Apple Silicon 11 or later
(deployment target 10.13, verified with vtool after a Mac build).

Status: v1.0.0 source implemented and verified on Linux
(DSP tests, UI capture, listening WAVs). Mac build not yet run;
it waits for ご主人様's separate instruction. See SPEC.md and
PROGRESS.md.

## 手順

### 1. Actions でビルドを実行する

- ファイルをアップロード（main ブランチへの push）すると自動でビルドが始まります
- 手動実行は、リポジトリの **Actions** タブ →「Build macOS plugin」→「Run workflow」

### 2. 成果物をダウンロードする

1. Actions タブで完了した実行（run）を開きます
2. ページ下部の **Artifacts** から `ReviChoir-macOS` をダウンロードします（要GitHubログイン）
3. zip を展開すると、中に次の2つが入っています
   - `ReviChoir.vst3`
   - `ReviChoir.component`

### 3. Mac にインストールする

| ファイル | コピー先 |
|---|---|
| `ReviChoir.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| `ReviChoir.component` | `~/Library/Audio/Plug-Ins/Components/` |

すでに古い版が入っている場合は、先に古い版を削除してからコピーしてください。

### 4. 隔離属性を外す（未署名ビルドのため必要）

そのままコピー＆ペーストで使えます。

```sh
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"ReviChoir.vst3"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"ReviChoir.component"
```


#### 毎回コマンドを入力しなくて済む方法（Automator のフォルダアクション）

一度設定しておくと、プラグインをコピー先フォルダへ入れた時点で隔離属性が自動で外れるので、上のコマンドを毎回入力しなくて済みます。

1. Automator を起動し、新規書類で「フォルダアクション」を選びます
2. 画面上部で、対象フォルダに `~/Library/Audio/Plug-Ins/VST3` を指定します
3. 左側のライブラリから「シェルスクリプトを実行」を右側へドラッグします
4. シェルは `/bin/bash`、**入力の引き渡し方法は「引数として」に変更**します（「stdinへ」のままだとファイル名が渡らず、動きません）
5. スクリプト欄に次を貼り付けます

```sh
for f in "$@"
do
    case "$f" in
        *.vst3|*.component)
            xattr -dr com.apple.quarantine "$f"
            ;;
    esac
done
```

6. 名前を付けて保存します（例：`VST3検疫解除`）
7. AU（`.component`）も使う場合は、対象フォルダを `~/Library/Audio/Plug-Ins/Components` にした同じフォルダアクションをもう1つ作ります

注意：このフォルダへ入れた `.vst3` / `.component` は、出所を問わず自動で隔離属性が外れます。自分でビルドしたものや、信頼できる入手先のものだけを入れてください。DAW で認識されないときは、上のコマンドを手動で実行してください。

### 5. DAW で確認する

1. Studio One などの DAW を起動します（起動時にスキャンされます）。すでに起動していた場合はプラグインの再スキャンを実行してください
2. 楽器（インストゥルメント）一覧に **ReviChoir**（keiso 製）が表示されれば成功です
3. 確認ポイント：
   - ノート48以上で音が鳴り、48未満のセレクタで子音・母音が
     切り替わること（GUIの音節表示も追従すること）
   - エンジン3種（FOF／VOSIM／PAF）の聴き比べ
   - 和音で子音が最初の音だけに付くこと
   - プリセット切替、A/B比較、ユーザープリセットの保存／削除
   - Outputの音量感（プリセット切替でOutputが変わらないこと）

## Changelog

### v1.0.2

- Stronger ka-row consonants: the velar burst is louder and
  broader (mid + high band), runs longer, and is followed by
  stronger aspiration, so ka/ko read clearly. The
  vowel-dependent locus from v1.0.1 is unchanged.
- Preset-modified indicator: after loading a preset, changing
  a parameter appends " *" to the preset name; returning the
  value or re-selecting the preset clears it. Output changes
  do not mark the preset as modified.

### v1.0.1

- Consonant formant locus now depends on the following vowel.
  Before back vowels (a/u/o) the plain-consonant F2 locus is
  capped near the vowel's own F2, so "ko" no longer sweeps down
  from a palatal-height locus and is not heard as "kyo".
  Palatal articulations keep their high locus.

### v1.0.0

- First release. Three formant-grain engines (FOF / VOSIM / PAF),
  Japanese syllable selector operation shared with the companion
  beeper voice instrument, polyphonic choir (16 notes x up to
  4 ensemble voices), 14 factory presets.

## Licence

AGPLv3. See LICENSE.
