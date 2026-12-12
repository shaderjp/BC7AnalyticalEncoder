# 検証記録　2026年12月12日

## 実行環境

- Windows 11 26H2 26300.10075、Core i9-13900F、GeForce RTX 4070、NVIDIA 621.47（32.0.16.2147）
- Visual Studio 2026 Community 18.12.12412.261、MSBuild 18.12.3、v145 14.52.37025、MSVC 19.52.37029、Windows SDK 10.0.26100.0
- Agility SDK 1.620.1（export 620）、DXC 1.9.2609.5（01b62ad47）、cs_6_6、HLSL 2021、-O3。シェーダーはDebugでも同じ最適化設定
- CMake 3.28.1、Ninja 1.13.2。公式DirectXTexのD3D11経路は同ライブラリ付属のCompileShaders.cmdとWindows SDKのFXCでビルド
- Basis Universal `c9891ef68870d5e9e46b4ba73a9d7be960e2a019`、DirectXTex `ff64b719055b2a7fba3940f20e8e2ea330c05fc4`

## 速度と画質

[入力一覧](../Assets/README.md) の6種類 × 4解像度 × 6設定。x64 Releaseでウォームアップ10回、測定100回、各巡回で方式の順序を反転。ゲームとGPUを取り合っていた予備試行を除外し、アプリ終了後にGPU負荷の低下を確認して全組を再測定しました。

| 1024² 写真 | GPU中央値 ms | P95 ms | RGB PSNR dB | SSIM | 最大絶対誤差 |
|---|---:|---:|---:|---:|---:|
| 解析・専用 | 0.1472 | 0.1798 | 45.566 | 0.99746 | 28 |
| 解析・汎用 | 0.1750 | 0.2122 | 45.566 | 0.99746 | 28 |
| 部分解析 | 0.3997 | 0.5094 | 45.675 | 0.99740 | 27 |
| Quick | 0.5393 | 0.6977 | 44.028 | 0.99707 | 33 |
| Default | 10.2310 | 12.6906 | 46.182 | 0.99777 | 24 |
| 3 Subsets | 16.0746 | 20.6203 | 46.219 | 0.99777 | 19 |

- [GPU集計](../Results/RTX4070/gpu.csv)・[JSON](../Results/RTX4070/gpu.json)・[14,400件の生データ](../Results/RTX4070/gpu-raw.csv)。D3D12 Compute Queueのタイムスタンプ周波数で換算。入力と出力は常駐、候補評価・中間遷移・パック・最終UAVバリアを含み、転送・復号・画質評価・描画・ファイル操作は除外。毎回フェンス完了を待機し、同時に複数枚を処理しない。
- [転送込み集計](../Results/RTX4070/transfer.csv)・[JSON](../Results/RTX4070/transfer.json)・[300件の生データ](../Results/RTX4070/transfer-raw.csv)。1024²写真の中央値は解析 1.0503 ms、D3D12 Full 16.1104 ms、公式D3D11 3 Subsets 105.2117 ms。CPU入力からCPUで圧縮結果が利用可能になるまで。D3D12はバッファー・PSOを再利用、D3D11はデバイスを再利用して毎回Compressを呼ぶため、API内部の準備コストも含む。公式の64ブロック単位とD3D12の最大65,532ブロック単位ではDispatch回数も違う。
- GPU時間と転送込みは別試行。速度比は同じ表のFull中央値÷対象中央値。RGBとAlphaは0～255の符号値でPSNRを別計算し、誤差ゼロをCSVではinf、JSONではnullとする。SSIMは符号値の加重和（0.2126、0.7152、0.0722）に対し、重複なしの8×8窓、母分散、C1=6.5025、C2=58.5225で画素数加重。最大誤差はRGBA全成分。法線はRGBを−1～1に戻し正規化後の平均角度（度）。他の画像の角度欄は未評価の0。m0～m7はブロック数。
- 写真の4096²では解析1.1424 ms、Full 242.1672 ms。色変化が小さい材質で低分散のモード6に寄る影響が大きい。1024²のORMでは50.76対60.89 dB、法線の平均誤差は0.425対0.222度。汎用シェーダーの分岐をコンパイル時に除去する最適化は全素材で速くなるわけではない。GPUの実レジスタ本数やキャッシュミス率は計測していない。

![速度と品質](../Results/RTX4070/quality.png)
![解像度別](../Results/RTX4070/resolution.png)
![モード別](../Results/RTX4070/modes.png)

## 正しさ

[Release検査](../Results/RTX4070/verify.txt)・[Debug検査](../Results/RTX4070/debug-verify.txt)。各128²の7入力で、モード一致数、16バイト全体が一致したブロック数（bytes列）、双方のPSNRを記録。DirectXTexのQuick、標準、3 Subsetsは全21組で公式D3D11とビット一致。HLSL解析版と公式C++は写真で979/1024ブロックのモードが一致、ビット一致は202個。RGB/RGBAの乱数ではモード一致が441個。しきい値や主軸、候補数、端点・P-bitの決定が異なるため、浮動小数の丸めだけでは説明できない。

強制モード試験ではモード0の16分割、1・2・3・7の各64分割、4・5の各Rotationと4のIndex Selection、P-bitとアンカーを含むブロックを生成した。GPU復号、DirectXTex CPU復号、独立したインスペクターの画素が一致した。1×1、3×7、65×9、1025×1023も検査。D3D12のDebug Layerエラーは0件。D3D11参照APIのDebug Layerは対象外。

[ビューアー画像](Captures/view-0.png) と [元画像](Captures/original.png)、[解析](Captures/bc7f.png)、[Full](Captures/full.png) は、同じ1024²入力を使用。ビューアーの操作と再測定は [README](../README.md) を参照。

## ソリューションとCLI

Debug / Release 両方の x64 ビルド、Tools/ValidateProjects.ps1、Tools/TestWindow.ps1、Tools/TestCLI.ps1 を実行。初期クライアント 1920×1080、リサイズ、表示切り替え、最小化・復帰、終了を確認した。67×39 の自動生成RGBA画像では CLI の9設定がそれぞれ 2,868 バイト（DDSヘッダー148、17×10ブロック）のファイルを生成。保存後のDDSとGPU出力が一致し、D3D12の6設定はベンチマーク側のDDSとも一致した。既存出力の保護、未知の設定の拒否も確認した。
