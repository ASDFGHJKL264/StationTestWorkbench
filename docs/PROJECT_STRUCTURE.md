# 目录与业务职责

工作台沿用同级温湿度项目 `Qwenshiducaiji` 的目录风格：源码平铺在根目录，测试平铺在 `tests/`，根 `CMakeLists.txt` 统一管理运行逻辑、界面、入口和测试。业务职责由文件和类区分，不再按多层目录拆出多个小库。

```text
D:/demoqt6/
├─ Qwenshiducaiji/                温湿度项目，保持原样
├─ StationTestWorkbench/
│  ├─ CMakeLists.txt             WorkbenchRuntime、WorkbenchWidgets、主程序和测试
│  ├─ main.cpp                  操作员主程序入口
│  ├─ domain.h/.cpp             配方、身份校验及质量判定
│  ├─ stationendpoint.h         工位连接配置值类型
│  ├─ framecodec.h/.cpp         STW2通信帧
│  ├─ asyncfilelogger.h/.cpp    有界异步文件日志
│  ├─ testengine.h/.cpp         工位生命周期、统一调度和状态快照
│  ├─ testengineconnection.cpp  工位连接报文、握手与消息路由
│  ├─ testengineexecution.cpp   测试准入、进度、归档及确认
│  ├─ testenginerecovery.cpp    断线核对、人工处置与恢复门禁
│  ├─ executiontiming.h/.cpp    单次测试的整轮与步骤计时
│  ├─ repository.h/.cpp         SQLite连接、结构升级和统一调用入口
│  ├─ databasestore.h/.cpp      共用连接引用、事务与SQL辅助
│  ├─ recipestore.h/.cpp        配方读取及不可变版本发布
│  ├─ runstore.h/.cpp           测试预约、终态与中断归档
│  ├─ historystore.h/.cpp       组合筛选、全量CSV明细与质量统计导出
│  ├─ maintenancestore.h/.cpp   异常结算、工位隔离及操作记录
│  ├─ workbenchcontroller.h/.cpp 应用协调与线程生命周期
│  ├─ workbenchtests.cpp        测试命令、配方预览及超时设置协调
│  ├─ workbenchrecipes.cpp      配方列表与发布协调
│  ├─ workbenchhistory.cpp      历史筛选和导出协调
│  ├─ workbenchmaintenance.cpp  维护线程及维护总览协调
│  ├─ workbenchauthentication.cpp 管理员认证和权限门禁
│  ├─ workbenchbackup.cpp       自动/手动备份与恢复切换协调
│  ├─ workbenchexceptions.cpp   人工结算及工位恢复协调
│  ├─ adminaccess.h/.cpp         本机管理员认证与短时会话
│  ├─ runtimeconfiguration.h/.cpp 超时、工位连接与数据目录切换记录
│  ├─ databasemaintenance.h/.cpp 独立连接的一致性备份、验证与恢复
│  ├─ maintenancedialog.h/.cpp   管理员认证与四个维护窗口的会话协调
│  ├─ maintenancepage.h/.cpp     维护子窗口的共同外观和结果提示
│  ├─ backuprestoredialog.h/.cpp 备份、验证、恢复和切换窗口
│  ├─ timeoutdialog.h/.cpp       测试超时设置窗口
│  ├─ exceptiondialog.h/.cpp     人工结算与停用工位窗口
│  ├─ auditdialog.h/.cpp         操作记录窗口
│  ├─ mainwindow.h/.cpp         操作员主窗口
│  ├─ historydialog.h/.cpp      独立历史追溯、查询及导出窗口
│  ├─ logdialog.h/.cpp          独立运行日志窗口
│  ├─ stationconfigurationdialog.h/.cpp 独立工位IP和端口配置窗口
│  ├─ recipeeditordialog.h/.cpp  配方草稿编辑、复制、JSON导入导出及发布结果
│  ├─ stationmodel.h/.cpp        工位状态模型
│  ├─ stepmodel.h/.cpp           测试项目明细模型
│  ├─ historymodel.h/.cpp        历史追溯模型
│  ├─ boundedlogmodel.h/.cpp     有界运行日志模型
│  ├─ qualitydelegate.h/.cpp     判定单元格绘制
│  ├─ modelpresentation.h/.cpp   共用的数值、状态和时间显示
│  ├─ models.h                  旧模型头文件的兼容入口
│  ├─ toolstyle.h               界面样式
│  ├─ tests/                    平铺的独立测试、可选联调和历史查询基准
│  ├─ scripts/                  验证、启动、打包和可选联合演示
│  ├─ docs/                     架构、契约及验证记录
│  └─ recipes/                  演示配方
└─ StationSimulator/             独立模拟工位工程
   ├─ CMakeLists.txt             独立构建 StationSimulator
   ├─ src/                      设备、控制器、窗口、契约、协议与样式
   ├─ tests/                    4组独立测试
   └─ scripts/                  独立验证、启动与打包
```

