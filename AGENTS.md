# BC7AnalyticalEncoder

- このリポジトリは単発サンプル。VS2026 ソリューションにビューアー兼ベンチマークと GPU 圧縮 CLI の2プロジェクトを置く。圧縮処理、シェーダー、SDK バージョンを両方で共有する。
- x64 Debug / Release、v145、Windows SDK 10.0.26100.0、C++20。各 .vcxproj の全項目に対応するフィルターを1つずつ付け、Tools/ValidateProjects.ps1 で両組の XML を検証する。
- サブモジュール内を直接変更せず、移植箇所・ライセンス・検証結果を残す。変更した経路の --verify、Tools/TestCLI.ps1、Tools/TestWindow.ps1 と両構成のビルドを確認する。
- 速度比較には他の重い GPU 処理がない状態の Release 版を使う。実測、理論値、公式実装、独自移植を区別する。依頼なしに公開しない。
