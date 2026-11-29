# 使用 Qt Designer 调整界面

项目使用 `.ui` 保存固定控件、文字和布局，C++ 负责数据模型、信号槽、设备连接及业务校验。表单平铺在源码根目录，Qt Creator 中双击即可进入设计模式。

| 表单 | 对应界面 | 关联 C++ |
|---|---|---|
| `mainwindow.ui` | 主窗口、工具栏、工位状态和当前测试 | `mainwindow.cpp` |
| `historydialog.ui` | 历史筛选、列表、明细和导出 | `historydialog.cpp` |
| `logdialog.ui` | 运行日志及条数 | `logdialog.cpp` |
| `stationconfigurationdialog.ui` | 工位连接配置 | `stationconfigurationdialog.cpp` |
| `recipeeditordialog.ui` | 配方编辑 | `recipeeditordialog.cpp` |
| `maintenancedialog.ui` | 管理员身份与维护入口 | `maintenancedialog.cpp` |
| `maintenancedata.ui` | 备份与恢复 | `maintenancedialog.cpp` |
| `maintenancetimeouts.ui` | 测试超时设置 | `maintenancedialog.cpp` |
| `maintenanceexceptions.ui` | 异常处置与停用工位 | `maintenancedialog.cpp` |
| `maintenanceaudit.ui` | 操作记录 | `maintenancedialog.cpp` |

## 调整一个按钮

1. 在 Qt Creator 打开根目录 `CMakeLists.txt`，选择 Qt 6 MinGW 套件。
2. 双击对应 `.ui`，进入设计模式，选中按钮。
3. 在属性编辑器修改 `text`、尺寸、间距，或在布局中拖动控件。保留控件的 `objectName`；C++ 和回归检查通过它绑定控件。历史筛选下拉框的选项顺序也需要保留，后台代码按固定顺序绑定业务值。
4. 保存并重新构建，运行后查看效果。

窗口使用布局管理器。移动控件时调整布局中的位置，不要用固定坐标替代布局，以免缩放后遮挡。工位列表、历史数据、日志和配方步骤的实际内容由 C++ 在运行时填入；表单负责它们的容器和固定操作控件。

控件使用 `ToolStyle` 的统一配色以保持系统主题切换时可读。Designer 的默认预览与实际运行的颜色可能不同，布局调整后仍应检查实际窗口。

## 构建文件

`CMAKE_AUTOUIC` 根据表单生成 `ui_*.h`，窗口调用 `setupUi()` 后绑定控件并连接业务操作。生成头文件保存在构建目录，不需要手改，也不要提交。

新增表单时，把 `.ui` 加入根目录 `CMakeLists.txt` 的 `WorkbenchWidgets` 文件清单。普通文本和布局修改直接保存表单即可。

## 回退

迁移前的源码备份包含当时尚未提交的修改。备份目录提供逐文件校验清单、源码 ZIP 和“双击回退源码.cmd”。回退入口先保存将被覆盖的当前源码，再恢复备份，并仅移走本次新增的表单及本文档。它不改 Git 历史、数据库或运行中的程序；恢复后需要重新构建。

已安装的旧版本程序保留在原版本目录，可单独运行以比较。源码回退与桌面程序版本切换是两项独立操作。
