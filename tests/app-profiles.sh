#!/bin/sh
# 应用画像回归：清单覆盖、画像语法、启动器注入与专用配置。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
LAUNCH="$ROOT/data/session/keynux-launch"
PROFILE_DIR="$ROOT/data/session/profiles"
TMP=$(mktemp -d /tmp/keynux-apps.XXXXXX)
trap 'rm -rf "$TMP"' EXIT INT TERM

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

for file in "$ROOT"/data/apps/*.app; do
	app=$(basename "$file" .app)
	case "$app" in
	portmaster) profile=keynux-portmaster ;;
	oldbits-hub) profile=keynux-oldbits ;;
	*) continue ;;
	esac
	check "$app 画像存在" \
		"$([ -s "$PROFILE_DIR/$profile.conf" ] && echo yes || echo no)" "yes"
done

for file in "$PROFILE_DIR"/*.conf; do
	if sh -n "$file"; then
		ok "画像语法 $(basename "$file")"
	else
		bad "画像语法 $(basename "$file")"
	fi
done

cat > "$TMP/mpv" <<'FAKE'
#!/bin/sh
printf '%s' "${KEYNUX_PROFILE:-}"
FAKE
chmod +x "$TMP/mpv"
check "按命令名加载画像" \
	"$(PATH="$TMP:$PATH" KEYNUX_PROFILE_DIR="$PROFILE_DIR" "$LAUNCH" mpv)" "mpv"

check "Firefox 字体缩放" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=firefox \
		"$LAUNCH" sh -c 'printf "%s" "$GDK_DPI_SCALE"')" "1.2"
check "Firefox Wayland 导出" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=firefox \
		"$LAUNCH" sh -c 'printf "%s" "$MOZ_ENABLE_WAYLAND"')" "1"
check "Chromium 缩放导出" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=chromium \
		"$LAUNCH" sh -c 'printf "%s" "$CHROMIUM_FLAGS"')" \
	"--ozone-platform=wayland --force-device-scale-factor=1.2 --enable-features=UseOzonePlatform"
check "VLC 后端导出" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=vlc \
		"$LAUNCH" sh -c 'printf "%s" "$QT_QPA_PLATFORM"')" "wayland;xcb"
check "Moonlight Qt 后端" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=moonlight \
		"$LAUNCH" sh -c 'printf "%s" "$QT_QPA_PLATFORM"')" "wayland;xcb"
check "Moonlight SDL 后端" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=moonlight \
		"$LAUNCH" sh -c 'printf "%s" "$SDL_VIDEODRIVER"')" "wayland"
check "PortMaster SDL 后端" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=keynux-portmaster \
		"$LAUNCH" sh -c 'printf "%s" "$SDL_VIDEODRIVER"')" "wayland"
check "OldBits Hub SDL 后端" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=keynux-oldbits \
		"$LAUNCH" sh -c 'printf "%s" "$SDL_VIDEODRIVER"')" "wayland"
check "版本化命令回退主画像" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=gimp-2.10 \
		"$LAUNCH" sh -c 'printf "%s" "$GDK_DPI_SCALE"')" "1.0"
check "htop 使用专用配置" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=htop \
		"$LAUNCH" sh -c 'printf "%s" "$HTOPRC"')" \
	"/etc/keynux/apps/htoprc"
check "mpv 使用专用配置目录" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE=mpv \
		"$LAUNCH" sh -c 'printf "%s" "$MPV_HOME"')" \
	"/etc/keynux/apps/mpv"
check "拒绝越界画像名" \
	"$(KEYNUX_PROFILE_DIR="$PROFILE_DIR" KEYNUX_PROFILE='../evil' \
		"$LAUNCH" sh -c 'printf "%s" "${KEYNUX_PROFILE:-}"')" ""

check "mpv 配置存在" "$([ -s "$ROOT/data/session/apps/mpv/mpv.conf" ] && echo yes || echo no)" "yes"
check "htop 配置存在" "$([ -s "$ROOT/data/session/apps/htoprc" ] && echo yes || echo no)" "yes"
check "mpv 使用 Wayland GPU" \
	"$(grep -c '^gpu-context=wayland$' "$ROOT/data/session/apps/mpv/mpv.conf" || true)" "1"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
