# Implementation contract

Qt 6.5+ / C++17. This project contains the Widgets client; graphical/headless simulation belongs to the independent sibling StationSimulator project. The applications communicate through real TCP with a versioned CRC-protected JSON frame. Default builds and tests do not require the other project. No existing user data or credentials are copied. Business package responsibilities and build dependencies are documented in [PROJECT_STRUCTURE.md](PROJECT_STRUCTURE.md).

## Shared JSON contracts

Recipe: `{version,name,steps:[{id,label,unit,min,max,nominal}]}`. Published versions are immutable, ordered steps unique, finite numeric min <= nominal <= max; 1..16 steps. Default recipe version `demo-5v-v1` contains voltage (4.75..5.25 V, nominal5), standby current (10..80 mA, nominal35), IO (1..1, nominal1). Limits are demonstration data.

Run request: `{runId,stationId,sn,recipeVersion,recipe}`; runId is UUID, stationId1..4, SN trimmed1..64 printable characters. Repository reserves run BEFORE sending a start command. One unfinished run per station and per SN.

Terminal result: `{runId,stationId,sn,recipeVersion,outcome,steps:[{stepId,value}]}`; outcome `completed` or `cancelled`. On completed, exact ordered recipe steps are required. Cancelled may contain a valid prefix. Reject nonfinite/out-of-order/unknown steps and identity mismatch. Derive PASS/FAIL/CANCELLED from recipe limits, never trust remote verdict. One terminal per runId; canonical-equivalent duplicates succeed without extra rows; conflicting terminal rejected. ResultAck is sent only after successful transaction. Failed saves retain pending result and retry, block station reuse. Simulator persists pending terminal across restart and sends until resultAck. Store result+steps+verdict atomically.

Wire object: `kind` (`hello`, `helloAck`, `ping`, `pong`, `start`, `accepted`, `progress`, `terminal`, `resultAck`, `cancel`, `query`, `runState`, `error`), `session` (connection UUID), `sequence` (positive integer). Replies echo relevant sequence/session. Start carries `run` object; query/cancel/resultAck carry `runId`; terminal carries `result`; progress carries `runId,stepIndex,stepId,value`; runState carries `runId,state` with executing/terminal/unknown and may include `result`. Only same-session messages accepted. Simulator supplies stationId on helloAck; client verifies endpoint identity. A run persists across TCP reconnect; unknown run after reconnect becomes INTERRUPTED, not auto-restarted.

## Protocol module

`framecodec.h/.cpp`: namespace Wire, `QByteArray encode(const QJsonObject&)`; `Parser::append(QByteArray)->QList<QJsonObject>`, `takeError()->QString`, `reset()`, `bufferedBytes() const`; bounded parser, reject unsupported version, lengths, CRC, malformed JSON, recover after garbage. `tests/test_protocol.cpp` uses QtTest.

## Storage module

`repository.h/.cpp`: QObject `Repository`, methods/slots `initialize(QString databasePath)`, `reserveRun(QJsonObject request)`, `saveResult(QJsonObject result)`, `queryHistory(QString snFilter,int beforeId=0)`, `listRecipes()`, `publishRecipe(QJsonObject recipe)`, `markInterrupted(QString runId,QString reason)`, `shutdown()`.

Signals: `initialized(bool ok,QString error)`, `runReserved(QJsonObject request,bool ok,QString error)`, `resultSaved(QJsonObject result,bool ok,bool duplicate,QString error)`, `historyReady(QJsonArray rows,bool more)`, `recipesReady(QJsonArray recipes)`, `operationError(QString message)`.

History rows keys `id,runId,stationId,sn,recipeVersion,execution,verdict,startedAt,finishedAt,reason,steps` (ordered step rows with stepId,label,value,unit,min,max,passed). Page 100+1, beforeId cursor. Single DB connection in owning thread with WAL, foreign keys, busy_timeout250ms. After process restart mark unfinished runs interrupted, preserve terminal data. `tests/test_repository.cpp` uses temporary DBs and verifies actual rows/triggers/locks/restart/duplicates/recipe immutability. Shared domain validation/hash is implemented in `domain.h/.cpp`.

## Testing and workbench application modules

`testengine.h/.cpp` owns the network execution state machine and emits persistence requests. Its connection value type is declared in `stationendpoint.h`; the engine does not include a workbench controller, repository or widget. `workbenchcontroller.h/.cpp` owns application coordination, creates the network/database/log workers and connects their requests and results. Shared asynchronous logging is implemented in `asyncfilelogger.h/.cpp`.

## GUI module

The client uses Fusion controls and a complete light palette at application startup. Each window also applies a light palette and explicit foreground/background, selection and disabled colors in its stylesheet, including scrollable panels, tabs and splitters. System dark mode and later application palette changes must preserve readable normal, inactive, selected, placeholder and disabled text. The independent simulator maintains the same presentation policy in its own source tree.

