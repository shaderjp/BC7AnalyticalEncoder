# BC7AnalyticalEncoder

4×4画素をどのBC7モードに割り当てるか。候補を試すDirectXTexのGPUシェーダーと、誤差を先に見積もるbc7fの考え方を同じDirect3D 12環境で比較するWindows用サンプルです。

![GPUで復号した写真と選択ブロックの内訳](Docs/Captures/view-0.png)

| プロジェクト | 目的 |
|---|---|
| BC7AnalyticalEncoder | 比較ビューアー、ベンチマーク、参照実装との検証 |
| [BC7EncodeCLI](CLI/Encode.cpp) | ウィンドウを作らず、画像をGPUでBC7 DDSに変換 |

## ビルド

Visual Studio 2026の「C++によるデスクトップ開発」、v145、Windows SDK 10.0.26100.0（FXCを含む）、CMakeとNinja、PowerShell 7を用意します。GPUはDirect3D 12 FL12_0、Shader Model 6.6、BC7とD3D11に対応するものを使います。DebugはWindowsのグラフィックスツールが必要です。

Developer PowerShellで実行します。通常のソリューションビルドでDirectXTexの静的ライブラリと全シェーダーを作成し、Agility SDKを配置します。初回は少し時間がかかります。

```powershell
git clone https://github.com/shaderjp/BC7AnalyticalEncoder.git
Set-Location BC7AnalyticalEncoder
git submodule update --init --depth 1
msbuild BC7AnalyticalEncoder.sln -t:Restore -p:RestorePackagesConfig=true
msbuild BC7AnalyticalEncoder.sln -m -p:Platform=x64 -p:Configuration=Release
msbuild BC7AnalyticalEncoder.sln -m -p:Platform=x64 -p:Configuration=Debug
```

NuGetでMicrosoft.Direct3D.D3D12 1.620.1、Microsoft.Direct3D.DXC 1.9.2609.5を復元します。両プロジェクトが同じ[ビルド設定](Tools/Lab.props)と[シェーダーのコンパイル手順](Tools/Compile.ps1)を参照します。実行ファイルを移す場合は同じ出力ディレクトリの .cso と D3D12 フォルダも必要です。

## GPUでDDSを書き出す

```powershell
$cli = ".\CLI\bin\Release\BC7EncodeCLI.exe"
& $cli Assets\wood.png -o wood.dds --encoder bc7f --verify
& $cli --input Assets\normal.png --encoder partial --output normal.dds
& $cli Assets\orm.png -e all -o Results\local\orm --overwrite --verify
& $cli --help
```

入力はWICで読み込めるPNG、JPEG、BMP、TIFFなど。先頭フレームをRGBA8に展開し、元の寸法のまま **DXGI_FORMAT_BC7_UNORM・1 mip** のDDSを出力します。sRGB転送関数の変換、法線の再正規化、ミップ生成は行いません。入力の色空間は利用側で管理してください。

| `--encoder` | 実行内容 |
|---|---|
| `bc7f`（既定） | D3D12。予測順位の先頭を符号化する専用シェーダー |
| `partial` | D3D12。候補があれば上位2構成を符号化し、実際のRGBA二乗誤差で選択 |
| `baseline` | D3D12。部分解析と共用の汎用シェーダーで完全解析を実行する最適化前の比較用 |
| `quick` / `default` / `full` | DirectXTex由来のD3D12版。順に4・5・6、さらに1・3・7、さらに0・2を有効化 |
| `d3d11-quick` / `d3d11-default` / `d3d11` | 公式DirectXTexのD3D11 API。順にQuick、標準、3 Subsets |
| `all` | 上記9通りを個別のDDSに保存 |

`-i` / `--input` と先頭の入力ファイルは同じ指定です。出力省略時は入力と同じ場所に `名前.方式.dds` を保存します。`all` の出力先にはディレクトリを指定します。既存ファイルの置換には `--overwrite` が必要です。`--verify` は保存前に一時DDSを再読込して寸法・形式・ブロック列を照合します。D3D12ではさらにGPU復号とCPU復号を比較します。終了コードは成功0、引数・出力先エラー2、その他の処理失敗1です。CLIの単発表示は参考値です。

## 比較ビューアー

