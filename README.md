<p align="center">
  <img src="./ikeback_logo.png" alt="ikeback Logo" width="128" height="128">
</p>

<h1 align="center">ikeback</h1>

<p align="center">
  <strong>开源课堂教学管理平台</strong><br>
  看得见、管得住、记得下、评得准
</p>

<p align="center">
  基于 <a href="https://github.com/veyon/veyon">Veyon</a> 4.x 的教学管理定制分支，
  集成教师机控制台、学生机客户端、Android 教室端与本地 AI。
</p>

<p align="center">
  <a href="https://github.com/zk26/ikeback/releases"><img src="https://img.shields.io/badge/release-v5.3.9-2563eb" alt="Release v5.3.9"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--2.0--or--later-545454" alt="License GPL-2.0-or-later"></a>
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Android-1677ff" alt="Platform Windows and Android">
  <img src="https://img.shields.io/badge/Qt-Qt6-41cd52" alt="Qt6">
  <img src="https://img.shields.io/badge/status-active-22c55e" alt="Status active">
</p>

<p align="center">
  本分支不是 Veyon 官方版本，与上游项目无隶属关系。产品名统一为英文小写 <code>ikeback</code>。
</p>

---

## 功能特性

| 功能 | 说明 |
|---|---|
| 课堂控制台 | 屏幕广播、窗口演示、远程控制、锁屏、禁网与应用管控 |
| 座位与签到 | 班级名单、座位网格、批量登录、实时签到与三态核对 |
| 行为记录 | 按机器、学生和课堂记录活动，支持日志筛选与 CSV 导出 |
| 积分与报表 | 全班加减分、个人词云、兴趣分析与期末报表 |
| 本地 AI | OpenAI 兼容接口，学生端悬浮聊天与提问留痕 |
| Android 教室端 | 班级管理、课堂控制、课表、名单与数据查看 |
| 学生机保护 | UWF 写入保护、退出保护与每堂课动态密钥 |
| 本地部署 | 数据保存在教师机，密钥不上网，不依赖云端服务 |

完整功能、实现位置与验收状态见 [`IKEBACK-FEATURES.md`](desktop/docs/IKEBACK-FEATURES.md)。

---

## 项目结构

```text
G:\veyon\                      (= 仓库根)
├── README.md                 项目总入口
├── LICENSE                    GNU GPL v2 全文（项目授权：GPL-2.0-or-later）
├── NOTICE.md                  版权、许可、修改与合规声明
├── ikeback_logo.png           品牌 Logo 源文件
├── desktop\                   桌面端（Veyon 源码 + classroom 插件）
│   ├── plugins\classroom\    课堂管理、签到、积分、AI 与 Bridge
│   ├── docs\                 协议、构建、部署与发布文档
│   └── scripts\              Windows 运行时收集与 NSIS 安装脚本
├── mobile\                    Android 教室端 App（Android Studio 打开此目录）
├── build\                    本机 CMake 构建目录（不提交）
├── payload\                  可直接运行的 Windows 产物目录（不提交）
└── dist\                     教师端 / 学生端安装包（不提交）
```

