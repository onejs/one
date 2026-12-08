#include "HybridOneDatabase.hpp"
#include "OneStorageDirectory.hpp"
#include <NitroModules/ThreadPool.hpp>
#include <sqlite3.h>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <type_traits>

namespace margelo::nitro::one {
namespace {

constexpr size_t resultChunkBytes = 512 * 1024;

ThreadPool& databaseWorker() {
  static ThreadPool worker("one-sqlite", 1, 1);
  return worker;
}

struct Finalize {
  void operator()(sqlite3_stmt* statement) const { sqlite3_finalize(statement); }
};
using Statement = std::unique_ptr<sqlite3_stmt, Finalize>;

uint64_t handle(double number) {
  if (!(number >= 1 && number <= 9007199254740991. && std::trunc(number) == number))
    throw std::invalid_argument("invalid SQLite handle");
  return static_cast<uint64_t>(number);
}

Statement prepareStatement(sqlite3* database, const std::string& sql) {
  sqlite3_stmt* raw = nullptr;
  const int code = sqlite3_prepare_v3(database, sql.c_str(), -1, SQLITE_PREPARE_PERSISTENT,
                                      &raw, nullptr);
  Statement statement(raw);
  if (code != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(database));
  if (!statement) throw std::runtime_error("empty SQL statement");
  return statement;
}

int bindValue(sqlite3_stmt* statement, int index, const SQLiteValue& value,
              sqlite3_destructor_type lifetime) {
  return std::visit([&](const auto& data) {
    using T = std::decay_t<decltype(data)>;
    if constexpr (std::is_same_v<T, NullType>) {
      return sqlite3_bind_null(statement, index);
    } else if constexpr (std::is_same_v<T, int64_t>) {
      return sqlite3_bind_int64(statement, index, data);
    } else if constexpr (std::is_same_v<T, double>) {
      if (std::trunc(data) == data && data >= -0x1p63 && data < 0x1p63)
        return sqlite3_bind_int64(statement, index, static_cast<sqlite3_int64>(data));
      return sqlite3_bind_double(statement, index, data);
    } else if constexpr (std::is_same_v<T, std::string>) {
      return sqlite3_bind_text64(statement, index, data.data(), data.size(), lifetime, SQLITE_UTF8);
    } else {
      if (!data->size()) return sqlite3_bind_zeroblob(statement, index, 0);
      return sqlite3_bind_blob64(statement, index, data->data(), data->size(), lifetime);
    }
  }, value);
}

void bindParameters(sqlite3_stmt* statement, const SQLiteBindings& parameters,
                    sqlite3_destructor_type lifetime) {
  const auto bind = [statement, lifetime](int index, const SQLiteValue& value) {
    if (bindValue(statement, index, value, lifetime) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(statement)));
  };
  if (const auto* positional = std::get_if<std::vector<SQLiteValue>>(&parameters)) {
    const auto count = static_cast<size_t>(sqlite3_bind_parameter_count(statement));
    if (positional->size() > count) throw std::runtime_error("too many SQLite parameters");
    for (size_t i = 0; i < positional->size(); i++)
      bind(static_cast<int>(i + 1), (*positional)[i]);
  } else {
    for (const auto& [name, value] : std::get<std::unordered_map<std::string, SQLiteValue>>(parameters)) {
      const int index = sqlite3_bind_parameter_index(statement, name.c_str());
      if (index != 0) bind(index, value);
    }
  }
}

SQLiteBindings snapshotBindings(const SQLiteBindings& parameters) {
  auto snapshot = parameters;
  const auto copyBuffer = [](SQLiteValue& value) {
    if (auto* buffer = std::get_if<std::shared_ptr<ArrayBuffer>>(&value))
      *buffer = (*buffer)->size() ? ArrayBuffer::copy(*buffer) : ArrayBuffer::allocate(0);
  };
  if (auto* positional = std::get_if<std::vector<SQLiteValue>>(&snapshot)) {
    for (auto& value : *positional) copyBuffer(value);
  } else {
    for (auto& [name, value] : std::get<std::unordered_map<std::string, SQLiteValue>>(snapshot))
      copyBuffer(value);
  }
  return snapshot;
}

SQLiteValue readColumn(sqlite3_stmt* statement, int index, size_t& payload) {
  switch (sqlite3_column_type(statement, index)) {
    case SQLITE_INTEGER:
      return static_cast<double>(sqlite3_column_int64(statement, index));
    case SQLITE_FLOAT:
      return sqlite3_column_double(statement, index);
    case SQLITE_TEXT: {
      const auto* text = sqlite3_column_text(statement, index);
      const auto size = sqlite3_column_bytes(statement, index);
      if (!text) throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(statement)));
      payload += size;
      return std::string(reinterpret_cast<const char*>(text), size);
    }
    case SQLITE_BLOB: {
      const auto* bytes = static_cast<const uint8_t*>(sqlite3_column_blob(statement, index));
      const auto size = sqlite3_column_bytes(statement, index);
      if (sqlite3_errcode(sqlite3_db_handle(statement)) == SQLITE_NOMEM)
        throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(statement)));
      payload += size;
      return size ? ArrayBuffer::copy(bytes, size) : ArrayBuffer::allocate(0);
    }
    default:
      return nitro::null;
  }
}

}  // namespace

