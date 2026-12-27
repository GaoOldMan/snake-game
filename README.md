# 贪吃蛇 · SNAKE（C / Win32 控制台）

[![CI](https://github.com/GaoOldMan/snake-game/actions/workflows/ci.yml/badge.svg)](https://github.com/GaoOldMan/snake-game/actions/workflows/ci.yml)

一个用 **纯 C（C17）** 写的 Windows 控制台贪吃蛇：零第三方依赖，只用 Win32 API 画界面和读键盘。
逻辑与渲染彻底分离，自带 22 项逻辑自检和一套端到端验证脚本。

---

## 一、怎么下载、怎么玩

### 方式 1：直接下载 `snake.exe`（最省事，不用装编译器）

1. 打开 **[Releases 下载页](https://github.com/GaoOldMan/snake-game/releases/latest)**，下载 **`snake.exe`**
2. **双击运行**（Windows 10 / 11，64 位），弹出控制台窗口即开始游戏
3. 方向键或 `W` `A` `S` `D` 转向，`P` 暂停，`R` 重开，`Q` / `Esc` 退出

> 提示：在 Windows Terminal 里运行时，游戏设置的字体可能不生效（字体太小的话按 `Ctrl + 鼠标滚轮` 调大，或把系统「默认终端应用程序」改回「Windows 控制台主机」）。

### 方式 2：下载源码自己编译

1. 点本页右上角绿色 **Code → Download ZIP** 下载解压，或执行：
   ```bash
   git clone https://github.com/GaoOldMan/snake-game.git
   ```
2. 准备一个 C 编译器（Windows 上任选其一：MinGW-w64 `gcc`、Code::Blocks 自带的 MinGW、或 Visual Studio Build Tools 的 MSVC）
3. 在项目目录打开终端，编译并运行：

   ```powershell
   gcc -std=c17 -O2 -s snake.c -o snake.exe
   .\snake.exe
   ```

   用 MSVC 的话，在「x64 Native Tools Command Prompt」里：

   ```bat
   cl /nologo /std:c17 /W4 /utf-8 /O2 /Fe:snake.exe snake.c
   ```

---

## 二、游戏长什么样

游戏画面是 66×25 个字符的字符缓冲区，双色实心块绘制（边框青色、蛇头亮绿、蛇身绿、食物亮红）：

```
                      贪 吃 蛇   ·   S N A K E
                    得分 0      等级 1      最高分 0
██████████████████████████████████████████████████████████████████
█                                          ██                    █
█                                          ██                    █
█                                          ██                    █
█                                                                █
█                    ██                                          █
█                                                                █
█                ████████████████████████████████                █
█                █                              █                █
█                █           游 戏 结 束            █                █
█                █      本局得分 0      蛇身长度 3      █                █
█                █   按 R 重新开始      Q / ESC 退出   █                █
█                █                              █                █
█                ████████████████████████████████                █
█                                                                █
█                                                                █
█                                                                █
██████████████████████████████████████████████████████████████████
            方向键/WASD 移动      P 暂停      R 重开      Q 退出
```

> 上图是把游戏真实的 Win32 渲染缓冲区（`CHAR_INFO`）转成文本打印出来的，不是手画的示意图。
> 拿到这张图的方式：`snake.exe --dump`，或者运行 `tests/verify-console.ps1` 直接读真实控制台窗口的屏幕缓冲区。

---

## 三、玩法与规则

| 按键 | 作用 |
| --- | --- |
| `↑` `↓` `←` `→` 或 `W` `A` `S` `D` | 转向（支持两帧输入缓冲，快速连按不会丢；禁止 180° 掉头） |
| `P` | 暂停 / 继续 |
| `R` | 重新开始（最高分保留） |
| `Q` 或 `Esc` | 退出 |

规则：撞墙死、撞自己死、**追着尾巴走不算死**（尾格会在同一帧让开）。吃一个食物 +10 分、蛇长 +1；每吃 5 个升一级，每步间隔从 140 ms 递减到最低 55 ms。

### 命令行参数

| 参数 | 说明 |
| --- | --- |
| `snake.exe` | 开始游戏 |
| `--ascii` | 纯英文界面（控制台字体显示不出中文时用） |
| `--font 新宋体` | 指定控制台字体（默认自动挑一个等宽中文字体） |
| `--font-size 28` | 字体像素高度 12..40，默认 **24**；越大画面越大 |
| `--no-font` | 不修改控制台字体，只把窗口调到刚好放下棋盘 |
| `--selftest` | 自动逻辑自检：22 项断言，打印 PASS/FAIL + ASCII 棋盘，全通过时退出码 0 |
| `--dump` | 把渲染缓冲区转成文本打印，**不需要真实控制台**（自动化测试用） |
| `--seed 123` | 固定随机种子，便于复现 |
| `--help` | 帮助 |

### 觉得画面太小 / 太挤？字体是自动换过的

默认的控制台字体有两个毛病：字号小，而且（Consolas、点阵字体）**不含中文字形**，中文只能靠字体回退硬塞进双宽格子里，看着又窄又挤。

所以游戏启动时会用 `SetCurrentConsoleFontEx` 换成带中文的等宽字体，并**从 24px 起逐级缩小，直到 66×25 的棋盘能完整放进窗口**为止。默认效果（已验证）：

```
window title       : 贪吃蛇 SNAKE (C)  ·  新宋体  12x24 px
console font face  : 新宋体        console cell (px) : 12 x 24
visible window     : 66 x 25 chars  window size (px)  : 792 x 600
```

**窗口标题栏会显示实际生效的字体和字号**，可以据此排错。想调整：

```powershell
.\snake.exe --font-size 30        # 更大：15x30 的格子，窗口 990x750
.\snake.exe --font 黑体           # 换字体
.\snake.exe --no-font             # 完全不碰字体，只调窗口大小
```

在 VS Code 里调的话，改 `.vscode/launch.json` 里对应配置的 `"args"`，例如 `"args": ["--font-size", "30"]`；
或者直接用已经准备好的配置 **`▶ 调试贪吃蛇 (大字号 30px)`**。

> 如果标题栏显示了新宋体、但窗口看上去还是很挤，说明你在 **Windows Terminal** 里跑（它的伪控制台会忽略字体 API）：
> 直接按 **Ctrl + 鼠标滚轮** 或在设置里调字号即可；也可以把系统的"默认终端应用程序"改回 **Windows 控制台主机**，
> 这样游戏的字体设置就能生效。

### 自检：不玩游戏也能验证逻辑

```powershell
.\snake.exe --selftest
```

覆盖 22 项断言，包括：初始化合法性、直行、禁止掉头、连续转向不丢输入、撞墙、撞自己、吃食物得分与重新生成食物、追尾不判死、环形缓冲 20 步后仍然首尾相连且无重叠、同种子随机数可复现、升级与速度下限、渲染缓冲区（边框/空白格/蛇头颜色/食物颜色）。

```
[PASS] T1 初始化: 长度=3, 方向=右, 存活
...
自检结束: ALL PASS（失败 0 项）
```

> **CI 自动跑**：每次 push / PR 都会在 GitHub Actions（`windows-latest`）上自动执行两步：
> ① gcc 编译 + `--selftest`（要求 22 项 PASS、0 FAIL）+ `--dump` / `--help` 冒烟；
> ② 在真实控制台窗口跑 `tests/verify-console.ps1`（13 项断言全过）。脚本见 `.github/workflows/ci.yml`。

---

## 四、用 VS Code 开发 / 调试（可选）

仓库已经配好了 VS Code 的构建与调试（`.vscode/` 目录），**打开文件夹按 F5 就能编译 + 开调试器 + 弹出控制台窗口玩**。

### 1. 先确认编译器路径

`.vscode/settings.json` 里有两个自定义配置项：

```jsonc
"snake.gccPath": "C:/Program Files/CodeBlocks/MinGW/bin/gcc.exe",
"snake.gdbPath": "C:/Program Files/CodeBlocks/MinGW/bin/gdb.exe",
```

`tasks.json` 和 `launch.json` 都是通过 `${config:snake.gccPath}` / `${config:snake.gdbPath}` 引用它们的。
**如果你电脑上的 gcc / gdb 不在这个位置**（比如自己装的 MinGW-w64、MSYS2 等），把这两行改成你的实际路径即可，其它配置会自动跟着变。

### 2. 三种跑法

| 方式 | 怎么做 |
| --- | --- |
| **F5 一键调试（推荐）** | 打开 `snake-game` 文件夹 → 直接按 `F5` → 自动用 gcc 编译出带调试信息的 `snake.exe` → 启动 gdb → **弹出真正的控制台窗口**跑游戏 |
| **构建 / 运行任务** | `Ctrl+Shift+B` 默认构建 `build (gcc, debug)`；`Ctrl+Shift+P` → `Tasks: Run Task` 里还有 `build (gcc, release)`、`run (snake.exe)`、`selftest (--selftest)`、`build (MSVC, 需装 VS Build Tools)` |
| **手敲命令** | 见上面「方式 2」，两条命令即可 |

> 关键点：调试配置里 `externalConsole` 必须是 `true`。这个游戏用的是 Win32 控制台 API（`WriteConsoleOutputW` 直接往屏幕缓冲区写字符和颜色），
> VS Code 内置的调试终端只是个管道，跑起来只会报"需要真实控制台窗口"。

想下断点的话，`game_step()` 和 `render_frame()` 是最好的两个位置（见下一节）。

---

## 五、代码结构（`snake.c`，约 860 行，全部有中文注释）

| 部分 | 关键点 |
| --- | --- |
| 蛇的数据结构 | 环形缓冲 `ring[MAX_CELLS]` + `head` + `len`：前进和生长都是 O(1)，不用搬数组；另有占用位图 `occ[BOARD_H][BOARD_W]` 与之同步 |
| `game_step()` | **纯逻辑**：消费输入缓冲 → 计算新蛇头 → 判撞墙/撞自己（查位图，尾格在不吃时让开）→ 写新头并更新位图 → 吃到食物才 `len++` |
| `place_food()` | xorshift32 确定性随机 + 1000 次拒绝采样（查位图 O(1)），兜底线性扫描；棋盘填满即通关 |
| `render_frame()` | **纯渲染**：只往 `g_cells`（`CHAR_INFO` 数组）写字符和颜色属性，不碰任何控制台 API；蛇身按节直接遍历画格，O(蛇长) |
| `screen_blit()` | 一次 `WriteConsoleOutputW` 把整屏 66×25 提交上去 —— 没有逐字符输出，所以不闪屏 |
| `handle_input()` | `_kbhit()` + `_getch()` 非阻塞轮询；方向键是 `0xE0/0x00` 前缀 + 扫描码 |
| 主循环 | `GetTickCount64()` 计时决定何时走一步（速度随等级变化），`Sleep(8)` 让按键跟手；带脏标记——画面没变化时跳过 blit，空闲时几乎不做控制台系统调用 |

因为逻辑和渲染彻底分离，`--selftest` / `--dump` 才能脱离控制台跑，调试时也更容易定位问题。

**建议的断点：**
- `snake.c` 的 `game_step()` 里 `nh` 计算之后 —— 看新蛇头坐标、`eat` 是否为真
- `place_food()` 的循环里 —— 看随机采样怎么挑空格
- 监视窗口加 `g`、`snake_at(&g, 0)`、`g->len`、`g->score`

---

## 六、常见问题

**Q：下载的 `snake.exe` 双击没反应 / 被杀毒软件拦截？**
它是刚编译出来的未签名小程序，个别杀毒软件会对未知 exe 弹提示，选择信任即可；也可以按「方式 2」自己从 `snake.c` 编译。

**Q：按 F5 报 Unexpected GDB output from command "-environment-cd ..." : ... No such file or directory？**
项目路径里不能出现中文等非 ASCII 字符。MinGW 版 gdb 走的是 Windows 的 ANSI(GBK) 文件 API，而 cpptools 按 UTF-8 把路径发给 gdb，两边字节对不上，gdb 就会去找一个乱码目录名而报「目录不存在」。
把项目放在纯英文路径下即可（例如 `D:\snake-game`）。注意 gcc 编译不受影响，只有 gdb 启动调试这一步会挂。

**Q：控制台里中文是方块或乱码 / 画面挤成一团？**
游戏启动时已经自动换成等宽中文字体（默认新宋体 24px）并调整窗口了，标题栏能看到实际使用的字体和字号。
如果标题栏显示了字体但画面仍然很挤，那是 Windows Terminal 忽略了字体 API —— 按 **Ctrl + 鼠标滚轮** 调字号，
或把默认终端改回"Windows 控制台主机"。也可以手动指定：`snake.exe --font-size 30`（支持 12..40），
或者 `snake.exe --ascii` 干脆用纯英文界面。

**Q：F5 之后游戏窗口一闪就没了，或者在 VS Code 终端里报 "needs a real console window"？**
检查 `.vscode/launch.json` 里 `"externalConsole": true` 是否被改动过。用集成终端（`console: "integratedTerminal"`）是跑不了这个游戏的，那里只能用 `--selftest`。

**Q：游戏窗口里按键没反应？**
`_kbhit()` 读的是**该控制台窗口**的输入缓冲区，需要点击一下游戏窗口让它成为前台窗口。

**Q：`.vscode/settings.json` 里 `snake.gccPath` 有黄色波浪线警告？**
那是自定义配置项，给 `tasks.json` / `launch.json` 复用路径用的，VS Code 会提示"未知配置项"，不影响任何功能。

**Q：想用 MSVC 编译？**
装 Visual Studio Build Tools（勾选"使用 C++ 的桌面开发"），然后从开始菜单打开 "x64 Native Tools Command Prompt"，用 `cl /nologo /std:c17 /W4 /utf-8 /Zi /Fe:snake.exe snake.c`，VS Code 里则选 `▶ 调试 (MSVC / cppvsdbg)` 配置。注意 MSVC 编译含中文的源文件必须加 `/utf-8`。

---

## 七、目录结构

```
snake-game/
├─ snake.c                       # 全部游戏代码（逻辑 + 渲染 + 自检）
├─ README.md
├─ LICENSE                       # MIT
├─ .gitignore                    # 忽略 *.exe 等编译产物
├─ .github/workflows/ci.yml      # CI：GitHub Actions（windows-latest）自动 gcc 编译 + --selftest + 真实控制台端到端
├─ .vscode/
│  ├─ tasks.json                 # 构建任务：gcc debug / gcc release / run / selftest / MSVC
│  ├─ launch.json                # F5 调试配置：gcc+gdb 外部控制台 / 自检 / MSVC
│  ├─ c_cpp_properties.json      # 语法解析用的编译器路径与标准
│  ├─ settings.json              # ★ 工具链路径（要改就改这里）
│  └─ extensions.json            # 推荐插件
└─ tests/
   ├─ verify-console.ps1         # 端到端验证脚本：开真实控制台窗口 + 读屏幕缓冲区 + 注入按键
   └─ check-font.ps1             # 读回控制台实际生效的字体、字号和窗口像素尺寸
```

> 编译出来的 `snake.exe` 不会提交进仓库（已被 `.gitignore` 忽略），可以从 [Releases](https://github.com/GaoOldMan/snake-game/releases/latest) 下载，或按上面的命令自己编译。

### 附：`tests/verify-console.ps1` 是怎么做端到端验证的

因为控制台游戏没法用管道截获输出，这个脚本换了条路：

1. `Start-Process` 在真实控制台窗口里启动游戏；
2. `AttachConsole` 附加到它的控制台，打开 `CONOUT$`，用 `ReadConsoleOutputCharacterW` / `ReadConsoleOutputAttribute`
   把 **66×25 个字符连同颜色属性**读回来；
3. 打开 `CONIN$`，用 `WriteConsoleInputW` 往它的输入缓冲区注入按键事件（`w`、方向键、`p`、`r`、`q`）；
4. 断言：标题文字、边框格数、蛇头/蛇身/食物的颜色属性、按键能转向、暂停时整屏哈希不变、撞墙后出现结算面板、`r` 能重开、`q` 退出码为 0。

运行方式（需要 PowerShell，并且会短暂弹出游戏窗口）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\verify-console.ps1
```

它会一边跑一边把结果写进 `tests/verify-console.log`。