`ikeback_logo.png` 是唯一的品牌图标来源，桌面端 `.ico` 与 Android `mipmap` 图标均由它生成。
本机编译产物统一放在项目内的 `build\`、`payload\` 与 `dist\`，不会写入 `D:\ibuild` 工具目录。

**进程与命名**：所有进程均为 `ikeback-master.exe` / `ikeback-server.exe` /
`ikeback-worker.exe` / `ikeback-service.exe` / `ikeback-configurator.exe` /
`ikeback-cli.exe` / `ikeback-wcli.exe`，Windows 服务名为 `ikebackService`，
安装目录为 `%PROGRAMFILES64%\ikeback\Master`（教师机）与 `...\Student`（学生机）。
CMake 构建目标、核心库 `ikeback-core.dll`、插件 DLL 与配置数据目录沿用上游标识，
详见 `NOTICE.md` §4.1。

本仓库保留上游 Veyon 的完整提交历史（详见 `git log`）。

---

## 2. 三类发布产物

| 产物 | 形态 | 内容 |
|---|---|---|
| **教师端** | `ikeback-teacher-<ver>-win64-setup.exe` | NSIS 安装程序：组件页「服务端(必选) + 教师控制台(可选)」，自动注册并启动服务 |
| **学生端** | `ikeback-student-<ver>-win64-setup.exe` | NSIS 安装程序：组件页**只有服务端(必选)**，不安装也不出现 Master |
| **APP** | `ikeback-Mobile-<ver>.apk` | Android 11+ 教室端（网段发现、密钥同步、班级数据、控制指令、期末表、词云） |

产物命名、内容清单、校验与安装步骤见
[`desktop/docs/IKEBACK-RELEASE.md`](desktop/docs/IKEBACK-RELEASE.md)。

> 仓库内**不提交预编译二进制**。三类产物由
> [发布工作流](.github/workflows/ikeback-release.yml) 在推送 `v*` tag 或手动触发时于云端**真实编译并发布**：
>
> | Job | 环境 | 产出 |
> |---|---|---|
> | `android` | Ubuntu 24.04 + JDK 21 | `ikeback-Mobile-<ver>.apk` |
> | `windows` | Windows + MSYS2 UCRT64 + Qt6/MinGW + ntldd + NSIS | 教师端 / 学生端两个 `setup.exe` |
> | `package` | Windows | 组装三类产物 + `SHA256SUMS.txt` + 发布说明 |
>
> 三类产物全部真实编译，不含占位包或伪造二进制。
> Windows 编译路线见 [`IKEBACK-BUILD.md` 路线 D](desktop/docs/IKEBACK-BUILD.md)。

---

## 3. 快速开始

### 桌面端（**只能 MinGW-w64/GCC**，MSVC 不可行）

完整方案见 [`desktop/docs/IKEBACK-BUILD.md`](desktop/docs/IKEBACK-BUILD.md)。
本机装 Qt6-MinGW + 自编 QCA-Qt6 + LibVNC 等依赖较重；**推荐先推代码到 `main`，
由 [GitHub Actions 编译工作流](.github/workflows/ikeback-build.yml) 做真实编译验证**
（<https://github.com/zk26/ikeback/actions> → ikeback Build Check → Run workflow）。

```powershell
# 有完整 MinGW 工具链时（简写，详见 IKEBACK-BUILD.md）
cmake -S desktop -B build -G Ninja -DWITH_QT6=ON -DWITH_WEBAPI=OFF -DWITH_CORE_ONLY=OFF
cmake --build build
```

### Android（JDK 21+ 与 Android SDK；本机 `JAVA_HOME` 需指向 JDK 根目录，不要带 `\bin`）

```powershell
$env:JAVA_HOME = 'E:\jdk-23.0.2'
$env:ANDROID_HOME = 'G:\Andorid'
cd mobile
.\gradlew.bat :app:assembleDebug :app:testDebugUnitTest
```

### 打安装程序（有 MSYS2 UCRT64 工具链时）

```bash
bash desktop/scripts/collect-windows-runtime.sh
mkdir -p dist
{ printf '\xEF\xBB\xBF'; cat desktop/scripts/ikeback-installer.nsi; } > installer.nsi
makensis -DVERSION=5.2.1 -DROLE=teacher installer.nsi
makensis -DVERSION=5.2.1 -DROLE=student installer.nsi
```

详见 [`desktop/scripts/README.md`](desktop/scripts/README.md)。

---

## 4. 文档索引（全部说明文件）

### 法律与合规（部署前请先读）

| 文档 | 内容 |
|---|---|
| [`LICENSE`](LICENSE) | GNU GPL v2 全文（项目按 GPL-2.0-or-later 授权） |
| [`NOTICE.md`](NOTICE.md) | 版权归属、许可、修改声明、商标、隐私与无担保声明 |
| [`desktop/docs/IKEBACK-LICENSE.md`](desktop/docs/IKEBACK-LICENSE.md) | 衍生作品与分发义务详解 |
| [`desktop/docs/IKEBACK-THIRD-PARTY.md`](desktop/docs/IKEBACK-THIRD-PARTY.md) | 第三方组件与许可清单、分发核对清单 |
| [`desktop/docs/IKEBACK-PRIVACY.md`](desktop/docs/IKEBACK-PRIVACY.md) | **数据采集范围与合规义务**（监控类软件必读） |

### 技术与使用

| 文档 | 内容 |
|---|---|
| [`desktop/README.md`](desktop/README.md) | 桌面端仓库首页总入口 |
| [`desktop/docs/IKEBACK-FEATURES.md`](desktop/docs/IKEBACK-FEATURES.md) | **全部功能验收总表**：两轮需求逐条对照、实现位置、使用入口、未完成项 |
| [`desktop/docs/IKEBACK.md`](desktop/docs/IKEBACK.md) | 功能总览、架构通道图、目录结构、构建、数据流 |
| [`desktop/docs/IKEBACK-BUILD.md`](desktop/docs/IKEBACK-BUILD.md) | **真实编译方案**：GitHub Actions 编译验证、本机 MinGW 编译、CI 出 Windows 产物、排错表 |
| [`desktop/docs/IKEBACK-PROTOCOL.md`](desktop/docs/IKEBACK-PROTOCOL.md) | **协议规范**：命令/参数全量数值表、HTTP 路由、认证算法、UDP 发现、数据格式、兼容性铁律 |
| [`desktop/docs/IKEBACK-DEPLOY.md`](desktop/docs/IKEBACK-DEPLOY.md) | 部署、每堂课流程、UWF 与 Defender 注意、数据迁移、排障 |
| [`desktop/docs/IKEBACK-RELEASE.md`](desktop/docs/IKEBACK-RELEASE.md) | 发布产物清单、命名、校验、安装 |
| [`desktop/docs/IKEBACK-UI.md`](desktop/docs/IKEBACK-UI.md) | APP 交互与视觉规范（去阴影、同心圆角、动效顺序、平板适配验收清单） |
| [`mobile/README.md`](mobile/README.md) | Android 教室端工程说明 |
| [`desktop/plugins/classroom/README.md`](desktop/plugins/classroom/README.md) | ikeback 插件源码结构 |
| [`desktop/scripts/README.md`](desktop/scripts/README.md) | 依赖闭包收集、NSIS 安装器与图标生成脚本 |

---

## 5. 关键约束

- 学生机须为 **Windows 10/11 企业版、教育版或 IoT 企业版**（UWF 仅这些版本支持）。
- 只用系统自带签名 API（`uwfmgr.exe` / `netsh.exe` / Core Audio COM / SetupAPI），
  不写内核驱动、不做进程注入、不落临时脚本，Windows Defender 友好。
- 课堂密钥每堂课轮换，同时用于学生端认证与手机端 Bridge 认证；密钥永不上网，只参与本地摘要。
- 学生端默认零落盘，全部行为数据集中到教师机，按主机/日期/学生分别保存。
- **本软件会采集学生行为数据**，部署方须先阅读 `IKEBACK-PRIVACY.md` 并履行告知、最小必要、
  访问控制与定期删除义务；项目作者不接触任何实际数据，也不对部署行为承担责任。

---

## 6. 状态

- Android 端：本机与 GitHub Actions 均实测通过（`assembleDebug` + `testDebugUnitTest`）。
- 桌面端 Linux/Qt6/GCC：**ikeback Build Check 全绿**，`classroom.so` 编译链接成功。
- 桌面端 Windows/Qt6/MinGW：**ikeback Windows Build 全绿**，`classroom.dll` 与
  `ikeback-master.exe` / `ikeback-service.exe` 等全部编译成功，UWF / Core Audio / WFP 专属代码已过编译器。
- 仍未完成：在真实 UWF 学生机上的**安装联调**与功能验证（需实际机房环境）。
- 编译或部署如遇报错，请通过仓库 Issues 反馈。

---

GitHub：<https://github.com/zk26/ikeback> · 上游：<https://github.com/veyon/veyon>
许可与归属疑问见 [`NOTICE.md`](NOTICE.md)。