```powershell
$lab = ".\bin\Release\BC7AnalyticalEncoder.exe"
& $lab
& $lab --input Assets\normal.png --compare
& $lab --suite alpha --size 1024 --compare
& $lab --capture-docs --output Results\local\captures
```

| 操作 | 内容 |
|---|---|
| 0 / 1 / 2 / 3 | 左右比較 / 元画像 / DirectXTex / bc7f |
| 4 / 5 / 6 | 絶対差 / モード / サブセット。右側の方式を使用 |
| A / B | 左のDirectXTex設定 / 右の解析方式を変更 |
| 左ドラッグ / クリック | 比較境界の移動 / 4×4ブロックの選択 |
| ホイール / 右ドラッグ / R | 拡大縮小 / 移動 / 表示位置を戻す |
| ＋・－ / Esc | 差分倍率 / 終了 |

GPUで圧縮し、BC7テクスチャをCompute ShaderのLoadで復号します。読み戻した画像と数値の表示にはWin32 GDIを使います。差分画像は各RGB成分の絶対誤差とAlpha絶対誤差の大きい方を倍率付きで表示します。インスペクターは2のとき左、その他は右のブロックを解析します。端点はRotation適用前、Indexは格納順です。DirectXTexには予測値がないため n/a になります。

## 再測定と検証

```powershell
$lab = ".\bin\Release\BC7AnalyticalEncoder.exe"
& $lab --benchmark --suite all --iterations 100
& $lab --benchmark --transfer --size 1024 --iterations 100
& $lab --benchmark --encoder bc7f --size 4096 --export --output Results\local\single
& $lab --verify
.\Tools\Report.ps1 -Data Results\local
.\Tools\ValidateProjects.ps1
foreach ($config in "Debug","Release") {
    & ".\bin\$config\BC7AnalyticalEncoder.exe" --verify
    .\Tools\TestCLI.ps1 $config
    .\Tools\TestWindow.ps1 $config
}
```

既定の出力先は Results/local です。同じディレクトリの同種の表は再実行で更新されます。`--suite all` は [photo / wood / normal / orm / alpha / synth](Assets/README.md) の6種類、512・1024・2048・4096の正方形を測ります。`--size` で解像度を固定できます。任意の画像は `--input` で指定し、サイズ指定を省くと原寸です。内部で幅を64画素、高さを4画素単位に端画素の複製で揃え、画質評価とDDS出力は有効領域だけにします。

GPU時間は圧縮パスと同期を含むTimestamp Queryの差、転送込みはCPU入力から圧縮データのCPU取得までの経過時間です。`--encoder cpu` は参照用の公式bc7f、`--encoder d3d11` は公式DirectXTex全モードです。結果と解釈は [検証記録](Docs/Verification.md)、[GPUの表](Results/RTX4070/gpu.csv)、[転送込みの表](Results/RTX4070/transfer.csv) を参照してください。

## 移植範囲とライセンス

- [Encoder.hlsl](Shaders/BC7F/Encoder.hlsl) は [Basis Universal](https://github.com/BinomialLLC/basis_universal/blob/c9891ef68870d5e9e46b4ba73a9d7be960e2a019/transcoder/basisu_transcoder.cpp) のbc7fを参考にした全8モード対応の独自HLSL移植です。Binomialの公式GPU実装ではありません。共分散、量子化誤差、分割テンプレート照合、相関によるチャンネル分離を移植し、主軸推定、3分割の初期分類、候補の順位付け、最小二乗フィット、P-bit処理と部分解析の候補数をGPU向けに変更しています。CPU版とのビット一致は保証しません。[Apache-2.0](Docs/BasisUniversal-LICENSE.txt)・[NOTICE](Docs/BasisUniversal-NOTICE.txt)。
- [BC7Encode.hlsl](Shaders/DirectXTex/BC7Encode.hlsl) と [Tables.hlsli](Shaders/BC7F/Tables.hlsli) は [DirectXTex](https://github.com/microsoft/DirectXTex/tree/ff64b719055b2a7fba3940f20e8e2ea330c05fc4) 由来です。DXC向けのループ変数宣言と符号なしシフトを修正し、D3D12のディスパッチと同期をホスト側に実装しました。[Microsoft MIT](Docs/DirectXTex-LICENSE.txt)。
- その他の独自コードは [MIT](LICENSE)。[入力素材の出典とハッシュ](Assets/README.md)。
