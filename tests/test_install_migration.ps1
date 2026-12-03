# 只加载安装脚本中的纯迁移函数，不安装程序或访问真实桌面入口。
$ErrorActionPreference='Stop'
# 从当前PowerShell安装位置加载哈希与JSON命令，避免继承其他版本的模块路径。
Import-Module (Join-Path $PSHOME 'Modules/Microsoft.PowerShell.Utility/Microsoft.PowerShell.Utility.psd1') -ErrorAction Stop
# 被验证的安装脚本。
$installer=Join-Path (Split-Path $PSScriptRoot -Parent) 'scripts/install-portable.ps1'
# 收集解析结果，避免执行安装脚本的主体。
$tokens=$null
# 收集脚本语法错误。
$parseErrors=$null
# 提取已知迁移函数的语法树。
$tree=[Management.Automation.Language.Parser]::ParseFile($installer,[ref]$tokens,[ref]$parseErrors)
if($parseErrors.Count) {throw 'Installer script has syntax errors.'}
foreach($definition in $tree.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst]},$true)) {
    . ([scriptblock]::Create($definition.Extent.Text))
}
# 为迁移单元验证提供确定的停机状态，不操作真实进程。
function Get-Process {param([string[]]$Name,$ErrorAction) return @()}
# 全部数据文件均为临时标记，不是用户数据库或凭据。
$fixture=Join-Path (Split-Path $PSScriptRoot -Parent) ('build/install-migration-'+[Guid]::NewGuid().ToString('N'))
# 旧版目录与固定数据目录使用不同根路径。
$old=Join-Path $fixture 'StationTestWorkbench-0.3.1-win64/client'
# 新固定数据目录。
$stable=Join-Path $fixture 'Local/QtPortfolio/StationTestWorkbench'
[void][IO.Directory]::CreateDirectory((Join-Path $old 'data'))
[void][IO.Directory]::CreateDirectory((Join-Path $old 'maintenance'))
[IO.File]::WriteAllText((Join-Path $old 'data/workbench.db'),'temporary database marker')
[IO.File]::WriteAllText((Join-Path $old 'maintenance/admin-auth.json'),'temporary credential marker')
# 在源锁被占用时必须拒绝迁移，不发布新数据目录。
$lockPath=Join-Path $old '.workbench.lock'
# 模拟工作台持有目录锁。
$held=[IO.File]::Open($lockPath,[IO.FileMode]::Create,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
# 记录锁冲突是否正确拒绝。
$rejected=$false
try {try {Copy-VerifiedData $old $stable | Out-Null} catch {$rejected=$true}} finally {$held.Dispose();[IO.File]::Delete($lockPath)}
if(!$rejected -or (Test-Path -LiteralPath $stable)) {throw 'Locked source was migrated.'}
# 停写后复制完整数据库和凭据，原目录保持完整。
$copied=Copy-VerifiedData $old $stable
if($copied -ne 2 -or !(Test-Path -LiteralPath (Join-Path $old 'maintenance/admin-auth.json'))) {throw 'Migration did not preserve the original files.'}
foreach($relative in @('data/workbench.db','maintenance/admin-auth.json')) {
    if((Get-FileHash -LiteralPath (Join-Path $old $relative)).Hash -cne (Get-FileHash -LiteralPath (Join-Path $stable $relative)).Hash) {throw 'Migrated file changed.'}
}
$rejected=$false
try {Copy-VerifiedData $old $stable | Out-Null} catch {$rejected=$true}
if(!$rejected) {throw 'An existing target was overwritten.'}
# 构造恢复切换，确认迁移选择已激活的新库，而非旧库。
$restored=Join-Path $fixture 'restored'
[void][IO.Directory]::CreateDirectory((Join-Path $restored 'data'))
[IO.File]::WriteAllText((Join-Path $restored 'data/workbench.db'),'restored database marker')
[IO.File]::WriteAllText((Join-Path $old 'maintenance/active-data-dir.json'),(@{version=1;activeDataDirectory=$restored}|ConvertTo-Json))
if((Resolve-ActiveData $old) -ine [IO.Path]::GetFullPath($restored)) {throw 'Restore redirect was ignored.'}
# 构造循环恢复指向并确认拒绝。
[void][IO.Directory]::CreateDirectory((Join-Path $restored 'maintenance'))
[IO.File]::WriteAllText((Join-Path $restored 'maintenance/active-data-dir.json'),(@{version=1;activeDataDirectory=$old}|ConvertTo-Json))
$rejected=$false
try {Resolve-ActiveData $old | Out-Null} catch {$rejected=$true}
if(!$rejected) {throw 'Restore redirect loop was accepted.'}

# 非迁移升级必须原样保留模拟器的自定义目录及其他连接、故障参数。
$customSimulator=Join-Path $fixture 'custom simulator state'
$simulatorDestination=Join-Path $stable 'simulator'
$customArguments='--stations 4 --port 46501 --data-dir "'+$customSimulator+'" --demo-faults'
if((Get-SimulatorShortcutArguments $customArguments '' $simulatorDestination $fixture) -cne $customArguments) {
    throw 'An upgrade without migration changed the custom simulator data directory.'
}
# 未明确传数据目录时保留原先由模拟器决定默认值的行为。
$defaultArguments='--stations 2 --port 47501'
if((Get-SimulatorShortcutArguments $defaultArguments '' $simulatorDestination $fixture) -cne $defaultArguments) {
    throw 'An upgrade without migration changed the simulator default arguments.'
}
# 只有显式迁移同一源目录时，才发布复制后的设备状态并改为新目录。
[void][IO.Directory]::CreateDirectory((Join-Path $customSimulator 'station-1'))
[IO.File]::WriteAllText((Join-Path $customSimulator 'station-1/pending-result.json'),'temporary unacknowledged result marker')
$migratedArguments=Get-SimulatorShortcutArguments $customArguments $customSimulator $simulatorDestination $fixture
if(!$migratedArguments.Contains('--data-dir "'+$simulatorDestination+'"') -or
   !$migratedArguments.Contains('--port 46501') -or !$migratedArguments.Contains('--demo-faults')) {
    throw 'Explicit simulator migration lost its target or unrelated arguments.'
}
if((Copy-VerifiedData $customSimulator $simulatorDestination -StationFilesOnly) -ne 1 -or
   (Get-FileHash -LiteralPath (Join-Path $customSimulator 'station-1/pending-result.json')).Hash -cne
   (Get-FileHash -LiteralPath (Join-Path $simulatorDestination 'station-1/pending-result.json')).Hash) {
    throw 'Explicit simulator migration did not preserve pending device state.'
}
# 拒绝与旧入口不一致的迁移源，避免切换到未复制原状态的新目录。
$rejected=$false
try {Get-SimulatorShortcutArguments $customArguments (Join-Path $fixture 'another source') $simulatorDestination $fixture | Out-Null} catch {$rejected=$true}
if(!$rejected) {throw 'A mismatched simulator migration source was accepted.'}
# 相对数据目录按原快捷方式工作目录解释，非迁移升级仍保持原参数。
$relativeArguments='--data-dir "custom simulator state" --stations 1'
$relativeMigrated=Get-SimulatorShortcutArguments $relativeArguments $customSimulator $simulatorDestination $fixture
if(!$relativeMigrated.Contains($simulatorDestination) -or
   (Get-SimulatorShortcutArguments $relativeArguments '' $simulatorDestination $fixture) -cne $relativeArguments) {
    throw 'Relative simulator data directories were not preserved or resolved correctly.'
}
'PASS: locked source, verified copy, preserved originals, redirect safety, custom simulator paths and explicit state migration.'