struct HybridOneDatabase::Connection {
  struct Prepared {
    std::string sql;
    Statement idle;
  };
  struct Execution {
    uint64_t prepared;
    Statement statement;
  };

  ~Connection() { close(); }

  sqlite3* requireOpen() const {
    if (!database) throw std::runtime_error("database is closed");
    return database;
  }

  void open(const std::string& path) {
    if (database) throw std::runtime_error("database already open");
    std::string actual = path.empty() ? ":memory:" : path;
    if (actual != ":memory:" && !std::filesystem::path(actual).is_absolute())
      actual = databaseDirectory() + "/" + actual;
    sqlite3* opened = nullptr;
    if (sqlite3_open_v2(actual.c_str(), &opened,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                        nullptr) != SQLITE_OK) {
      std::string error = opened ? sqlite3_errmsg(opened) : "could not open database";
      sqlite3_close_v2(opened);
      throw std::runtime_error(error);
    }
    database = opened;
  }

  void exec(const std::string& sql) {
    if (sqlite3_exec(requireOpen(), sql.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(database));
  }

  double prepare(const std::string& sql) {
    auto statement = prepareStatement(requireOpen(), sql);
    const auto id = ++nextHandle;
    statements.emplace(id, Prepared{sql, std::move(statement)});
    return static_cast<double>(id);
  }

  Execution borrow(uint64_t id) {
    requireOpen();
    auto found = statements.find(id);
    if (found == statements.end()) throw std::runtime_error("statement is finalized");
    auto& prepared = found->second;
    return {id, prepared.idle ? std::move(prepared.idle) : prepareStatement(database, prepared.sql)};
  }

  void recycle(Execution execution) {
    auto* statement = execution.statement.get();
    sqlite3_reset(statement);
    sqlite3_clear_bindings(statement);
    auto found = statements.find(execution.prepared);
    if (found != statements.end() && !found->second.idle)
      found->second.idle = std::move(execution.statement);
  }

  DatabaseResult read(Execution execution, DatabaseExecuteMode mode, bool chunked,
                      std::optional<uint64_t> cursor = std::nullopt) {
    auto* statement = execution.statement.get();
    const bool firstChunk = !cursor;
    DatabaseResult result{};
    size_t payload = 0;
    int step;
    while ((step = sqlite3_step(statement)) == SQLITE_ROW) {
      if (mode == DatabaseExecuteMode::RUN) continue;
      auto& row = result.rows.emplace_back();
      const int columns = sqlite3_column_count(statement);
      row.reserve(columns);
      for (int i = 0; i < columns; i++) row.push_back(readColumn(statement, i, payload));
      if (mode == DatabaseExecuteMode::GET) break;
      if (chunked && (result.rows.size() >= 256 || payload >= resultChunkBytes)) {
        if (!cursor) cursor = ++nextHandle;
        result.cursor = static_cast<double>(*cursor);
        break;
      }
    }
    if (step != SQLITE_DONE && step != SQLITE_ROW)
      throw std::runtime_error(sqlite3_errmsg(database));
    if (firstChunk && mode != DatabaseExecuteMode::RUN) {
      const int count = sqlite3_column_count(statement);
      result.columns.reserve(count);
      for (int i = 0; i < count; i++) {
        const auto* name = sqlite3_column_name(statement, i);
        if (!name) throw std::runtime_error(sqlite3_errmsg(database));
        result.columns.emplace_back(name);
      }
    }
    if (mode == DatabaseExecuteMode::RUN) {
      result.changes = sqlite3_changes(database);
      result.lastInsertRowid = static_cast<double>(sqlite3_last_insert_rowid(database));
    }
    if (result.cursor) cursors.emplace(*cursor, std::move(execution));
    else recycle(std::move(execution));
    return result;
  }

  DatabaseResult execute(double id, const SQLiteBindings& parameters, DatabaseExecuteMode mode,
                         bool chunked) {
    auto execution = borrow(handle(id));
    const bool mayReturnCursor = chunked && mode == DatabaseExecuteMode::ALL;
    bindParameters(execution.statement.get(), parameters, mayReturnCursor ? SQLITE_TRANSIENT : SQLITE_STATIC);
    return read(std::move(execution), mode, chunked);
  }

  void executeBatch(double id, const std::vector<SQLiteBindings>& batch) {
    auto execution = borrow(handle(id));
    auto* statement = execution.statement.get();
    for (const auto& parameters : batch) {
      bindParameters(statement, parameters, SQLITE_STATIC);
      int step;
      do { step = sqlite3_step(statement); } while (step == SQLITE_ROW);
      if (step != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(database));
      sqlite3_reset(statement);
      sqlite3_clear_bindings(statement);
    }
    recycle(std::move(execution));
  }

  DatabaseResult fetch(double id) {
    const auto cursor = handle(id);
    auto active = cursors.extract(cursor);
    if (active.empty()) throw std::runtime_error("SQLite cursor is closed");
    return read(std::move(active.mapped()), DatabaseExecuteMode::ALL, true, cursor);
  }

  void cancel(double id) {
    auto active = cursors.extract(handle(id));
    if (!active.empty()) recycle(std::move(active.mapped()));
  }

  void finalize(double id) {
    const auto prepared = handle(id);
    statements.erase(prepared);
    std::erase_if(cursors, [prepared](const auto& entry) { return entry.second.prepared == prepared; });
  }

  void close() {
    cursors.clear();
    statements.clear();
    if (database) sqlite3_close_v2(database);
    database = nullptr;
  }

  sqlite3* database = nullptr;
  uint64_t nextHandle = 0;
  std::unordered_map<uint64_t, Prepared> statements;
  std::unordered_map<uint64_t, Execution> cursors;
};

HybridOneDatabase::HybridOneDatabase()
    : HybridObject(TAG), connection_(std::make_shared<Connection>()) {}

HybridOneDatabase::~HybridOneDatabase() {
  if (mode_ == Mode::Async)
    databaseWorker().run([connection = std::move(connection_)] { connection->close(); });
}

HybridOneDatabase::Connection& HybridOneDatabase::syncConnection() {
  if (mode_ == Mode::Async) throw std::runtime_error("use the asynchronous SQLite connection");
  return *connection_;
}

template <typename Operation>
auto HybridOneDatabase::submit(Operation operation) {
  using Result = std::invoke_result_t<Operation, Connection&>;
  if (mode_ != Mode::Async) throw std::runtime_error("database is not an asynchronous connection");
  auto promise = Promise<Result>::create();
  databaseWorker().run([connection = connection_, operation = std::move(operation), promise] {
    try {
      if constexpr (std::is_void_v<Result>) {
        operation(*connection);
        promise->resolve();
      } else {
        promise->resolve(operation(*connection));
      }
    } catch (...) {
      promise->reject(std::current_exception());
    }
  });
  return promise;
}

void HybridOneDatabase::open(const std::string& path) {
  syncConnection().open(path);
  mode_ = Mode::Sync;
}

void HybridOneDatabase::exec(const std::string& sql) { syncConnection().exec(sql); }

double HybridOneDatabase::prepare(const std::string& sql) { return syncConnection().prepare(sql); }

DatabaseResult HybridOneDatabase::execute(double statement, const SQLiteBindings& parameters,
                                          DatabaseExecuteMode mode) {
  return syncConnection().execute(statement, parameters, mode, false);
}

void HybridOneDatabase::finalize(double statement) { syncConnection().finalize(statement); }

void HybridOneDatabase::close() { syncConnection().close(); }

std::shared_ptr<Promise<void>> HybridOneDatabase::openAsync(const std::string& path) {
  if (mode_ == Mode::Sync) throw std::runtime_error("use the synchronous SQLite connection");
  mode_ = Mode::Async;
  return submit([path](Connection& connection) { connection.open(path); });
}

std::shared_ptr<Promise<void>> HybridOneDatabase::execAsync(const std::string& sql) {
  return submit([sql](Connection& connection) { connection.exec(sql); });
}

std::shared_ptr<Promise<double>> HybridOneDatabase::prepareAsync(const std::string& sql) {
  return submit([sql](Connection& connection) { return connection.prepare(sql); });
}

std::shared_ptr<Promise<DatabaseResult>> HybridOneDatabase::executeAsync(
    double statement, const SQLiteBindings& parameters, DatabaseExecuteMode mode) {
  return submit([statement, parameters = snapshotBindings(parameters), mode](Connection& connection) {
    return connection.execute(statement, parameters, mode, true);
  });
}

std::shared_ptr<Promise<void>> HybridOneDatabase::executeBatchAsync(
    double statement, const std::vector<SQLiteBindings>& batch) {
  std::vector<SQLiteBindings> snapshot;
  snapshot.reserve(batch.size());
  for (const auto& parameters : batch) snapshot.push_back(snapshotBindings(parameters));
  return submit([statement, batch = std::move(snapshot)](Connection& connection) {
    connection.executeBatch(statement, batch);
  });
}

std::shared_ptr<Promise<DatabaseResult>> HybridOneDatabase::fetchAsync(double cursor) {
  return submit([cursor](Connection& connection) { return connection.fetch(cursor); });
}

std::shared_ptr<Promise<void>> HybridOneDatabase::cancelAsync(double cursor) {
  return submit([cursor](Connection& connection) { connection.cancel(cursor); });
}

std::shared_ptr<Promise<void>> HybridOneDatabase::finalizeAsync(double statement) {
  return submit([statement](Connection& connection) { connection.finalize(statement); });
}

std::shared_ptr<Promise<void>> HybridOneDatabase::closeAsync() {
  return submit([](Connection& connection) { connection.close(); });
}

}
