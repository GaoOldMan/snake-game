# 贪吃蛇 · SNAKE (C / Win32 控制台)

一个用 **纯 C（C17）** 写的 Windows 控制台贪吃蛇，零第三方依赖，只调用 Win32 API。
项目已经配好了 VS Code 的构建与调试，**打开文件夹按 F5 就能编译 + 开调试器 + 弹出控制台窗口玩**。

---

## 1. 先看它长什么样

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

## 2. 你机器上的工具链（已经确认可用，无需再装任何东西）

| 组件 | 路径 | 版本 |
| --- | --- | --- |
| gcc | `C:\Program Files\CodeBlocks\MinGW\bin\gcc.exe` | GCC 14.2.0 (MinGW-W64 x86_64 UCRT) |
| gdb | `C:\Program Files\CodeBlocks\MinGW\bin\gdb.exe` | GDB 16.2 |
| VS Code 插件 | `ms-vscode.cpptools` | 已安装（提供 F5 调试能力） |

这台机器上没装 MinGW/MSVC，但 **Code::Blocks 自带了 MinGW-W64**，所以直接用它的编译器，不必再下载几个 GB 的工具链。

如果哪天你把 Code::Blocks 卸载了或换了位置，**只需要改一个文件**：`.vscode/settings.json` 里的两行路径 ——

```jsonc
"snake.gccPath": "C:/Program Files/CodeBlocks/MinGW/bin/gcc.exe",
"snake.gdbPath": "C:/Program Files/CodeBlocks/MinGW/bin/gdb.exe",
```

`tasks.json` 和 `launch.json` 都是通过 `${config:snake.gccPath}` 引用它们的，会自动跟着变。

---

## 3. 三种跑法

### 方式 A：F5 一键调试（推荐）

1. VS Code → **文件 → 打开文件夹** → 选择本文件夹 `snake-game`
2. 直接按 **F5**

VS Code 会自动做三件事：用 gcc 编译出带调试信息的 `snake.exe` → 启动 gdb → **弹出一个真正的控制台窗口**跑游戏。

> 关键点：调试配置里 `externalConsole` 必须是 `true`。这个游戏用的是 Win32 控制台 API（`WriteConsoleOutputW` 直接往屏幕缓冲区写字符和颜色），
> VS Code 内置的调试终端只是个管道，跑起来只会报"需要真实控制台窗口"。

想下断点的话，`game_step()` 和 `render_frame()` 是最好的两个位置（见第 6 节）。

### 方式 B：构建任务 + 运行任务

- `Ctrl+Shift+B` → 默认构建任务 `build (gcc, debug)`
- `Ctrl+Shift+P` → `Tasks: Run Task` → 选：
  - `build (gcc, debug)`：`-O0 -g3`，带调试信息
  - `build (gcc, release)`：`-O2 -s`，体积小速度快
  - `run (snake.exe)`：直接运行已编译的游戏
  - `selftest (--selftest)`：跑自动自检
  - `build (MSVC, 需装 VS Build Tools)`：只有你另外装了 VS 才可用

### 方式 C：手敲命令

在 VS Code 的终端里（`settings.json` 已经把 MinGW 的 `bin` 加进终端 PATH，所以 `gcc` 可以直接用）：

```powershell
gcc -std=c17 -Wall -Wextra -O0 -g3 snake.c -o snake.exe
.\snake.exe
```

---

## 4. 玩法与命令行参数

| 按键 | 作用 |
| --- | --- |
| `↑` `↓` `←` `→` 或 `W` `A` `S` `D` | 转向（支持两帧输入缓冲，快速连按不会丢；禁止 180° 掉头） |
| `P` | 暂停 / 继续 |
| `R` | 重新开始（最高分保留） |
| `Q` 或 `Esc` | 退出 |

规则：撞墙死、撞自己死、**追着尾巴走不算死**（尾格会在同一帧让开）。吃一个食物 +10 分、蛇长 +1；每吃 5 个升一级，每步间隔从 140 ms 递减到最低 55 ms。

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

---

## 5. 自检：不玩游戏也能验证逻辑

```powershell
.\snake.exe --selftest
```

覆盖 22 项断言，包括：初始化合法性、直行、禁止掉头、连续转向不丢输入、撞墙、撞自己、吃食物得分与重新生成食物、追尾不判死、环形缓冲 20 步后仍然首尾相连且无重叠、同种子随机数可复现、升级与速度下限、渲染缓冲区（边框/空白格/蛇头颜色/食物颜色）。

```
[PASS] T1 初始化: 长度=3, 方向=右, 存活
...
自检结束: ALL PASS（失败 0 项）
```

---

## 6. 代码结构（`snake.c`，约 860 行，全部有中文注释）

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

## 7. 常见问题
**Q：按 F5 报 Unexpected GDB output from command "-environment-cd ..." : ... No such file or directory？**
项目路径里不能出现中文等非 ASCII 字符。这个 MinGW 版 gdb 走的是 Windows 的 ANSI(GBK) 文件 API，
而 cpptools 按 UTF-8 把路径发给 gdb，两边字节对不上，gdb 就会去找一个乱码目录名而报「目录不存在」。
把项目放在纯英文路径下即可 —— 本项目就因此从 E:\C语言\snake-game 挪到了 E:\snake-game。
注意 gcc 编译不受影响，只有 gdb 启动调试这一步会挂。

**Q：控制台里中文是方块或乱码 / 画面挤成一团？**
游戏启动时已经自动换成等宽中文字体（默认新宋体 24px）并调整窗口了，标题栏能看到实际使用的字体和字号。
如果标题栏显示了字体但画面仍然很挤，那是 Windows Terminal 忽略了字体 API —— 按 **Ctrl + 鼠标滚轮** 调字号，
或把默认终端改回"Windows 控制台主机"。也可以手动指定：`snake.exe --font-size 30`（想要多大都行，12..40），
或者 `snake.exe --ascii` 干脆用纯英文界面。

**Q：F5 之后游戏窗口一闪就没了，或者在 VS Code 终端里报 "needs a real console window"？**
检查 launch.json 里 `"externalConsole": true` 是否被改动过。用集成终端（`console: "integratedTerminal"`）是跑不了这个游戏的，那里只能用 `--selftest`。

**Q：游戏窗口里按键没反应？**
`_kbhit()` 读的是**该控制台窗口**的输入缓冲区，需要点击一下游戏窗口让它成为前台窗口。

**Q：.vscode/settings.json 里 `snake.gccPath` 有黄色波浪线警告？**
那是我加的自定义配置项，给 tasks.json / launch.json 复用路径用的，VS Code 会提示"未知配置项"，不影响任何功能。

**Q：想用 MSVC 编译？**
装 Visual Studio Build Tools（勾选"使用 C++ 的桌面开发"），然后从开始菜单打开 "x64 Native Tools Command Prompt"，用 `cl /nologo /std:c17 /W4 /utf-8 /Zi /Fe:snake.exe snake.c`，VS Code 里则选 `▶ 调试 (MSVC / cppvsdbg)` 配置。注意 MSVC 编译含中文的源文件必须加 `/utf-8`。

---

## 8. 目录结构

```
snake-game/
├─ snake.c                       # 全部游戏代码（逻辑 + 渲染 + 自检）
├─ snake.exe                     # 已编译好的调试版本（可直接双击玩）
├─ README.md
├─ .gitignore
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