`mainwindow.h/.cpp` constructor `MainWindow(const QString &dataDirectory, const QList<StationEndpoint> &endpoints, QWidget *parent=nullptr)`; owns WorkbenchController and shuts down before destruction. `models.h/.cpp` typed Qt models use QAbstractTableModel/QSortFilterProxyModel/delegates, never SQL in GUI. WorkbenchController public interface is declared in `workbenchcontroller.h`; the operator entry point is `main.cpp`. Client style is in `toolstyle.h`; the independent simulator maintains its own frontend.

UI: station execution board, product SN and recipe selection, start/cancel, step/result matrix, trace history by SN plus next cursor, per-run historical details, publish new recipe version by JSON file with validation, log. Clearly show execution/verdict/stored separately; simulation indication, no optimistic completed on click. Display one station selection shared by command and details. No GUI-side blocking files for log/history; file recipe input small bounded configs only. Signals carry QJson values.

## Simulator

The sibling `D:\demoqt6\StationSimulator` owns `src/main.cpp`, `src/simulation/`, `src/contracts/`, `src/transport/` and `src/presentation/`. Its code and independent tests do not reference this client's source tree or Qt Sql. Namespaces `SimulatorDomain`, `SimulatorWire` and `SimulatorStyle` isolate internal symbols while preserving the same online contracts. Headless executable `StationSimulator --headless` accepts `--port`, `--station-id`, `--data-dir`, `--step-ms`, `--fail-step` (id, optional), `--drop-first-result-ack` (ignore first resultAck to force duplicate). One client control session; persistent run and terminal outbox via QSaveFile atomic JSON (bounded small state, not unlimited journal). Reply to query and cancellation; retain terminal until resultAck. Duplicate same run start does NOT execute again; conflict rejected. Startup with previously executing run terminates as interrupted/unknown (explicit response), never fabricates PASS. Simulator only, no physical electrical testing claim.

Client source files are flat in the project root and test sources are flat in `tests/`, following the sibling Qwenshiducaiji layout. Root CMake defines two libraries: WorkbenchRuntime (domain, protocol, logging, engine, repository and controller; Qt Core/Network/Sql) and WorkbenchWidgets (window, models and style; WorkbenchRuntime/Qt Widgets), plus the main.cpp executable and tests. Interface changes must update callers, matching tests and this contract. Seven default test targets are self-contained. WORKBENCH_ENABLE_SIMULATOR_TESTS explicitly imports STATION_SIMULATOR_SOURCE_DIR for three additional cross-project test targets only. The simulator has a separate root CMake, four standalone test targets and its own deployment package.

## Final implementation additions

Schema version is 3. `recovery_pending` is included in station/SN admission indexes. Startup emits `recoverableRuns(QJsonArray fullRequests)` and `safetyStateReady(closedRuns,suspendedStations)` before initialized; network restores identities and safety holds without replaying actions. `markInterrupted` emits `runInterrupted(runId,ok,error)`; identity is not released until this succeeds. `manual_resolutions`, `station_suspensions`, and `operational_events` preserve explicit administrator dispositions, device isolation, and operational audit. Manual disposition freezes the offline link before committing UNKNOWN and suspension atomically; closed-run terminals cannot overwrite that decision.

The simulator acknowledges durable resultAck receipt with `resultConfirmed {runId}`. Client blocks the next run until this reply or an authoritative reconnect reconciliation. Lost ACK is retried. Recently committed identical terminals are re-acknowledged; conflicts do not overwrite the original.

Repository and controller expose `exportFilteredCsv(const HistoryFilter &filter,const QString &path)` / `historyCsvExported(QString path,bool ok,qint64 count,QString error)`. HistoryFilter combines exact SN, optional local start/end dates, station, recipe version and verdict with AND. HistoryStore reuses the query predicates and exports all matching runs from one read snapshot without the page limit. SQL and QSaveFile CSV generation run in the database thread. The single `exportReportButton` is labelled “按条件筛选并导出”; there is no separate failed-SN export or HTML report. The UI captures filter values before opening the save dialog, only accepts CSV paths, prevents duplicate export admission and reports the run count only after file commit. Retests retain their distinct run IDs.

CSV uses UTF-8 BOM, CRLF and quoted fields, including formula neutralization for text. It contains the filter, bound recipe hash/limits, measured values, explicit unexecuted steps, run totals and per-recipe-version/per-step totals. Overall failure rate is FAIL / (PASS + FAIL); CANCELLED, UNKNOWN and PENDING are counted separately. Item failure rate is failed measurements / actual measurements, including archived measurements from cancelled runs; unmeasured items are counted separately and excluded from its denominator. A zero denominator is N/A. Atomic file publication preserves an existing output on validation, SQL or write failure. History rows retain `recoveryPending`; QualityDelegate still draws result badges.

Manual `HistoryBenchmark` creates a 100000-run /300000-step synthetic fixture and measures actual Repository history queries on its worker thread. It is not registered as a routine CTest and does not measure production writes, GUI rendering, cold cache or long-duration stability.


Recipe preview: `recipePreview` carries a validated `recipe` in the verified station session. It is non-executing, per-station, deduplicated, and retransmitted after reconnect. Server snapshots expose it as `recipePreview`, independently from the persisted run `recipe`. Busy stations may cache the next preview, but active recipe/steps/results and fault settings remain unchanged. Fault choices switch to the preview only after the current run is reconciled.
