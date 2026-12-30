# ReviChoir JP

日本語版です。英語版 ReviChoir EN と区別するため、v1.0.4で
ReviChoir から改名しました。プラグインコード・バンドルID・
パラメーターは不変なので、既存DAWプロジェクトはそのまま
読み込めます。旧名で保存したユーザープリセットも読み込めます
（保存し直すと新フォルダへ移ります）。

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

Status: v1.0.5 source (r-row and small-tsu articulation)
implemented and verified on Linux (DSP tests, UI capture).
Mac build waits for ご主人様's separate instruction.
See SPEC.md and PROGRESS.md.

## MIDI CC

CC1 = vibrato depth (added), CC11 = expression (volume),
CC74 = Formant. From v1.0.3 the following also write their
parameter directly (the GUI knob follows, and the preset
name gains " *" like any other edit). The full CC range maps
linearly onto the full parameter range.

| CC | Parameter | Range |
|---|---|---|
| 20 | Bandwidth | 50-200 % |
| 21 | Grain | 0-100 |
| 22 | Brightness | 0-100 |
| 23 | Breath | 0-100 % |
| 24 | Consonant Level | -24..+12 dB |
| 25 | Consonant Time | 50-200 % |
| 26 | Glide | 0-300 ms |
| 27 | Detune | 0-30 cents |
| 28 | Width | 0-100 |
| 29 | Vibrato Rate | 3-8 Hz |
| 30 | Vel Sens | 0-100 |
| 74 | Formant | -50..+50 % |

Engine and Voices are fixed when a note starts, so they have
no CC assignment (use a preset / program change instead).

## 手順

### 1. Actions でビルドを実行する

- ファイルをアップロード（main ブランチへの push）すると自動でビルドが始まります
- 手動実行は、リポジトリの **Actions** タブ →「Build macOS plugin」→「Run workflow」

### 2. 成果物をダウンロードする

1. Actions タブで完了した実行（run）を開きます
2. ページ下部の **Artifacts** から `ReviChoirJP-macOS` をダウンロードします（要GitHubログイン）
3. zip を展開すると、中に次の2つが入っています
   - `ReviChoir JP.vst3`
   - `ReviChoir JP.component`

### 3. Mac にインストールする

| ファイル | コピー先 |
|---|---|
| `ReviChoir JP.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| `ReviChoir JP.component` | `~/Library/Audio/Plug-Ins/Components/` |

すでに古い版が入っている場合は、先に古い版を削除してからコピーしてください。
改名前の `ReviChoir.vst3` / `ReviChoir.component` や、
v1.0.4の空白なしファイル名 `ReviChoirJP.vst3` /
`ReviChoirJP.component` が残っていると同じプラグインが
複数見えるため、必ず削除してください。

### 4. 隔離属性を外す（未署名ビルドのため必要）

そのままコピー＆ペーストで使えます。

```sh
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"ReviChoir JP.vst3"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"ReviChoir JP.component"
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
2. 楽器（インストゥルメント）一覧に **ReviChoir JP**（keiso 製）が表示されれば成功です
3. 確認ポイント：
   - ノート48以上で音が鳴り、48未満のセレクタで子音・母音が
     切り替わること（GUIの音節表示も追従すること）
   - エンジン3種（FOF／VOSIM／PAF）の聴き比べ
   - 和音で子音が最初の音だけに付くこと
   - プリセット切替、A/B比較、ユーザープリセットの保存／削除
   - Outputの音量感（プリセット切替でOutputが変わらないこと）

## Changelog

### v1.0.5

- R-row (tap) articulation: shorter segment with a longer,
  deeper flat contact, an F3 dip at contact that springs back
  into the vowel, and a stronger release tick before every
  vowel (previously only before u/e/o), so ra/ri/rya keep
  their edge word-initially.
- Small tsu (geminate): the silence is a little longer, scales
  with Consonant Time, cuts faster to true silence, and the
  following consonant's burst/frication and aspiration are
  tenser, as in a real geminate release.
- Bundle file names now match the display name exactly,
  space included: "ReviChoir JP.vst3" /
  "ReviChoir JP.component" / "ReviChoir JP.app" (the same
  naming rule as the other plugins). v1.0.4 briefly used
  the spaceless ReviChoirJP names; delete those files (and
  the pre-rename ReviChoir ones) when installing, or the
  same plugin appears more than once. The build artifact
  zip stays ReviChoirJP-macOS.
- No parameter, preset or saved-state changes.

### v1.0.4

- Renamed from ReviChoir to ReviChoir JP, to sit beside the
  English edition (ReviChoir EN). Display name and GUI title
  are now "ReviChoir JP"; the bundle files are
  ReviChoirJP.vst3 / ReviChoirJP.component and the build
  artifact is ReviChoirJP-macOS. Delete the old
  ReviChoir.vst3 / ReviChoir.component when installing, or
  the same plugin appears twice.
- Plugin code (RVCH), manufacturer code, bundle ID
  (com.keiso.revichoir), parameter IDs/order, saved state
  format and preset contents are unchanged, so existing DAW
  projects load as before. User presets saved under the old
  folder (keiso/ReviChoir/User Presets) are still listed and
  loaded; saving writes to keiso/ReviChoir JP/User Presets
  and removes the same-named old file.
- No DSP, parameter or preset changes.

### v1.0.3

- MIDI CC assignments added: CC20-30 write Bandwidth, Grain,
  Brightness, Breath, Consonant Level, Consonant Time, Glide,
  Detune, Width, Vibrato Rate and Vel Sens (see the table
  above). CC1/CC11/CC74 are unchanged.
- CPU optimisation with no intended sound change: active-grain
  list instead of scanning the whole grain pool every sample,
  cached smoothing coefficients, shared per-sample engine
  constants, float cos() in the PAF carrier, and cached
  parameter pointers. Measured on Linux at 16 notes x 4
  voices, 48 kHz: FOF about 10.7% -> 6.3% of realtime,
  VOSIM about 14.8% -> 6.3%, PAF about 13.3% -> 9.3%.
  Rendered output differs from v1.0.2 only at the 16-bit
  quantisation level (difference RMS about -105 dB or lower
  relative to the signal).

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
