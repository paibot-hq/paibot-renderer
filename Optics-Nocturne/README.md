# NOCTURNE

paibot-renderer の macOS / Metal 用ワンカット。黒い鏡筒・ガラス・11枚羽根の絞りを10秒で見せるオリジナルのレンズ習作です。寸法は演出用の近似です。

## 再レンダリング

レンダラーのルートで実行します。既存のファイル名は書き出し先に使えません。

```sh
bash export.sh nocturne-preview.mp4 --nocturne
bash export.sh nocturne-landscape.mp4 --nocturne --smooth --4k
bash export.sh nocturne-portrait.mp4 --nocturne --smooth --4k --portrait
```

- Mac、Metal、Xcode Command Line Tools、FFmpegを使います。書き出しは60fps、600フレーム、無音です。納品用MP4には別途編集したレンズの操作音を重ねています。
- 標準は1画素4サンプル。 `--smooth` は横48、縦36サンプルで、画素内の位置・ピントのぼけ・シャッターが開く時間を分けて計算します。
- 縦版はカメラの画角を別に計算します。 `optics.metal` の `scene` にカメラ移動、`design` にガラスの曲率と屈折率、`optics` に光学系の反射と屈折を記述しています。`optics.hpp` ではCoreTextで文字を作り、GPUに渡します。
- 約5.3秒で絞りを開き始め、7.3秒で最大になり、8.6秒で閉じ終わります。羽根の動きと絞りリングの回転をこのタイミングで確認できます。