## 按业务查找代码

| 想修改的业务 | 窗口或显示 | 应用协调 | 实际执行或存储 |
|---|---|---|---|
| 配方编辑与发布 | recipeeditordialog | workbenchrecipes | recipestore；规则在 domain |
| 工位连接与测试 | mainwindow、stationmodel、stepmodel | workbenchtests | testengineconnection、testengineexecution、runstore |
| 测试超时 | timeoutdialog | workbenchtests | executiontiming；事件存入 maintenancestore |
| 历史查询与导出 | historydialog、historymodel | workbenchhistory | historystore |
| 备份与恢复 | backuprestoredialog | workbenchbackup | databasemaintenance |
| 异常人工处置 | exceptiondialog | workbenchexceptions | testenginerecovery、maintenancestore |
| 管理员认证 | maintenancedialog | workbenchauthentication | adminaccess |
| 操作记录 | auditdialog | workbenchmaintenance | maintenancestore |
| 运行日志 | logdialog、boundedlogmodel | workbenchcontroller | asyncfilelogger |

表中文件名省略 `.h/.cpp`。`WorkbenchController` 保留为线程间协调入口，其实现按业务命名分文件；具体数据库操作和维护窗口分别拥有独立业务类。`Repository` 保留原调用接口，向四个 Store 转交操作；所有 Store 共用同一个数据库连接、事务队列和线程，不自行启动线程或打开连接。

`TestEngine` 各实现单元共享同一工位状态和网络线程，分开消息路由、测试执行和异常恢复；`ExecutionTiming` 独立管理执行期限。`models.h` 仅作为兼容入口，实际窗口按需包含对应模型头文件。

本次职责拆分保留 `adminaccess.cpp`、`asyncfilelogger.cpp`、`databasemaintenance.cpp`、`domain.cpp` 内容不变。已经只负责单项业务的文件，例如配方编辑窗口、协议编解码、运行配置和工位配置窗口，继续保留完整职责。

## 构建分层

| 温湿度项目 | 工作台 | 职责与依赖 |
|---|---|---|
| SensorRuntime | WorkbenchRuntime | 配方规则、通信帧、日志、测试引擎、数据库和应用协调；依赖 Qt Core、Network、Sql |
| SensorWidgets | WorkbenchWidgets | 主窗口、表格模型和样式；依赖 WorkbenchRuntime、Qt Widgets |
| Qwenshiducaiji / main.cpp | StationTestWorkbench / main.cpp | 创建应用、解析启动参数并打开窗口 |
| tests/，由根 CMake 定义 | tests/，由根 CMake 定义 | 复用对应库进行业务及界面验证 |

```mermaid
flowchart TD
    Main[StationTestWorkbench / main.cpp] --> UI[WorkbenchWidgets]
    UI --> Runtime[WorkbenchRuntime]
    UI --> Widgets[Qt Widgets]
    Runtime --> Core[Qt Core / Network / Sql]
    Runtime -. TCP .-> Simulator[独立 StationSimulator 工程]
```

