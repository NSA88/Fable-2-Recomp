#pragma once

#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace fable2::console {

// Only the disposable status snapshot goes through this writer. Commands,
// replies and saves keep their existing ordering and their own transports.
class StatusWriter {
 public:
  void Publish(std::filesystem::path dir, std::string text) {
    {
      std::lock_guard lock(mutex_);
      // At most one replacement waiting behind a slow USB write.
      pending_.emplace(std::move(dir), std::move(text));
    }
    ready_.notify_one();
  }

  StatusWriter() : worker_([this] { Run(); }) {}
  StatusWriter(const StatusWriter&) = delete;
  StatusWriter& operator=(const StatusWriter&) = delete;
  ~StatusWriter() {
    {
      std::lock_guard lock(mutex_);
      closing_ = true;
    }
    ready_.notify_one();
    worker_.join();
  }

 private:
  using Report = std::pair<std::filesystem::path, std::string>;

  static void Write(const Report& report) {
    const auto& [dir, text] = report;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return;
    const auto tmp = dir / "state.tmp";
    std::ofstream out(tmp, std::ios::trunc);
    out << text;
    out.close();
    if (out) std::filesystem::rename(tmp, dir / "state.txt", ec);
  }

  void Run() {
    for (;;) {
      Report next;
      {
        std::unique_lock lock(mutex_);
        ready_.wait(lock, [this] { return closing_ || pending_.has_value(); });
        if (!pending_) return;
        next = std::move(*pending_);
        pending_.reset();
      }
      // Do not touch the live game or hold either mutex during file I/O.
      try {
        Write(next);
      } catch (...) {
        // A status file is optional. The next update retries on its own.
      }
    }
  }

  std::mutex mutex_;
  std::condition_variable ready_;
  std::optional<Report> pending_;
  bool closing_ = false;
  std::thread worker_;
};

}  // namespace fable2::console
