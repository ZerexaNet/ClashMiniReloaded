# Clash Mini Reloaded

一个只有几百 KB、纯 Win32 API 写成的 Clash (mihomo) 托盘启动器。

它只做这几件事：

- 启动 / 停止 / 重启 Clash 内核，最小化在托盘
- 一键开关 Windows 系统代理
- 定时更新订阅，配置变化后**平滑重载**内核（不重启内核，也不依赖你在配置里开启 RESTful API）
- 一键启用内置 Web 控制面板（按需从 GitHub 下载），或者打开你自己配置的面板

**配置文件是一等公民。** 订阅和本地 YAML 原样交给内核，程序不会修改、合并或注入任何配置内容。节点选择、流量、日志这些界面交给 Web 控制面板。

## 下载

在 [Releases](https://github.com/ZerexaNet/ClashMiniReloaded/releases) 中：

- `ClashMini-vX.Y.Z-setup-x64.exe`：安装包。默认为当前用户安装（无需管理员），也可以选择为所有用户安装。
- `ClashMini-vX.Y.Z-portable-x64.zip`：便携版，解压即用，所有数据都放在程序目录。
- `nightly` 预发布：`main` 分支的最新自动构建。

安装包和便携版都**不包含内核**。首次启动时，如果找不到内核，程序会自动从 [MetaCubeX/mihomo 官方发布页](https://github.com/MetaCubeX/mihomo/releases) 下载最新版（x64 下载 `amd64-compatible` 版，ARM64 下载 `arm64` 版），放到数据目录的 `core` 文件夹，然后启动它。之后可以用托盘菜单「更新内核」升级；已是最新版时不会重复下载。

- 国内直连 GitHub 不稳定时，可以在 `ClashMini.ini` 里设置 `GitHubProxy=`（下载加速前缀），内核和内置面板的下载都会用它。
- 不想自动下载：设置 `CoreAutoDownload=0`，自己把 `mihomo.exe` 放进 `core` 文件夹；或用 `Core=` 指定路径（指定后程序不会自动更新它）。

## 使用

### 数据目录

| 版本 | 数据目录 |
| --- | --- |
| 便携版（程序旁有 `portable` 文件或 `ClashMini.ini`） | 程序所在目录 |
| 安装版 | `%LOCALAPPDATA%\ClashMiniReloaded` |

托盘菜单「打开数据目录」可以直接打开它：

```
core\mihomo*.exe     ← 内核（自动下载）；也会在程序目录中查找 mihomo*.exe / clash*.exe
ClashMini.ini        ← 设置，首次运行自动生成
profiles\*.yaml      ← 配置文件 / 订阅下载到这里
ui\                  ← 内置控制面板（启用后自动下载）
logs\core.log        ← 内核输出
```

内核的工作目录 (`-d`) 就是数据目录，所以 `external-ui: ui`、geo 数据、`cache.db` 等相对路径都相对于数据目录。

### 托盘菜单

| 菜单 | 说明 |
| --- | --- |
| 系统代理 | 把系统代理指向 `127.0.0.1:<mixed-port 或 port>`，退出或内核停止时自动关闭 |
| 控制面板 ▸ | 打开控制面板；启用 / 更新内置面板 |
| 配置 ▸ | 切换 `profiles` 中的配置；更新订阅、添加订阅、编辑当前配置、打开目录 |
| 启动 / 重启 / 停止内核 | |
| 更新内核 | 从 GitHub 下载最新版 mihomo，替换后重启内核 |
| 查看内核日志 | `logs\core.log` |
| 编辑设置 | 用记事本打开 `ClashMini.ini` |
| 打开数据目录 | |
| 开机启动 | 写入 `HKCU\...\Run` |

托盘图标：灰色 = 内核未运行，蓝色 = 运行中，绿色 = 运行中且系统代理已开启。

### 配置如何生效（平滑重载）

切换配置、订阅更新，或者你手动保存了当前配置文件之后：

1. 先用 `内核 -t` 校验新配置。不通过就保留当前正在运行的配置，并弹出内核给出的错误信息。
2. 通过后，通过一个**只属于本程序的命名管道**（`-ext-ctl-pipe \\.\pipe\ClashMiniReloaded-…`）让内核原地重载。内核进程不重启，TUN 网卡和系统代理都保持不变。
3. 这个管道不监听任何网络端口，与配置里的 `external-controller` / `secret` 无关，配置里不写它们也能平滑重载。

以下情况会改为重启内核：内核版本太旧，不支持 `-ext-ctl-pipe`；或者新配置改了 `external-controller` / `secret` / `external-ui`（mihomo 只在重启时重建控制器）。

下载的订阅同样会先校验，不通过就不会覆盖原文件。

### 控制面板

**内置面板**：在托盘菜单「控制面板 ▸ 启用内置面板」开启。首次启用时，程序会从 GitHub 下载 [metacubexd](https://github.com/MetaCubeX/metacubexd)（直连失败时会通过正在运行的内核再试一次），解压到数据目录的 `ui` 文件夹，然后重启内核并打开面板。之后可以用「更新内置面板」更新。

启用后，程序启动内核时会加上 `-ext-ui <数据目录>\ui`。如果你的配置里没有 `external-controller`，还会加上 `-ext-ctl 127.0.0.1:<WebUIPort> -secret <WebUISecret>`，只在本机监听；密钥首次自动生成并保存在 `ClashMini.ini` 里。这些都是命令行参数，配置文件本身不会被修改。

想换成 zashboard 等其他面板，修改 `WebUIUrl` 后点「更新内置面板」即可。

**配置自带的面板**：不启用内置面板时，如果配置里有 `external-controller` 和 `external-ui`，就打开 `http://<controller>/ui/`。

**自定义地址**：在 `ClashMini.ini` 的 `Dashboard=` 中填写任意地址，`{host}` `{port}` `{secret}` 会被替换为当前控制器的值。

### ClashMini.ini

```ini
[General]
Profile=my.yaml          ; 当前配置
Core=                    ; 内核路径，留空自动查找
CoreAutoDownload=1       ; 找不到内核时自动从 GitHub 下载
GitHubProxy=             ; GitHub 下载加速前缀，例如 https://ghfast.top/
SystemProxy=0
UpdateInterval=12        ; 订阅自动更新间隔（小时），0 关闭
UserAgent=clash.meta     ; 下载订阅时的 UA
WebUI=0                  ; 内置控制面板
WebUIUrl=https://github.com/MetaCubeX/metacubexd/archive/refs/heads/gh-pages.zip
WebUIPort=9090           ; 配置里没有 external-controller 时使用
WebUISecret=             ; 留空自动生成
Dashboard=               ; 自定义面板地址

[Subscriptions]
my.yaml=https://example.com/sub?token=xxx

[Updated]                ; 程序自动维护的上次更新时间
```

订阅下载先直连，失败后再通过正在运行的内核代理重试。删除订阅：从 `[Subscriptions]` 里删掉那一行（以及 `profiles` 中的文件）。

### TUN 模式

TUN 需要管理员权限。以管理员身份运行 `ClashMini.exe` 即可；注册表 `Run` 方式的开机启动不会提权，需要的话请改用任务计划程序（“使用最高权限运行”）。

## 构建

不依赖任何第三方库。

MSVC（在 “x64 Native Tools Command Prompt for VS” 中）：

```
build.bat
```

MinGW-w64 / llvm-mingw：

```
make
# 或指定交叉编译器
make CC=x86_64-w64-mingw32-gcc WINDRES=x86_64-w64-mingw32-windres
```

产物在 `build\ClashMini.exe`。图标由 `tools\make-icon.ps1` 生成。

安装包使用 [Inno Setup 6](https://jrsoftware.org/isinfo.php) 打包：

```
iscc /DMyAppVersion=0.0.2 installer\ClashMini.iss
```

CI（`.github/workflows/build.yml`）会同时生成安装包和便携版：推送 `v*` 标签时发布正式版（版本号取自标签），推送到 `main` 时更新 `nightly` 预发布。

## 免责声明

- 本项目仅供学习与技术交流使用，是一个通用的进程启动与系统代理设置工具，不提供、不内置、也不推荐任何代理服务器、订阅或节点。
- 本项目与 Clash、mihomo (Clash.Meta) 及其开发者没有任何关联，也不分发它们。内核和控制面板由程序按用户的设置，从其官方发布页下载到用户本机，请遵守其各自的许可协议（mihomo 为 GPL-3.0）。
- 使用者应遵守所在国家和地区的法律法规，自行承担使用本软件的一切后果。因使用或无法使用本软件造成的任何直接或间接损失，以及由此引发的法律责任，作者及贡献者概不负责。
- 本软件按“原样”提供，不附带任何明示或暗示的担保（详见 MPL-2.0 第 6、7 条）。
- 下载、使用本软件即表示你已阅读并同意本声明；如不同意，请立即停止使用并删除。

**Disclaimer.** This project is for learning and technical exchange only. It is a generic launcher and system-proxy switch; it does not provide or endorse any proxy service. It is not affiliated with Clash or mihomo and does not redistribute them; the core and dashboard are downloaded from their official releases onto your machine at your request. You are solely responsible for complying with the laws of your jurisdiction and for any consequences of using it. The software is provided "as is", without warranty of any kind, and the authors accept no liability for any damages or legal consequences arising from its use.

## License

MPL-2.0