`TestEngine` 的实现仍只处理测试业务与网络，不引用窗口、控制器或数据库。`WorkbenchController` 创建并连接网络、数据库、日志及维护工作线程；维护使用独立连接，耗时快照与验证不排在实时归档队列中。归入一个运行逻辑库不改变线程归属、事务顺序或业务接口。

工作台默认不查找或编译模拟器。模拟器的源码、CMake、独立测试不引用工作台源码，依赖 Qt Core、Network、Widgets。两工程分别维护配方契约、STW2编解码和样式；模拟器命名空间 `SimulatorDomain`、`SimulatorWire`、`SimulatorStyle` 避免可选联调时发生符号冲突。

## 测试导航

所有工作台测试源文件位于同一个 `tests/` 目录：

| 文件 | 构建目标及内容 |
|---|---|
| test_domain.cpp | DomainTests：配方、身份与判定规则 |
| test_protocol.cpp | ProtocolTests：帧编解码与错误恢复 |
| test_logger.cpp | LoggerTests：异步写入、限流与退出 |
| test_repository.cpp | RepositoryTests：事务、恢复、组合筛选和CSV明细/质量统计 |
| test_workflow.cpp | WorkflowTests：真实TCP、故障恢复、归档确认与批量流程 |
| test_models.cpp | ModelTests：表格模型和显示 |
| test_adminaccess.cpp | AdminAccessTests：摘要凭据、认证冷却和会话期限 |
| test_database_maintenance.cpp | DatabaseMaintenanceTests：WAL快照、内容校验、新目录恢复及旧库兼容 |
| test_maintenance_workflow.cpp | MaintenanceWorkflowTests：权限门禁、异步恢复切换及原库损坏恢复 |
| test_window.cpp | WindowTests：历史组合筛选、统一CSV导出与取消交互 |
| test_window_simulator.cpp | 可选 WindowSimulatorTests：工作台与模拟设备联调 |
| test_simulator_window.cpp | 可选 SimulatorWindowTests：两个窗口与配方预览联调 |
| test_process.cpp | 可选 ProcessTests：四个独立模拟工位进程 |
| benchmark_history.cpp | HistoryBenchmark：独立历史查询基准，不注册为CTest回归 |

十一组默认 Qt 测试使用自己的临时数据库和网络夹具，不要求模拟器源码；Windows 额外注册两组脚本测试。跨项目联调通过 `WORKBENCH_ENABLE_SIMULATOR_TESTS=ON` 启用，`STATION_SIMULATOR_SOURCE_DIR` 指向另一工程；只有该模式导入外部模拟器目标。测试与程序输出位于构建目录顶层，保留启动脚本和进程测试的定位方式。

## 日常使用

- Qt Creator 打开工作台根目录的 `CMakeLists.txt`，源码直接显示在项目下。模拟器分别打开自己的根 CMake。
- 主程序使用 `启动主程序.cmd`，模拟器使用另一工程的 `启动模拟器.cmd`。
- 两工程分别执行自己的 `scripts/verify.ps1` 和 `scripts/package.ps1`。
- 工作台 `scripts/verify.ps1 -WithSimulator` 执行可选联调，默认寻找同级模拟器，也可传入 `-SimulatorSourceDirectory`。
- 源码中的可选联合演示通过 `-SimulatorProgramDirectory` 支持其他程序位置。

主程序和启动脚本默认使用固定的 Qt AppLocalDataLocation，模拟器桌面入口使用其 simulator 子目录。scripts/data-paths.ps1 统一脚本默认路径，scripts/install-portable.ps1 核验并迁移旧版数据、更新两个桌面入口；原文件保留。显式自定义数据目录继续有效。构建目录、IDE本地设置、密钥、数据库和发布包不进入源码提交。
