# Clash Mini Reloaded

一个只有几百 KB、纯 Win32 API 写成的 Clash (mihomo) 托盘启动器。

它只做四件事：

- 启动 / 停止 / 重启 Clash 内核，最小化在托盘
- 一键开关 Windows 系统代理
- 定时更新订阅，配置变化后自动重载内核
- 打开你在配置里设置的 Web 控制面板

**配置文件是一等公民。** 订阅和本地 YAML 原样交给内核，程序不做任何覆写、合并或注入。节点选择、流量、日志这些界面交给 `external-ui` / 任意在线面板。

## 使用

把 `ClashMini.exe` 和内核放在同一个目录（便携模式，目录需要可写）：

```
ClashMini.exe
mihomo-windows-amd64.exe     ← 或者放进 core\ 目录；自动查找 mihomo*.exe / clash*.exe
ClashMini.ini                ← 首次运行自动生成
profiles\*.yaml              ← 配置文件 / 订阅下载到这里
logs\core.log                ← 内核输出
```

内核的工作目录 (`-d`) 是程序目录，所以 `external-ui: ui`、geo 数据、`cache.db` 等相对路径都相对于程序目录。

### 托盘菜单

| 菜单 | 说明 |
| --- | --- |
| 系统代理 | 把系统代理指向 `127.0.0.1:<mixed-port 或 port>`，退出或内核停止时自动关闭 |
| 打开控制面板 | 见下文 |
| 配置 ▸ | 切换 `profiles` 中的配置；更新订阅、添加订阅、编辑当前配置、打开目录 |
| 启动 / 重启 / 停止内核 | |
| 查看内核日志 | `logs\core.log` |
| 编辑设置 | 用记事本打开 `ClashMini.ini` |
| 开机启动 | 写入 `HKCU\...\Run` |

托盘图标：灰色 = 内核未运行，蓝色 = 运行中，绿色 = 运行中且系统代理已开启。

### 配置如何生效

- 切换配置、订阅更新、或者你手动保存当前配置文件后，程序会先用 `内核 -t` 校验，通过后通过 `external-controller` 调用 `PUT /configs` 热重载；配置里没有 `external-controller` 时则重启内核。
- 校验不通过时保持当前运行的配置，并弹出内核给出的错误信息。
- 下载的订阅也会先校验，不通过则不会覆盖原文件。

### 控制面板

在配置里写上：

```yaml
external-controller: 127.0.0.1:9090
external-ui: ui
external-ui-url: https://github.com/MetaCubeX/metacubexd/archive/refs/heads/gh-pages.zip
secret: ""
```

菜单「打开控制面板」就会打开 `http://127.0.0.1:9090/ui/`。

也可以在 `ClashMini.ini` 里指定任意面板地址，`{host}` `{port}` `{secret}` 会被替换：

```ini
Dashboard=https://metacubex.github.io/metacubexd/#/setup?hostname={host}&port={port}&secret={secret}
```

### ClashMini.ini

```ini
[General]
Profile=my.yaml          ; 当前配置
Core=                    ; 内核路径，留空自动查找
SystemProxy=0
UpdateInterval=12        ; 订阅自动更新间隔（小时），0 关闭
UserAgent=clash.meta     ; 下载订阅时的 UA
Dashboard=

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

## 免责声明

- 本项目仅供学习与技术交流使用，是一个通用的进程启动与系统代理设置工具，不提供、不内置、也不推荐任何代理服务器、订阅或节点。
- 本项目与 Clash、mihomo (Clash.Meta) 及其开发者没有任何关联。内核需由用户自行获取，请遵守其各自的许可协议。
- 使用者应遵守所在国家和地区的法律法规，自行承担使用本软件的一切后果。因使用或无法使用本软件造成的任何直接或间接损失，以及由此引发的法律责任，作者及贡献者概不负责。
- 本软件按“原样”提供，不附带任何明示或暗示的担保（详见 MPL-2.0 第 6、7 条）。
- 下载、使用本软件即表示你已阅读并同意本声明；如不同意，请立即停止使用并删除。

**Disclaimer.** This project is for learning and technical exchange only. It is a generic launcher and system-proxy switch; it does not provide or endorse any proxy service. It is not affiliated with Clash or mihomo. You are solely responsible for complying with the laws of your jurisdiction and for any consequences of using it. The software is provided "as is", without warranty of any kind, and the authors accept no liability for any damages or legal consequences arising from its use.

## License

MPL-2.0
