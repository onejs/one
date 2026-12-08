#pragma once

#include "HybridOneDatabaseSpec.hpp"
#include <memory>

namespace margelo::nitro::one {

using SQLiteValue = decltype(DatabaseResult::rows)::value_type::value_type;
using SQLiteBindings = std::variant<std::vector<SQLiteValue>, std::unordered_map<std::string, SQLiteValue>>;

class HybridOneDatabase : public HybridOneDatabaseSpec {
 public:
  HybridOneDatabase();
  ~HybridOneDatabase() override;

  void open(const std::string& path) override;
  void exec(const std::string& sql) override;
  double prepare(const std::string& sql) override;
  DatabaseResult execute(double statement, const SQLiteBindings& parameters,
                         DatabaseExecuteMode mode) override;
  void finalize(double statement) override;
  void close() override;

  std::shared_ptr<Promise<void>> openAsync(const std::string& path) override;
  std::shared_ptr<Promise<void>> execAsync(const std::string& sql) override;
  std::shared_ptr<Promise<double>> prepareAsync(const std::string& sql) override;
  std::shared_ptr<Promise<DatabaseResult>> executeAsync(
      double statement, const SQLiteBindings& parameters, DatabaseExecuteMode mode) override;
  std::shared_ptr<Promise<void>> executeBatchAsync(
      double statement, const std::vector<SQLiteBindings>& batch) override;
  std::shared_ptr<Promise<DatabaseResult>> fetchAsync(double cursor) override;
  std::shared_ptr<Promise<void>> cancelAsync(double cursor) override;
  std::shared_ptr<Promise<void>> finalizeAsync(double statement) override;
  std::shared_ptr<Promise<void>> closeAsync() override;

 private:
  struct Connection;
  Connection& syncConnection();

  template <typename Operation>
  auto submit(Operation operation);

  enum class Mode { Unopened, Sync, Async };
  Mode mode_ = Mode::Unopened;
  std::shared_ptr<Connection> connection_;
};

}
