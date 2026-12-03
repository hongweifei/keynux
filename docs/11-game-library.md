# 游戏库与 RetroArch

游戏库将 ROM 目录、核心选择与 RetroArch 启动整合为桌面内的完整链路。扫描与核心映射位于 `src/game/library.c`；界面复用启动器的 3×3 卡片与分页，文件系统逻辑保留在游戏库模块。

RetroArch 与核心不进入基础镜像。用户在应用管理安装“RetroArch 与核心”，对应包 `retroarch-keynux` 依赖 `retroarch`、九个核心与三套界面资产；元包自带八个核心信息文件并替代 `libretro-core-info`，PS1 核心自带信息文件，避免同名文件冲突。安装完成后游戏库直接读取 `/usr/lib/libretro`。

## 链路

```mermaid
flowchart LR
    A[首页 X] --> B[ui_launcher_show<br/>games=true]
    C[启动器 X] --> B
    B --> D[kx_games_get]
    D --> E[扫描 game_dirs]
    E --> F[按扩展名匹配 core_rules]
    F --> G[检查 core_dir 中的核心]
    G --> H[游戏卡片]
    H --> I[A 启动]
    I --> J[kx_game_launch]
    J --> K[keynux-launch retroarch<br/>-f -L 核心 ROM]
    K --> L[退出 RetroArch]
    L --> M[keynuxctl launcher.games]
    M --> B
```

## 配置

```ini
# 冒号分隔的 ROM 目录，支持子目录
game_dirs = /roms:/home/keynux/roms

# libretro 核心目录
core_dir = /usr/lib/libretro
```

扫描从每个根目录开始，递归最多 4 层，跳过隐藏项、符号链接与非普通文件。标题取文件名去掉扩展名，下划线替换为空格，按标题不区分大小写排序。单次最多收录 256 个 ROM。

## 扩展名与核心

| 扩展名 | 系统 | 核心 |
| --- | --- | --- |
| `nes` / `fds` | NES / FDS | `nestopia_libretro.so` |
| `sfc` / `smc` | SFC | `snes9x_libretro.so` |
| `gb` / `gbc` | GB / GBC | `gambatte_libretro.so` |
| `gba` | GBA | `mgba_libretro.so` |
| `md` / `gen` / `smd` / `sms` / `gg` | MD / SMS / GG | `genesis_plus_gx_libretro.so` |
| `cue` / `chd` / `pbp` / `m3u` | PS1 | `pcsx_rearmed_libretro.so` |
| `n64` / `z64` / `v64` | N64 | `mupen64plus_next_libretro.so` |
| `pce` | PCE | `mednafen_pce_libretro.so` |
| `zip` | 街机 | `mame_libretro.so` |

扫描时用 `access(R_OK)` 判断核心是否可读。核心缺失的条目仍然显示，副标题标为“核心未安装”；按 A 只显示提示，RetroArch 保持关闭。

## 界面与按键

游戏库与应用列表共用启动器覆盖层：

- 标题为“游戏”，右上角显示页码。
- 卡片首字徽标使用绿色强调，副标题显示系统与核心状态。
- 空列表显示“游戏目录为空”，并提示 ROM 目录。
- `X` 在应用与游戏库之间切换。
- `A` 启动当前游戏；`B` / `Y` 关闭启动器。
- 方向键移动焦点，`L1` / `R1` 翻页。

首页无窗口时按 `X` 直接进入游戏库；`L1 + Y` 仍打开应用列表。

## 启动与返回

启动命令为：

```sh
/usr/bin/keynux-launch retroarch -f -L '<core_path>' '<rom_path>'
/usr/bin/keynuxctl launcher.games
```

`keynux-launch` 按命令 basename 加载 `/etc/keynux/profiles/retroarch.conf`，注入 Wayland 视频驱动与缩放环境。RetroArch 退出后，同一条 shell 命令继续执行 `keynuxctl launcher.games`，由 shell 串行重新打开游戏库。

核心与 ROM 路径都经过单引号转义，路径中的空格和单引号也能正确传递。

## 状态与验收

`keynuxctl state` 的 `launcher` 对象增加 `games`：

```json
{
  "launcher": {
    "open": true,
    "games": true,
    "page": 0,
    "focus": 0,
    "count": 1,
    "total": 1,
    "pages": 1
  }
}
```

验收步骤：

1. 在 `game_dirs` 放入至少一个受支持的 ROM，在 `core_dir` 放入对应核心文件。
2. 首页按 `X`，确认标题为“游戏”、卡片显示标题与系统，页码正确。
3. 按 `X`，确认切换到“应用”；再按 `X` 回到“游戏”。
4. 移走核心后执行 `keynuxctl launcher.reload`，确认卡片副标题变成“核心未安装”；按 `A` 后启动器保持打开。
5. 恢复核心后按 `A`，确认 `retroarch -f -L <核心> <ROM>` 收到正确参数；退出后游戏库重新出现。
6. 在 640×480 与 1280×720 上重复，确认卡片布局完整、底栏提示完整。

QEMU 验收使用桩 `retroarch` 记录参数，覆盖 640/720 游戏库、应用切换、核心缺失与启动往返；真实 RetroArch、libretro 核心包与真机性能仍需在目标系统验证。

## 当前边界

- 当前列表仅使用文件名、系统与核心状态。
- 收藏、最近游玩、存档管理与每游戏核心覆盖列入后续范围。
- `zip` 统一使用 MAME 核心，街机平台按扩展名识别。
- 核心包与 RetroArch 由 `retroarch-keynux` 元包提供，`keynux-meta` 不包含这些依赖；未安装时游戏库保留条目并提示核心缺失。
