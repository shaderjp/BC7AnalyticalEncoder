# 入力素材

| ファイル | 出典 | SHA-256 |
|---|---|---|
| mountain.jpg | Greg Zaal, [Kloofendal 48d Partly Cloudy](https://polyhaven.com/a/kloofendal_48d_partly_cloudy) の [Tonemapped JPG](https://dl.polyhaven.org/file/ph-assets/HDRIs/extra/Tonemapped%20JPG/kloofendal_48d_partly_cloudy.jpg)・[CC0](https://polyhaven.com/license) | E61C9123F1393C1C1501AB3ACFA4906A7EADC6E632337D7D2740323FDE5CEA1D |
| wood.png | Workshop/Textures/wood_Albedo.png | 3066E9EDB3176FB69A970DAE0F7789F561295BC891C826EF0E6EB4405F2C7FD2 |
| normal.png | Workshop/Textures/wood_Normal.png | 09DEA3FD218188C80CC32345567194479EFA928F014D69744365F0B3D51AF098 |
| orm.png | ShaderBall/Textures/ORM.png | 3DE53B6AD24147C5B5AA29FB66E83C74EBD4ECEDA2D2C2EB058AB0C64DBAD745 |

3枚のPNGは [ShaderjpGraphicsSamples の自作素材](https://github.com/shaderjp/ShaderjpGraphicsSamples/tree/f4d688e3e3a3b4681e769f34ac6a3332070703e6/Assets/Models) から無加工で収録。Copyright (c) 2026 masafumi、[MIT](../LICENSE)。

alpha は半透明の境界と独立に変化するRGB、synth は単色・グラデーション・二色境界・疑似乱数の4帯、stress はRGB/RGBA乱数を実行時生成します。固定シードは 0xa532ed です。サイズ指定時は写真・材質を中央の正方形に切り出してWICのFantフィルターでリサイズします。大きなサイズは処理量を変える目的で、原画像にない細部は増えません。
