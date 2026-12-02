#!/bin/bash
# 从 Noto Sans CJK 生成 Keynux UI 字体子集。
#
# 生成物包含拉丁字母、常用标点、箭头与完整 CJK 基本区，
# 供合成器用 FreeType 直接渲染中文，同时交给 fontconfig 作为系统无衬线字体。
set -euo pipefail

SOURCE=${SOURCE:-/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc}
OUTPUT=${OUTPUT:-$(cd "$(dirname "$0")/.." && pwd)/build/fonts/KeynuxSans.otf}
PYFTSUBSET=${PYFTSUBSET:-pyftsubset}

[ -f "$SOURCE" ] || {
  echo "源字体文件缺失：$SOURCE，请先安装 noto-fonts-cjk" >&2
  exit 1
}

mkdir -p "$(dirname "$OUTPUT")"
"$PYFTSUBSET" "$SOURCE" \
  --font-number=2 \
  --output-file="$OUTPUT" \
  --unicodes='U+0020-007E,U+00A0-00FF,U+2000-206F,U+2190-21FF,U+2460-24FF,U+25A0-25FF,U+3000-303F,U+4E00-9FFF,U+FF00-FFEF' \
  --layout-features='*' \
  --name-IDs='*' \
  --name-languages='*' \
  --notdef-glyph \
  --recommended-glyphs

echo "已生成 $OUTPUT"
